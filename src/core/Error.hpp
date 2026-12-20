#pragma once

#include <string>
#include <utility>

#include <tl/expected.hpp>

namespace tc {

enum class ErrorCode {
    InvalidArgument,
    NotFound,
    Io,
    Parse,
    Validation,
    Unsupported,
    Process,
    Network,
    Timeout,
    Cancelled,
    Conflict,        // busy: another job or program is working on the same thing
    AwaitingAnswer,  // paste mode: the pipeline waits for the user to paste Claude's answer
    Internal,
};

// `message` is shown to the user and is written in Indonesian. It should say what
// happened and what to do next. `detail` carries technical context for the log.
struct Error {
    ErrorCode code{ErrorCode::Internal};
    std::string message;
    std::string detail;
};

template <class T>
using Result = tl::expected<T, Error>;

inline tl::unexpected<Error> make_error(ErrorCode code, std::string message, std::string detail = {}) {
    return tl::unexpected<Error>(Error{code, std::move(message), std::move(detail)});
}

}  // namespace tc
