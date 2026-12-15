// Just enough of a test framework: named cases, a tolerance check that prints both numbers, and a
// non-zero exit code. The suite runs natively and as WebAssembly, so fewer dependencies is a feature.
#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <string_view>
#include <vector>

namespace check {

struct Case {
    const char* name;
    std::function<void()> body;
};

inline std::vector<Case>& cases() {
    static std::vector<Case> all;
    return all;
}
inline int& failures() {
    static int count = 0;
    return count;
}
struct Register {
    Register(const char* name, std::function<void()> body) { cases().push_back({name, body}); }
};

inline void isTrue(bool ok, const char* expression, const char* file, int line) {
    if (ok) return;
    ++failures();
    std::printf("    %s:%d: %s\n", file, line, expression);
}
inline void near(double actual, double expected, double tolerance, const char* expression,
                 const char* file, int line) {
    if (std::abs(actual - expected) <= tolerance) return;
    ++failures();
    std::printf("    %s:%d: %s = %.9g, expected %.9g +- %.3g\n", file, line, expression, actual,
                expected, tolerance);
}

inline int run(std::string_view filter) {
    int failed = 0, executed = 0;
    for (const Case& c : cases()) {
        if (std::string_view(c.name).find(filter) == std::string_view::npos) continue;
        const int before = failures();
        c.body();
        const bool ok = failures() == before;
        std::printf("%s  %s\n", ok ? "ok  " : "FAIL", c.name);
        failed += ok ? 0 : 1;
        ++executed;
    }
    std::printf("%d of %d cases passed\n", executed - failed, executed);
    return failed == 0 && executed > 0 ? 0 : 1;
}

}  // namespace check

#define CHECK_JOIN2(a, b) a##b
#define CHECK_JOIN(a, b) CHECK_JOIN2(a, b)
#define TEST_CASE(name)                                                            \
    static void CHECK_JOIN(test_, __LINE__)();                                     \
    static const check::Register CHECK_JOIN(reg_, __LINE__){name,                  \
                                                            CHECK_JOIN(test_, __LINE__)}; \
    static void CHECK_JOIN(test_, __LINE__)()
#define CHECK(expr) check::isTrue((expr), #expr, __FILE__, __LINE__)
#define CHECK_NEAR(a, b, tol) check::near((a), (b), (tol), #a, __FILE__, __LINE__)
