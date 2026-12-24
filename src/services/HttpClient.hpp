#pragma once

#include <chrono>
#include <stop_token>
#include <string>

#include "core/Error.hpp"

namespace tc {

struct HttpResponse {
    long status{0};
    std::string body;
};

// Minimal HTTP client used for the local Ollama REST API. A connection failure is an error;
// any HTTP status (including 4xx/5xx) is returned for the caller to inspect.
class IHttpClient {
public:
    IHttpClient() = default;
    virtual ~IHttpClient() = default;
    IHttpClient(const IHttpClient&) = delete;
    IHttpClient& operator=(const IHttpClient&) = delete;
    IHttpClient(IHttpClient&&) = delete;
    IHttpClient& operator=(IHttpClient&&) = delete;

    virtual Result<HttpResponse> get(const std::string& url, std::chrono::milliseconds timeout) = 0;
    // POST with a JSON body. Stops early with ErrorCode::Cancelled when `stop` is requested.
    virtual Result<HttpResponse> post_json(const std::string& url, const std::string& body,
                                           std::chrono::milliseconds timeout, std::stop_token stop) = 0;
};

// Maps a failed transfer to an error. A timeout while still connecting (libcurl: "Failed to
// connect …" / "Connection timed out …") is ErrorCode::Network: the server cannot be reached.
// Only a timeout while waiting for the answer is ErrorCode::Timeout.
Error transport_error(bool timed_out, const std::string& url, const std::string& detail);

// Connecting never waits longer than 10 s, even when the answer may take minutes.
std::chrono::milliseconds connect_timeout(std::chrono::milliseconds request_timeout);

class CprHttpClient final : public IHttpClient {
public:
    Result<HttpResponse> get(const std::string& url, std::chrono::milliseconds timeout) override;
    Result<HttpResponse> post_json(const std::string& url, const std::string& body, std::chrono::milliseconds timeout,
                                   std::stop_token stop) override;
};

}  // namespace tc
