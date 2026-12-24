#include "services/ProcessRunner.hpp"

#include <system_error>

#include <spdlog/spdlog.h>
#include <reproc++/drain.hpp>
#include <reproc++/reproc.hpp>

namespace tc {

namespace {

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

}  // namespace

Result<ProcessResult> ReprocProcessRunner::run(const std::vector<std::string>& argv, const ProcessOptions& options) {
    if (argv.empty()) {
        return make_error(ErrorCode::InvalidArgument, "Perintah kosong.", "argv is empty");
    }
    spdlog::debug("menjalankan: {}", quote_for_log(argv));

    reproc::options opts;
    opts.redirect.in.type = reproc::redirect::discard;
    std::string working_dir;
    if (options.working_dir) {
        working_dir = options.working_dir->string();
        opts.working_directory = working_dir.c_str();
    }
    opts.deadline = reproc::milliseconds(options.timeout.count());
    opts.stop = {{reproc::stop::terminate, reproc::milliseconds(2000)},  // NOLINT(readability-magic-numbers)
                 {reproc::stop::kill, reproc::milliseconds(2000)},       // NOLINT(readability-magic-numbers)
                 {reproc::stop::noop, reproc::milliseconds(0)}};

    reproc::process process;
    if (const std::error_code ec = process.start(argv, opts); ec) {
        if (ec == std::errc::no_such_file_or_directory) {
            return make_error(ErrorCode::NotFound, "Program \"" + argv.front() + "\" tidak ditemukan.", ec.message());
        }
        return make_error(ErrorCode::Process, "Program \"" + argv.front() + "\" tidak bisa dijalankan.", ec.message());
    }

    ProcessResult result;
    reproc::sink::string out_sink(result.out);
    reproc::sink::string err_sink(result.err);
    if (const std::error_code ec = reproc::drain(process, out_sink, err_sink); ec) {
        if (ec == std::errc::timed_out) {
            process.stop(opts.stop);
            return make_error(ErrorCode::Timeout,
                              "Program \"" + argv.front() + "\" tidak selesai dalam " +
                                  std::to_string(options.timeout.count() / 1000) +
                                  " detik.",  // NOLINT(readability-magic-numbers)
                              ec.message());
        }
        return make_error(ErrorCode::Process, "Output program \"" + argv.front() + "\" tidak bisa dibaca.",
                          ec.message());
    }
    auto [status, ec] = process.wait(reproc::infinite);
    if (ec) {
        return make_error(ErrorCode::Process, "Program \"" + argv.front() + "\" berhenti tidak normal.", ec.message());
    }
    result.exit_code = status;
    spdlog::debug("selesai (kode {}): {}", status, argv.front());
    return result;
}

}  // namespace tc
