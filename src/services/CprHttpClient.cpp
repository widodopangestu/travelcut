#include "services/HttpClient.hpp"

#include <cpr/cpr.h>
#include <spdlog/spdlog.h>

namespace tc {

Result<HttpResponse> CprHttpClient::get(const std::string& url, std::chrono::milliseconds timeout) {
    spdlog::debug("HTTP GET {}", url);
    const cpr::Response response = cpr::Get(cpr::Url{url}, cpr::Timeout{timeout});
    if (response.error.code == cpr::ErrorCode::OPERATION_TIMEDOUT) {
        return make_error(ErrorCode::Timeout, "Tidak ada jawaban dari " + url + ".", response.error.message);
    }
    if (response.error.code != cpr::ErrorCode::OK) {
        return make_error(ErrorCode::Network, "Tidak bisa terhubung ke " + url + ".", response.error.message);
    }
    return HttpResponse{response.status_code, response.text};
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
                  cpr::Timeout{timeout}, progress);
    if (stop.stop_requested()) {
        return make_error(ErrorCode::Cancelled, "Permintaan ke " + url + " dibatalkan.");
    }
    if (response.error.code == cpr::ErrorCode::OPERATION_TIMEDOUT) {
        return make_error(ErrorCode::Timeout, "Tidak ada jawaban dari " + url + ".", response.error.message);
    }
    if (response.error.code != cpr::ErrorCode::OK) {
        return make_error(ErrorCode::Network, "Tidak bisa terhubung ke " + url + ".", response.error.message);
    }
    return HttpResponse{response.status_code, response.text};
}

}  // namespace tc
