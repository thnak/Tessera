// SPDX-License-Identifier: MIT
//
// The default adapter's contract (issue #839): registration, order, `--filter`, `--list`, the exit
// codes, JUnit output and the failure sink. A plain `main()`, as every engine test, so the runner
// is not the thing that judges itself. The failing cases below are the subject, so each run is
// followed by restoring the counter.

#include "tessera/testing/test_case.hpp"

#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace testing = tessera::testing;

std::vector<std::string> g_ran;
std::vector<std::string> g_seen;
std::uint_least32_t g_seen_line = 0;
std::uint_least32_t g_expected_line = 0;

} // namespace

TESSERA_TEST_CASE("alpha passes") {
    g_ran.emplace_back("alpha");
}

TESSERA_TEST_CASE("beta fails") {
    g_ran.emplace_back("beta");
    g_expected_line = std::source_location::current().line() + 1;
    testing::expect(false, "beta is wrong");
}

TESSERA_TEST_CASE("gamma throws") {
    g_ran.emplace_back("gamma");
    throw std::runtime_error("boom");
}

TESSERA_TEST_CASE("delta passes") {
    g_ran.emplace_back("delta");
}

namespace {

struct Run {
    int code = 0;
    int failures = 0;
    std::vector<std::string> ran;
};

Run run(std::span<const testing::TestCase> cases, std::initializer_list<const char*> flags) {
    std::vector<const char*> args{"/some/dir/suite.exe"};
    args.insert(args.end(), flags);
    const int before = testing::failures();
    const std::size_t messages = testing::g_messages.size();
    g_ran.clear();
    Run result;
    result.code = testing::run_test_cases(cases, static_cast<int>(args.size()), args.data());
    result.failures = testing::failures() - before;
    result.ran = g_ran;
    testing::g_failures = before;
    testing::g_messages.resize(messages);
    return result;
}

void expect_ran(const Run& result, const std::vector<std::string>& names, const char* what) {
    std::string actual;
    for (const std::string& name : result.ran) {
        actual += name + " ";
    }
    std::string expected;
    for (const std::string& name : names) {
        expected += name + " ";
    }
    testing::expect_eq(actual, expected, what);
}

void test_selection() {
    const auto cases = testing::registered_test_cases();
    testing::expect_eq(cases.size(), std::size_t{4}, "every case is discovered");

    const Run all = run(cases, {});
    testing::expect_eq(all.code, 1, "a failing case fails the run");
    testing::expect_eq(all.failures, 2, "one assertion and one exception");
    expect_ran(all, {"alpha", "beta", "gamma", "delta"}, "declaration order, past a throw");

    const Run substring = run(cases, {"--filter=passes"});
    testing::expect_eq(substring.code, 0, "the selected cases pass");
    expect_ran(substring, {"alpha", "delta"}, "substring filter");

    expect_ran(run(cases, {"--filter=a*passes"}), {"alpha"}, "glob matches the whole name");
    expect_ran(run(cases, {"--filter=?eta*"}), {"beta"}, "question mark");
    expect_ran(run(cases, {"--filter=alpha", "--filter=delta"}), {"alpha", "delta"},
               "repeated filters are a union");

    const Run listed = run(cases, {"--list"});
    testing::expect_eq(listed.code, 0, "--list succeeds");
    expect_ran(listed, {}, "--list runs nothing");
}

void test_unusable_runs() {
    const auto cases = testing::registered_test_cases();
    testing::expect_eq(run(cases, {"--filter=nothing"}).code, 2, "no match is not a pass");
    testing::expect_eq(run(cases, {"--filer=alpha"}).code, 2, "a typo is refused");
    testing::expect_eq(run({}, {}).code, 2, "no case at all is not a pass");
    const testing::TestCase twice[] = {cases[0], cases[0]};
    testing::expect_eq(run(twice, {}).code, 2, "duplicate names are refused");
    testing::expect_eq(run(cases, {"--filter=alpha", "--junit=/no/such/dir/r.xml"}).code, 2,
                       "an unwritable report is reported");
}

void test_junit(const std::string& file) {
    const std::string flag = "--junit=" + file;
    const Run result = run(testing::registered_test_cases(), {flag.c_str()});
    testing::expect_eq(result.code, 1, "the report does not change the exit code");
    std::ifstream in(file, std::ios::binary);
    const std::string xml((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    std::remove(file.c_str());
    testing::expect(xml.find("<testsuite name=\"suite\" tests=\"4\" failures=\"2\"") !=
                        std::string::npos,
                    "suite named after the executable");
    testing::expect(xml.find("uncaught exception: boom") != std::string::npos,
                    "the exception text is in the report");
}

void test_sink() {
    const testing::FailureSink previous =
        testing::set_failure_sink([](const testing::Failure& failure) {
            g_seen.emplace_back(failure.message);
            g_seen_line = failure.where.line();
        });
    const Run result = run(testing::registered_test_cases(), {"--filter=beta"});
    testing::set_failure_sink(previous);

    testing::expect_eq(result.code, 1, "a sink cannot turn a failing run green");
    testing::expect_eq(result.failures, 1, "the failure is still counted");
    testing::expect_eq(g_seen.size(), std::size_t{1}, "the sink saw the failure");
    testing::expect(!g_seen.empty() && g_seen.front() == "beta is wrong", "with its message");
    testing::expect_eq(g_seen_line, g_expected_line, "and the assertion's line");
    testing::expect(testing::set_failure_sink(nullptr) == previous, "the previous sink came back");
}

} // namespace

int main(int, char** argv) {
    test_selection();
    test_unusable_runs();
    test_junit(std::string(argv[0]) + ".junit.xml");
    test_sink();
    return testing::failures();
}
