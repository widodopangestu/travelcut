#include "core/ShotSync.hpp"

#include <algorithm>
#include <format>

#include "core/TimeUtil.hpp"

namespace tc {

namespace {

constexpr std::size_t kMaxNote = 500;

}  // namespace

Result<bool> apply_shot_change(models::ShotList& list, const ShotChange& change, std::vector<SyncConflict>& conflicts) {
    const auto when = normalize_timestamp(change.changed_at);
    if (!when) {
        return make_error(ErrorCode::InvalidArgument,
                          "Waktu perubahan \"" + change.changed_at + "\" tidak valid (harus ISO-8601).");
    }
    if (!change.checked && !change.note) {
        return make_error(ErrorCode::InvalidArgument, "Perubahan untuk " + change.item_id + " kosong.");
    }
    if (change.note && change.note->size() > kMaxNote) {
        return make_error(ErrorCode::InvalidArgument, std::format("Catatan maksimal {} huruf.", kMaxNote));
    }
    const auto it = std::ranges::find_if(list.items, [&](const models::ShotItem& i) { return i.id == change.item_id; });
    if (it == list.items.end()) {
        conflicts.push_back({change.item_id,
                             "Shot ini sudah tidak ada di shot list (shot list dibuat ulang di "
                             "laptop). Centang shot yang sesuai di daftar baru."});
        return false;
    }
    const bool differs = (change.checked && *change.checked != it->checked) || (change.note && change.note != it->note);
    if (!differs) {
        return false;
    }
    if (const auto& updated = it->updated_at; updated.has_value()) {
        const auto server = timestamp_to_unix(*updated);
        const auto client = timestamp_to_unix(when.value_or(""));
        if (server && client && *server > *client) {
            conflicts.push_back({change.item_id, std::format("\"{}\" sudah diubah di perangkat lain ({}). Perubahan "
                                                             "yang lebih baru itu yang dipakai.",
                                                             it->description, *updated)});
            return false;
        }
    }
    if (change.checked) {
        it->checked = *change.checked;
        it->checked_at = *when;
    }
    if (change.note) {
        if (change.note->empty()) {
            it->note.reset();
        } else {
            it->note = *change.note;
        }
    }
    it->updated_at = *when;
    return true;
}

Result<SyncResult> sync_shot_changes(models::ShotList& list, std::vector<ShotChange> changes, const std::string& now) {
    std::ranges::stable_sort(changes, [](const ShotChange& a, const ShotChange& b) {
        return timestamp_to_unix(a.changed_at).value_or(0) < timestamp_to_unix(b.changed_at).value_or(0);
    });
    SyncResult result;
    for (const auto& c : changes) {
        auto applied = apply_shot_change(list, c, result.conflicts);
        if (!applied) {
            return tl::unexpected(applied.error());
        }
        result.applied += *applied ? 1 : 0;
    }
    if (result.applied > 0) {
        ++list.revision;
        list.updated_at = now;
    }
    return result;
}

Result<ShotChange> shot_change_from_json(const nlohmann::json& body, std::string item_id, const std::string& now) {
    if (!body.is_object()) {
        return make_error(ErrorCode::InvalidArgument, "Setiap perubahan shot harus berupa objek JSON.");
    }
    if (item_id.empty()) {
        return make_error(ErrorCode::InvalidArgument, "Perubahan shot tanpa item_id.");
    }
    ShotChange change;
    change.item_id = std::move(item_id);
    change.changed_at = now;
    for (const auto& [key, value] : body.items()) {
        if (key == "checked" && value.is_boolean()) {
            change.checked = value.get<bool>();
        } else if (key == "note" && value.is_string()) {
            change.note = value.get<std::string>();
        } else if (key == "changed_at" && value.is_string()) {
            change.changed_at = value.get<std::string>();
        } else if (key != "item_id") {
            return make_error(ErrorCode::InvalidArgument,
                              std::format("Isian \"{}\" pada perubahan shot tidak dikenal atau tipenya salah "
                                          "(boleh: checked, note, changed_at).",
                                          key));
        }
    }
    return change;
}

void carry_over_checks(const models::ShotList& previous, models::ShotList& next) {
    for (auto& item : next.items) {
        const auto old =
            std::ranges::find_if(previous.items, [&](const models::ShotItem& i) { return i.id == item.id; });
        if (old == previous.items.end()) {
            continue;
        }
        item.checked = old->checked;
        item.checked_at = old->checked_at;
        item.note = old->note;
        item.updated_at = old->updated_at;
    }
}

}  // namespace tc
