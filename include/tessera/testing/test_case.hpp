// SPDX-License-Identifier: MIT
//
// The default test adapter (issue #839): named cases, discovery, `--filter` and JUnit output, with
// no dependency beyond the standard library. An app test is:
//
//     TESSERA_TEST_CASE("a tap increments") { ... testing::expect(...); }
//     TESSERA_TEST_MAIN()
//
// An app that prefers Catch2 or GoogleTest does not include this header; it installs a failure sink
// instead (docs/guides/testing-your-app.md section 2). The engine's own tests keep `main()` style.
//
// Cases must live in the test executable's own objects: a linker drops an object file of a static
// library that nothing references, and the registrations inside it with it.

#pragma once

#include "tessera/testing/expect.hpp"

#include <source_location>
#include <span>
#include <string_view>

namespace tessera::testing {

struct TestCase {
    std::string_view name;
    void (*body)();
    std::source_location where;
};

// Adds one case to the binary's registry. Called during static initialization by
// `TESSERA_TEST_CASE`; running out of memory there has no recovery, hence noexcept.
struct TestCaseRegistrar {
    TestCaseRegistrar(const char* name, void (*body)(),
                      std::source_location where = std::source_location::current()) noexcept;
};

[[nodiscard]] std::span<const TestCase> registered_test_cases() noexcept;

// Runs `cases` in (file, line) order, so the order does not depend on the link order.
//
//   --filter=<pattern>  run the matching cases; repeatable, any match selects. `*` and `?`
//                       match the whole name, a pattern without them matches a substring.
//   --list              print the selected names on stdout and run nothing.
//   --junit=<path>      also write a JUnit XML report (junit.hpp).
//   --help              print this list.
//
// Returns 0 when every selected case passed, 1 when a failure was reported, and 2 when the run
// could not be trusted: an unknown argument, no case selected, two cases with one name, or a report
// that could not be written. A case that throws fails and the next one runs.
[[nodiscard]] int run_test_cases(std::span<const TestCase> cases, int argc,
                                 const char* const* argv);

// `run_test_cases` over the registry.
[[nodiscard]] int run_tests(int argc, const char* const* argv);

} // namespace tessera::testing

#define TESSERA_TEST_CONCAT_IMPL_(a, b) a##b
#define TESSERA_TEST_CONCAT_(a, b) TESSERA_TEST_CONCAT_IMPL_(a, b)
#define TESSERA_TEST_CASE_IMPL_(name, function)                                                    \
    static void function();                                                                        \
    static const ::tessera::testing::TestCaseRegistrar TESSERA_TEST_CONCAT_(function, _registrar){ \
        name, &function};                                                                          \
    static void function()

// Declares and registers one case. At most one per source line.
#define TESSERA_TEST_CASE(name)                                                                    \
    TESSERA_TEST_CASE_IMPL_(name, TESSERA_TEST_CONCAT_(tessera_test_case_, __LINE__))

// The `main()` of a binary made of `TESSERA_TEST_CASE`s.
#define TESSERA_TEST_MAIN()                                                                        \
    int main(int argc, char** argv) {                                                              \
        return ::tessera::testing::run_tests(argc, argv);                                          \
    }
