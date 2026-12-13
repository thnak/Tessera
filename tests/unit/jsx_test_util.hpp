// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>

namespace jsx_test {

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

// "CODE1;CODE2;" in report order.
template<typename Result> std::string codes(const Result& result) {
    std::string out;
    for (const auto& diagnostic : result.diagnostics) {
        out += std::string(diagnostic.code) + ";";
    }
    return out;
}

// The first diagnostic, or an empty one, so a broken parser fails a check instead of indexing an
// empty vector.
template<typename Result> tessera::compiler::jsx::Diagnostic first_diag(const Result& result) {
    if (result.diagnostics.empty()) {
        return tessera::compiler::jsx::Diagnostic{
            "<none>", tessera::compiler::jsx::Severity::Error, {}, {}, {}, std::nullopt, {}};
    }
    return result.diagnostics.front();
}

// One letter per module item: V for valid, I for invalid.
template<typename Result> std::string validity_text(const Result& result) {
    std::string out;
    if (result.root) {
        for (const auto& item : result.root->items) {
            out += item.valid ? 'V' : 'I';
        }
    }
    return out;
}

inline std::string dump_expr(std::string_view source) {
    const auto result = tessera::compiler::jsx::parse_expression(source);
    return result.root ? tessera::compiler::jsx::dump(*result.root) : "<null>";
}

inline std::string dump_jsx(std::string_view source) {
    const auto result = tessera::compiler::jsx::parse_jsx_element(source);
    return result.root ? tessera::compiler::jsx::dump(*result.root) : "<null>";
}

inline std::string dump_type(std::string_view source) {
    const auto result = tessera::compiler::jsx::parse_type(source);
    return result.root ? tessera::compiler::jsx::dump(*result.root) : "<null>";
}

inline std::string dump_module(std::string_view source) {
    const auto result = tessera::compiler::jsx::parse_module(source);
    return result.root ? tessera::compiler::jsx::dump(*result.root) : "<null>";
}

inline int finish(const char* name) {
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << name << " passed\n";
    return 0;
}

} // namespace jsx_test
