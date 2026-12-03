#pragma once
// Error handling and small portability macros used across grimoire.

#include <stdexcept>
#include <string>

namespace grim {

// Every failed GRIM_CHECK throws this. Message includes file:line and the condition.
struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};

namespace detail {
[[noreturn]] inline void check_failed(const char* file, int line, const char* cond,
                                      const std::string& msg) {
    throw Error(std::string(file) + ":" + std::to_string(line) + ": check failed (" + cond +
                "): " + msg);
}
}  // namespace detail

}  // namespace grim

// The message expression is only evaluated when the check fails.
#define GRIM_CHECK(cond, msg)                                              \
    do {                                                                   \
        if (!(cond)) ::grim::detail::check_failed(__FILE__, __LINE__, #cond, (msg)); \
    } while (0)

#if defined(_MSC_VER) && !defined(__clang__)
#define GRIM_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#define GRIM_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif
