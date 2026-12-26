#pragma once

#include <iostream>

namespace cijing::test {
inline int checks = 0;
inline int failures = 0;

inline void check(bool cond, const char* expr, const char* file, int line) {
    ++checks;
    if (!cond) {
        ++failures;
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
    }
}
} // namespace cijing::test

#define CHECK(expr) ::cijing::test::check((expr), #expr, __FILE__, __LINE__)
