#pragma once

#include <chrono>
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
};

class CprHttpClient final : public IHttpClient {
public:
    Result<HttpResponse> get(const std::string& url, std::chrono::milliseconds timeout) override;
};

}  // namespace tc
