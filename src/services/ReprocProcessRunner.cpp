#include <array>
#include <cstdint>
#include <system_error>

#include <spdlog/spdlog.h>
#include <reproc++/reproc.hpp>

#include "services/ProcessRunner.hpp"

namespace tc {

namespace {

constexpr auto kPollInterval = std::chrono::milliseconds(100);
constexpr std::size_t kReadChunk = 16384;

std::string quote_for_log(const std::vector<std::string>& argv) {
    std::string line;
    for (const auto& arg : argv) {
        if (!line.empty()) {
            line += ' ';
        }
        const bool needs_quotes = arg.empty() || arg.find_first_of(" \t\"'") != std::string::npos;
        line += needs_quotes ? "\"" + arg + "\"" : arg;
    }
    return line;
}

// Splits stdout into lines for ProcessOptions::on_stdout_line.
class LineSplitter {
public:
    explicit LineSplitter(const std::function<void(std::string_view)>& callback) : callback_(callback) {}

    void feed(std::string_view chunk) {
        if (!callback_) {
            return;
        }
        pending_.append(chunk);
        std::size_t start = 0;
        for (std::size_t nl = pending_.find('\n'); nl != std::string::npos; nl = pending_.find('\n', start)) {
            std::string_view line(pending_.data() + start, nl - start);  // NOLINT
            if (!line.empty() && line.back() == '\r') {
                line.remove_suffix(1);
            }
            callback_(line);
            start = nl + 1;
        }
        pending_.erase(0, start);
    }

    void finish() {
        if (callback_ && !pending_.empty()) {
            callback_(pending_);
            pending_.clear();
        }
    }

private:
    const std::function<void(std::string_view)>& callback_;
    std::string pending_;
};

}  // namespace

Result<ProcessResult> ReprocProcessRunner::run(const std::vector<std::string>& argv, const ProcessOptions& options) {
    if (argv.empty()) {
        return make_error(ErrorCode::InvalidArgument, "Perintah kosong.", "argv is empty");
    }
    spdlog::debug("menjalankan: {}", quote_for_log(argv));

    reproc::options opts;
    if (options.inherit_stdio) {
        opts.redirect.parent = true;
    } else {
        opts.redirect.in.type = reproc::redirect::discard;
        opts.redirect.out.type = reproc::redirect::pipe;
        opts.redirect.err.type = reproc::redirect::pipe;  // reproc's default for stderr is the parent's
    }
    std::string working_dir;
    if (options.working_dir) {
        working_dir = options.working_dir->string();
        opts.working_directory = working_dir.c_str();
    }
    const reproc::stop_actions stop_actions{{reproc::stop::terminate, reproc::milliseconds(2000)},
                                            {reproc::stop::kill, reproc::milliseconds(2000)},
                                            {reproc::stop::noop, reproc::milliseconds(0)}};
    opts.stop = stop_actions;

    reproc::process process;
    if (const std::error_code ec = process.start(argv, opts); ec) {
        if (ec == std::errc::no_such_file_or_directory) {
            return make_error(ErrorCode::NotFound, "Program \"" + argv.front() + "\" tidak ditemukan.", ec.message());
        }
        return make_error(ErrorCode::Process, "Program \"" + argv.front() + "\" tidak bisa dijalankan.", ec.message());
    }

    const auto deadline = std::chrono::steady_clock::now() + options.timeout;
    const auto timed_out = [&]() -> Error {
        process.stop(stop_actions);
        return Error{ErrorCode::Timeout,
                     "Program \"" + argv.front() + "\" tidak selesai dalam " +
                         std::to_string(std::chrono::duration_cast<std::chrono::seconds>(options.timeout).count()) +
                         " detik.",
                     quote_for_log(argv)};
    };
    const auto cancelled = [&]() -> Error {
        process.stop(stop_actions);
        spdlog::debug("dibatalkan: {}", argv.front());
        return Error{ErrorCode::Cancelled, "Proses dibatalkan.", argv.front()};
    };

    ProcessResult result;
    LineSplitter lines(options.on_stdout_line);
    std::array<std::uint8_t, kReadChunk> buffer{};
    bool out_open = !options.inherit_stdio;
    bool err_open = !options.inherit_stdio;
    while (out_open || err_open) {
        if (options.stop.stop_requested()) {
            return tl::unexpected(cancelled());
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return tl::unexpected(timed_out());
        }
        const int interests = (out_open ? reproc::event::out : 0) | (err_open ? reproc::event::err : 0);
        auto [events, ec] = process.poll(interests, kPollInterval);
        if (ec == std::errc::timed_out) {
            continue;
        }
        if (ec == std::errc::broken_pipe) {
            break;  // both streams closed
        }
        if (ec) {
            return make_error(ErrorCode::Process, "Output program \"" + argv.front() + "\" tidak bisa dibaca.",
                              ec.message());
        }
        for (const auto stream : {reproc::stream::out, reproc::stream::err}) {
            const bool is_out = stream == reproc::stream::out;
            if ((events & (is_out ? reproc::event::out : reproc::event::err)) == 0) {
                continue;
            }
            auto [size, read_ec] = process.read(stream, buffer.data(), buffer.size());
            if (read_ec == std::errc::broken_pipe) {
                (is_out ? out_open : err_open) = false;
                continue;
            }
            if (read_ec) {
                return make_error(ErrorCode::Process, "Output program \"" + argv.front() + "\" tidak bisa dibaca.",
                                  read_ec.message());
            }
            const std::string_view chunk(reinterpret_cast<const char*>(buffer.data()),  // NOLINT
                                         size);
            if (is_out && options.on_stdout_data) {
                options.on_stdout_data(chunk);
            } else if (is_out) {
                result.out.append(chunk);
                lines.feed(chunk);
            } else {
                result.err.append(chunk);
            }
        }
    }
    lines.finish();

    for (;;) {
        if (options.stop.stop_requested()) {
            return tl::unexpected(cancelled());
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return tl::unexpected(timed_out());
        }
        auto [status, ec] = process.wait(kPollInterval);
        if (ec == std::errc::timed_out) {
            continue;
        }
        if (ec) {
            return make_error(ErrorCode::Process, "Program \"" + argv.front() + "\" berhenti tidak normal.",
                              ec.message());
        }
        result.exit_code = status;
        break;
    }
    spdlog::debug("selesai (kode {}): {}", result.exit_code, argv.front());
    return result;
}

}  // namespace tc
