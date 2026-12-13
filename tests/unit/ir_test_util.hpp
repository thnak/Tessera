// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/testing/err_stream.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace ir_test {

inline int failures = 0;

inline void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

inline void check_eq(const std::string& actual, const std::string& expected,
                     std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

// Empty string when the file cannot be read, so a missing golden fails the comparison.
inline std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    return text.str();
}

inline int finish(const char* name) {
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << name << " passed\n";
    return 0;
}

} // namespace ir_test
