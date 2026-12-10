// SPDX-License-Identifier: MIT

// The shared spelling rules for project-derived text that reaches generated C++
// (`include/tessera/compiler/spelling.hpp`, docs/design/security.md section 2). The readers, the
// IR validator and the emitters all call these, so the boundary is pinned here once: a value the
// emitter copies into a string literal cannot close it, and a type or include path is held to its
// grammar.

#include "tessera/compiler/spelling.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>

namespace {

namespace spelling = tessera::compiler::spelling;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void identifiers() {
    for (const std::string_view ok : {"a", "_a", "A1", "a_b9", "__x"}) {
        check(spelling::is_identifier(ok), std::string("identifier accepts ") + std::string(ok));
    }
    for (const std::string_view bad : {"", "1a", "a-b", "a b", "a::b", "a\n"}) {
        check(!spelling::is_identifier(bad), std::string("identifier rejects ") + std::string(bad));
    }
    for (const std::string_view ok : {"a", "a::b", "::a::b", "a::b::c", "::x"}) {
        check(spelling::is_qualified_identifier(ok),
              std::string("qualified identifier accepts ") + std::string(ok));
    }
    for (const std::string_view bad : {"", "a::", "::", "a:b", "a::b::", "a b", "a\nb"}) {
        check(!spelling::is_qualified_identifier(bad),
              std::string("qualified identifier rejects ") + std::string(bad));
    }
}

void type_spellings() {
    for (const std::string_view ok :
         {"demo::Navigator", "::a::B", "const demo::T&", "ns::Store<int>",
          "ns::Map<std::string, ns::Value>", "demo::T*", "demo::T *", "const ns::T<int>&",
          "ns::Outer<ns::Inner<ns::T>>"}) {
        check(spelling::is_cpp_type_spelling(ok), std::string("type accepts ") + std::string(ok));
    }
    for (const std::string_view bad : {"", "demo::Nav\"; int x; //", "a::b\n#include <x>", "a;b",
                                       "a{b}", "a\"b", "a\\b", "a#b", "const", "int x"}) {
        check(!spelling::is_cpp_type_spelling(bad),
              std::string("type rejects ") + std::string(bad));
    }
    // Deeply nested template arguments are rejected rather than recursing without bound.
    std::string deep;
    for (int i = 0; i < 40; ++i) {
        deep += "a::B<";
    }
    check(!spelling::is_cpp_type_spelling(deep), "an over-deep template spelling is rejected");
}

void include_paths() {
    for (const std::string_view ok :
         {"a.hpp", "demo/a.hpp", "tessera/appfw/http_service.hpp", "a/b/c.hpp"}) {
        check(spelling::is_include_path(ok), std::string("include accepts ") + std::string(ok));
    }
    for (const std::string_view bad :
         {"", "/abs/a.hpp", "C:/a.hpp", "../a.hpp", "a/../b.hpp", "a//b.hpp", "./a.hpp",
          "a.hpp\"\n#include <x>", "a\\b.hpp", "a'b.hpp", "a#b.hpp", "a\nb.hpp"}) {
        check(!spelling::is_include_path(bad), std::string("include rejects ") + std::string(bad));
    }
}

void escaping() {
    check(spelling::escape_cpp_string("plain") == "plain", "plain text is unchanged");
    check(spelling::escape_cpp_string("a\"b") == "a\\\"b", "a quote is escaped");
    check(spelling::escape_cpp_string("a\\b") == "a\\\\b", "a backslash is escaped");
    check(spelling::escape_cpp_string("a\nb\rc\td") == "a\\nb\\rc\\td",
          "newline, carriage return and tab are escaped");
    check(spelling::escape_cpp_string(std::string_view("a\x01"
                                                       "b",
                                                       3)) == "a\\001b",
          "a control byte is escaped");
    check(spelling::cpp_string_literal("x") == "\"x\"", "the literal wraps the escaped text");
    // A path with a newline stays one literal, which is the #1489/#1502 property.
    check(spelling::cpp_string_literal("ui/a\nb.css") == "\"ui/a\\nb.css\"",
          "a stylesheet path with a newline is one escaped literal");
}

} // namespace

int main() {
    identifiers();
    type_spellings();
    include_paths();
    escaping();
    if (failures != 0) {
        tessera::testing::err() << "spelling: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "spelling: ok\n";
    return 0;
}
