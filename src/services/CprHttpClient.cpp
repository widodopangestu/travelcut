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

}  // namespace tc
