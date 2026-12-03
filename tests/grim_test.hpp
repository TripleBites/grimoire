#pragma once
// Tiny zero-dependency test harness for grimoire.
//
//   TEST_CASE("name") { CHECK(x == 1); CHECK_EQ(a, b); CHECK_NEAR(x, y, 1e-5); }
//   CHECK_*   records a failure and keeps going.
//   REQUIRE*  records a failure and stops the current test case.
//
// Run all:          ./grimoire_tests
// Run a subset:     ./grimoire_tests ternary      (substring match on test name)

#include <cmath>
#include <cstdio>
#include <exception>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace grim::test {

struct Case {
    const char* name;
    void (*fn)();
    const char* file;
    int line;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> r;
    return r;
}

inline int& current_failures() {
    static int n = 0;
    return n;
}

struct Registrar {
    Registrar(const char* name, void (*fn)(), const char* file, int line) {
        registry().push_back({name, fn, file, line});
    }
};

struct AbortCase {};  // thrown by REQUIRE

inline void report(const char* file, int line, const std::string& msg) {
    ++current_failures();
    std::cerr << "    " << file << ":" << line << ": " << msg << "\n";
}

template <class T>
std::string show(const T& v) {
    std::ostringstream os;
    if constexpr (requires { os << v; }) os << v;
    else os << "<unprintable>";
    return os.str();
}

inline int run_all(int argc, char** argv) {
    const std::string filter = argc > 1 ? argv[1] : "";
    int passed = 0, failed = 0;
    for (const Case& c : registry()) {
        if (!filter.empty() && std::string(c.name).find(filter) == std::string::npos) continue;
        current_failures() = 0;
        try {
            c.fn();
        } catch (const AbortCase&) {
        } catch (const std::exception& e) {
            report(c.file, c.line, std::string("unexpected exception: ") + e.what());
        } catch (...) {
            report(c.file, c.line, "unexpected non-std exception");
        }
        if (current_failures() == 0) {
            ++passed;
            std::cout << "[ ok ] " << c.name << "\n";
        } else {
            ++failed;
            std::cout << "[FAIL] " << c.name << "  (" << current_failures() << " failure(s))\n";
        }
    }
    std::cout << "\n" << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}

}  // namespace grim::test

#define GRIM_TEST_CAT2(a, b) a##b
#define GRIM_TEST_CAT(a, b) GRIM_TEST_CAT2(a, b)

#define TEST_CASE(name)                                                                    \
    static void GRIM_TEST_CAT(grim_test_fn_, __LINE__)();                                  \
    static ::grim::test::Registrar GRIM_TEST_CAT(grim_test_reg_, __LINE__)(                \
        name, &GRIM_TEST_CAT(grim_test_fn_, __LINE__), __FILE__, __LINE__);                \
    static void GRIM_TEST_CAT(grim_test_fn_, __LINE__)()

#define GRIM_TEST_FAIL_(msg, fatal)                                                        \
    do {                                                                                   \
        ::grim::test::report(__FILE__, __LINE__, (msg));                                   \
        if (fatal) throw ::grim::test::AbortCase{};                                        \
    } while (0)

#define GRIM_TEST_BOOL_(expr, fatal)                                                       \
    do {                                                                                   \
        if (!(expr)) GRIM_TEST_FAIL_(std::string("CHECK(") + #expr + ") failed", fatal);   \
    } while (0)

#define GRIM_TEST_EQ_(a, b, fatal)                                                         \
    do {                                                                                   \
        const auto& grim_a_ = (a);                                                         \
        const auto& grim_b_ = (b);                                                         \
        if (!(grim_a_ == grim_b_))                                                         \
            GRIM_TEST_FAIL_(std::string("CHECK_EQ(") + #a + ", " + #b + ") failed: " +    \
                                ::grim::test::show(grim_a_) + " vs " +                     \
                                ::grim::test::show(grim_b_),                               \
                            fatal);                                                        \
    } while (0)

#define CHECK(expr) GRIM_TEST_BOOL_(expr, false)
#define REQUIRE(expr) GRIM_TEST_BOOL_(expr, true)
#define CHECK_EQ(a, b) GRIM_TEST_EQ_(a, b, false)
#define REQUIRE_EQ(a, b) GRIM_TEST_EQ_(a, b, true)

#define CHECK_NEAR(a, b, tol)                                                              \
    do {                                                                                   \
        const double grim_a_ = static_cast<double>(a);                                     \
        const double grim_b_ = static_cast<double>(b);                                     \
        if (!(std::fabs(grim_a_ - grim_b_) <= static_cast<double>(tol)))                   \
            GRIM_TEST_FAIL_(std::string("CHECK_NEAR(") + #a + ", " + #b + ") failed: " +  \
                                std::to_string(grim_a_) + " vs " + std::to_string(grim_b_) + \
                                " (tol " + std::to_string(static_cast<double>(tol)) + ")", \
                            false);                                                        \
    } while (0)

// Passes if `expr` throws an exception of type `type` (or derived).
#define CHECK_THROWS_AS(expr, type)                                                        \
    do {                                                                                   \
        bool grim_threw_ = false;                                                          \
        try {                                                                              \
            (void)(expr);                                                                  \
        } catch (const type&) {                                                            \
            grim_threw_ = true;                                                            \
        } catch (...) {                                                                    \
        }                                                                                  \
        if (!grim_threw_)                                                                  \
            GRIM_TEST_FAIL_(std::string("CHECK_THROWS_AS(") + #expr + ", " + #type +      \
                                ") did not throw " #type,                                  \
                            false);                                                        \
    } while (0)
