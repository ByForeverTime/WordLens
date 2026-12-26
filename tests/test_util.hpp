#pragma once

#include <iostream>

namespace wordlens::test {
inline int checks = 0;
inline int failures = 0;

inline void check(bool cond, const char* expr, const char* file, int line) {
    ++checks;
    if (!cond) {
        ++failures;
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
    }
}
} // namespace wordlens::test

#define CHECK(expr) ::wordlens::test::check((expr), #expr, __FILE__, __LINE__)
