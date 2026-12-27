#pragma once

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace opi_test {

struct Case {
    std::string name;
    void (*fn)();
};

inline std::vector<Case>& Registry() {
    static std::vector<Case> cases;
    return cases;
}

inline int& FailCount() {
    static int fails = 0;
    return fails;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) {
        Registry().push_back({name, fn});
    }
};

inline void Check(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::cerr << "  [FAIL] " << file << ":" << line << ": " << expr << "\n";
        ++FailCount();
    }
}

template <typename A, typename B>
inline void CheckEq(const A& a, const B& b, const char* ea, const char* eb, const char* file, int line) {
    if (!(a == b)) {
        std::cerr << "  [FAIL] " << file << ":" << line << ": " << ea << " != " << eb
                  << " (got '" << a << "' vs '" << b << "')\n";
        ++FailCount();
    }
}

inline void CheckNear(double a, double b, double eps, const char* expr, const char* file, int line) {
    if (std::fabs(a - b) > eps) {
        std::cerr << "  [FAIL] " << file << ":" << line << ": " << expr
                  << " (got " << a << " vs " << b << ", eps=" << eps << ")\n";
        ++FailCount();
    }
}

inline int RunAll() {
    int passed = 0;
    for (const auto& c : Registry()) {
        const int before = FailCount();
        c.fn();
        if (FailCount() == before) {
            std::cout << "[PASS] " << c.name << "\n";
            ++passed;
        } else {
            std::cout << "[FAIL] " << c.name << "\n";
        }
    }
    std::cout << passed << "/" << Registry().size() << " test cases passed.\n";
    return FailCount() == 0 ? 0 : 1;
}

} // namespace opi_test

#define TEST_CASE(name)                                           \
    static void name();                                           \
    static opi_test::Registrar reg_##name(#name, &name);          \
    static void name()

#define REQUIRE(expr) opi_test::Check(static_cast<bool>(expr), #expr, __FILE__, __LINE__)
#define REQUIRE_EQ(a, b) opi_test::CheckEq((a), (b), #a, #b, __FILE__, __LINE__)
#define REQUIRE_NEAR(a, b, eps) opi_test::CheckNear((a), (b), (eps), #a " ~= " #b, __FILE__, __LINE__)

#define OPI_TEST_MAIN() int main() { return opi_test::RunAll(); }
