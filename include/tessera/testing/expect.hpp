// SPDX-License-Identifier: MIT
//
// The assertion vocabulary of the repo's existing test style: a `main()` returning nonzero, a clear
// message on stderr, and a failure count (`docs/design/testing.md` section 12). This is *not* a
// test framework and not a runner: it is the four functions every `tests/unit/*_tests.cpp` already
// re-implements, so an app's test can stop re-implementing them and a `tessera_testing` failure
// reads like an engine test's failure.
//
// Why not adopt a framework instead: section 12 records that the decision to adopt one has not been
// made, and a testing target is the wrong place to make it. Everything here is header-only and
// `inline`, so a test that links `tessera_testing` and a test that links nothing both pay nothing
// for the parts they do not use.
//
// The failure count is per-binary, not per-test-case: `tessera_testing` has no registry, so a
// fixture class with several `test_*` methods (the existing style) shares one counter and one
// `main()`.

#pragma once

#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/telemetry.hpp"

#include <concepts>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace tessera::testing {

// The failure count of the test binary. Inline, so every TU of one executable increments the same
// variable without an out-of-line definition the linker would have to deduplicate.
inline int g_failures = 0;

// Every failure message in order, kept so a report writer (`junit.hpp`) can attribute messages to
// the case that produced them. Test-only and unbounded on purpose: a binary that fails thousands of
// assertions has a bigger problem than this vector.
inline std::vector<std::string> g_messages;

// Prints, counts and records one failure. The single place a failure is born.
inline void report_failure(const std::string& text) {
    err() << "FAIL: " << text << "\n";
    ++g_failures;
    g_messages.push_back(text);
    telemetry_note_failure();
}

// Records a failure and returns false, so a caller can write `return expect(...)`.
inline bool expect(bool condition, std::string_view message) {
    if (!condition) {
        report_failure(std::string(message));
    }
    return condition;
}

// How one value is printed in a mismatch message. Most types are streamable and need nothing; an
// enum class and a struct are not, and a comparison that prints `<unprintable>` is still a usable
// failure, which is why this degrades instead of refusing to compile. A test that wants a readable
// name for its own enum adds the operator in its own namespace, and `requires` picks it up.
template<typename T> void print_value(TextBuilder& out, const T& value) {
    if constexpr (std::is_scoped_enum_v<T> && !requires { tessera_test_name(value); }) {
        out << "enum(" << static_cast<long long>(value) << ")";
    } else if constexpr (requires { out << value; }) {
        out << value;
    } else {
        out << "<unprintable>";
    }
}

// The same, with the two values printed. `what` names the assertion, so the output says which
// comparison failed rather than leaving the caller to read two bare values.
template<typename Actual, typename Expected>
bool expect_eq(const Actual& actual, const Expected& expected, std::string_view what) {
    if (actual == expected) {
        return true;
    }
    TextBuilder text;
    text << what << "\n  expected: ";
    print_value(text, expected);
    text << "\n  actual:   ";
    print_value(text, actual);
    report_failure(text.str());
    return false;
}

// The exit code a `main()` returns: 0 when nothing failed. A test that ran zero assertions still
// exits 0, exactly as the existing suites do; an unrun test is caught by ctest naming it, not here.
[[nodiscard]] inline int failures() noexcept {
    return g_failures;
}

// One line naming the case that just ran, so a multi-case binary's failure is attributable. Printed
// unconditionally: a green suite's output is not read, and an environment-variable switch here
// would be the one place a test's behaviour depends on the machine it runs on.
inline void note_case(std::string_view name) {
    err() << "case: " << name << "\n";
    telemetry_note_case(name);
}

} // namespace tessera::testing
