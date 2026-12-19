#include "services/HttpClient.hpp"

#include <algorithm>
#include <cctype>

#include <cpr/cpr.h>
#include <spdlog/spdlog.h>

namespace tc {

Error transport_error(bool timed_out, const std::string& url, const std::string& detail) {
    std::string lower = detail;
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const bool connecting = lower.find("connect") != std::string::npos;
    if (timed_out && !connecting) {
        return Error{ErrorCode::Timeout, "Tidak ada jawaban dari " + url + ".", detail};
    }
    return Error{ErrorCode::Network, "Tidak bisa terhubung ke " + url + ".", detail};
}

std::chrono::milliseconds connect_timeout(std::chrono::milliseconds request_timeout) {
    constexpr std::chrono::milliseconds kMaxConnect = std::chrono::seconds(10);
    return std::min(request_timeout, kMaxConnect);
}

namespace {

Result<HttpResponse> finish(const cpr::Response& response, const std::string& url) {
    if (response.error.code != cpr::ErrorCode::OK) {
        return tl::unexpected(
            transport_error(response.error.code == cpr::ErrorCode::OPERATION_TIMEDOUT, url, response.error.message));
    }
    return HttpResponse{response.status_code, response.text};
}

}  // namespace

Result<HttpResponse> CprHttpClient::get(const std::string& url, std::chrono::milliseconds timeout) {
    spdlog::debug("HTTP GET {}", url);
    const cpr::Response response =
        cpr::Get(cpr::Url{url}, cpr::Timeout{timeout}, cpr::ConnectTimeout{connect_timeout(timeout)});
    return finish(response, url);
}

Result<HttpResponse> CprHttpClient::post_json(const std::string& url, const std::string& body,
                                              std::chrono::milliseconds timeout, std::stop_token stop) {
    spdlog::debug("HTTP POST {} ({} byte)", url, body.size());
    // Returning false from the progress callback aborts the transfer.
    const cpr::ProgressCallback progress([&stop](cpr::cpr_off_t /*dl_total*/, cpr::cpr_off_t /*dl_now*/,
                                                 cpr::cpr_off_t /*ul_total*/, cpr::cpr_off_t /*ul_now*/,
                                                 intptr_t /*user*/) { return !stop.stop_requested(); });
    const cpr::Response response =
        cpr::Post(cpr::Url{url}, cpr::Body{body}, cpr::Header{{"Content-Type", "application/json"}},
                  cpr::Timeout{timeout}, cpr::ConnectTimeout{connect_timeout(timeout)}, progress);
    if (stop.stop_requested()) {
        return make_error(ErrorCode::Cancelled, "Permintaan ke " + url + " dibatalkan.");
    }
    return finish(response, url);
}

}  // namespace tc
