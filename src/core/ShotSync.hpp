#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/Error.hpp"
#include "core/JsonHelpers.hpp"
#include "core/Models.hpp"

namespace tc {

// One change made on location (mode Di Lokasi), possibly while offline.
struct ShotChange {
    std::string item_id;
    std::optional<bool> checked;
    std::optional<std::string> note;
    std::string changed_at;  // when the change was made on the phone (ISO-8601)
};
TC_DEFINE_JSON(ShotChange, item_id, checked, note, changed_at)

struct SyncConflict {
    std::string item_id;
    std::string reason;  // Indonesian, shown on the phone
};
TC_DEFINE_JSON(SyncConflict, item_id, reason)

struct SyncResult {
    int applied{0};
    std::vector<SyncConflict> conflicts;
};

// Applies one change. The newer change wins: a change older than the item's last update that
// would set a different value is a conflict and the server value stays. Changes to items that
// no longer exist (the list was made again) are conflicts too. Errors only for bad input.
Result<bool> apply_shot_change(models::ShotList& list, const ShotChange& change, std::vector<SyncConflict>& conflicts);

// Applies changes in the order they were made; bumps revision and updated_at when anything
// changed.
Result<SyncResult> sync_shot_changes(models::ShotList& list, std::vector<ShotChange> changes, const std::string& now);

// A change sent by the GUI: {"checked"?: bool, "note"?: string, "changed_at"?: ISO-8601}.
// `item_id` comes from the URL (or the change's own "item_id"); without "changed_at" the change
// is dated `now` (an online tick).
Result<ShotChange> shot_change_from_json(const nlohmann::json& body, std::string item_id, const std::string& now);

// Carries ticks and notes over to a newly generated list for items with the same id.
void carry_over_checks(const models::ShotList& previous, models::ShotList& next);

}  // namespace tc
