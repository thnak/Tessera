// SPDX-License-Identifier: MIT
//
// The assertion vocabulary: a failure count, a clear message and one seam. It serves both a plain
// `main()` returning `failures()` (the engine's own style) and the in-tree runner of
// `test_case.hpp` (docs/design/app-testing-tsx.md, option D with A as the default adapter).
//
// Every failure is born in `report_failure`, which counts it and then hands it to one replaceable
// sink. An app that uses Catch2 or GoogleTest installs a sink that forwards to that framework
// (docs/guides/testing-your-app.md), so nothing here depends on one. Counting happens before the
// sink and cannot be replaced: a sink can never turn a failing `main()` or runner green.

#pragma once

#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/telemetry.hpp"

#include <concepts>
#include <source_location>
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

// One failure as the sink sees it. `message` is only valid during the call. `where` is the
// assertion's call site, which a framework adapter needs to point at the test rather than at
// itself.
struct Failure {
    std::string_view message;
    std::source_location where;
};

// A plain function pointer: a capture-less lambda converts, and nothing is allocated.
using FailureSink = void (*)(const Failure&);

// The default sink: one `FAIL:` line on stderr.
inline void print_failure(const Failure& failure) {
    err() << "FAIL: " << failure.message << "\n";
}

inline FailureSink g_failure_sink = &print_failure;

// Replaces the sink for the whole binary and returns the previous one. Null restores the default.
inline FailureSink set_failure_sink(FailureSink sink) noexcept {
    const FailureSink previous = g_failure_sink;
    g_failure_sink = sink != nullptr ? sink : &print_failure;
    return previous;
}

// Counts and records one failure, then tells the sink. The single place a failure is born.
inline void report_failure(const std::string& text,
                           std::source_location where = std::source_location::current()) {
    ++g_failures;
    g_messages.push_back(text);
    telemetry_note_failure();
    g_failure_sink(Failure{text, where});
}

// Records a failure and returns false, so a caller can write `return expect(...)`.
inline bool expect(bool condition, std::string_view message,
                   std::source_location where = std::source_location::current()) {
    if (!condition) {
        report_failure(std::string(message), where);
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
bool expect_eq(const Actual& actual, const Expected& expected, std::string_view what,
               std::source_location where = std::source_location::current()) {
    if (actual == expected) {
        return true;
    }
    TextBuilder text;
    text << what << "\n  expected: ";
    print_value(text, expected);
    text << "\n  actual:   ";
    print_value(text, actual);
    report_failure(text.str(), where);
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
