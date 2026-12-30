// SPDX-License-Identifier: MIT
#include "tessera/testing/junit.hpp"
#include "tessera/testing/test_case.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

namespace tessera::testing {
namespace {

constexpr int kPassed = 0;
constexpr int kFailed = 1;
constexpr int kUnusable = 2;

constexpr std::string_view kUsage =
    "usage: [--filter=<pattern>]... [--list] [--junit=<path>] [--help]\n";

// Function-local, so a registrar in any translation unit finds it constructed.
std::vector<TestCase>& registry() {
    static std::vector<TestCase> cases;
    return cases;
}

struct Options {
    std::vector<std::string_view> filters;
    bool list = false;
    bool help = false;
};

// `*` is any run of characters and `?` any one of them. Iterative, backtracking to the last `*`
// only.
bool glob_match(std::string_view pattern, std::string_view name) {
    std::size_t p = 0;
    std::size_t n = 0;
    std::size_t star = std::string_view::npos;
    std::size_t resume = 0;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == name[n])) {
            ++p;
            ++n;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            resume = n;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            n = ++resume;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') {
        ++p;
    }
    return p == pattern.size();
}

bool selected(const Options& options, std::string_view name) {
    if (options.filters.empty()) {
        return true;
    }
    return std::ranges::any_of(options.filters, [name](std::string_view pattern) {
        return pattern.find_first_of("*?") == std::string_view::npos
                   ? name.find(pattern) != std::string_view::npos
                   : glob_match(pattern, name);
    });
}

// An unknown argument is refused: a misspelled `--filter` that ran everything would look like a
// pass of the one case the caller meant.
bool parse(int argc, const char* const* argv, Options& options) {
    constexpr std::string_view kFilter = "--filter=";
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg.starts_with(kFilter)) {
            options.filters.push_back(arg.substr(kFilter.size()));
        } else if (arg == "--list") {
            options.list = true;
        } else if (arg == "--help") {
            options.help = true;
        } else if (!arg.starts_with("--junit=")) {
            err() << "unknown argument: " << arg << "\n" << kUsage;
            return false;
        }
    }
    return true;
}

// The JUnit suite name: the executable's file name without its directory and `.exe`.
std::string suite_name(int argc, const char* const* argv) {
    std::string_view path = argc > 0 ? std::string_view(argv[0]) : std::string_view("tests");
    if (const std::size_t slash = path.find_last_of("/\\"); slash != std::string_view::npos) {
        path.remove_prefix(slash + 1);
    }
    if (path.ends_with(".exe")) {
        path.remove_suffix(4);
    }
    return std::string(path);
}

// False when two cases share a name, which would merge their results in a CI dashboard.
bool unique_names(std::span<const TestCase> cases) {
    std::vector<std::string_view> names;
    names.reserve(cases.size());
    for (const TestCase& c : cases) {
        names.push_back(c.name);
    }
    std::ranges::sort(names);
    const auto repeat = std::ranges::adjacent_find(names);
    if (repeat == names.end()) {
        return true;
    }
    err() << "two test cases are named \"" << *repeat << "\"\n";
    return false;
}

// The runner is the boundary for a case's exceptions: one throwing case must not hide the rest.
void run_guarded(const TestCase& test) {
    try {
        test.body();
    } catch (const std::exception& error) {
        report_failure(std::string("uncaught exception: ") + error.what(), test.where);
    } catch (...) {
        report_failure("uncaught exception", test.where);
    }
}

} // namespace

TestCaseRegistrar::TestCaseRegistrar(const char* name, void (*body)(),
                                     std::source_location where) noexcept {
    registry().push_back(TestCase{name, body, where});
}

std::span<const TestCase> registered_test_cases() noexcept {
    return registry();
}

int run_test_cases(std::span<const TestCase> cases, int argc, const char* const* argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        return kUnusable;
    }
    if (options.help) {
        out() << kUsage;
        return kPassed;
    }
    if (!unique_names(cases)) {
        return kUnusable;
    }
    std::vector<TestCase> chosen;
    chosen.reserve(cases.size());
    for (const TestCase& c : cases) {
        if (selected(options, c.name)) {
            chosen.push_back(c);
        }
    }
    std::ranges::stable_sort(chosen, [](const TestCase& a, const TestCase& b) {
        const int files = std::strcmp(a.where.file_name(), b.where.file_name());
        return files != 0 ? files < 0 : a.where.line() < b.where.line();
    });
    if (chosen.empty()) {
        err() << "no test case selected (" << cases.size() << " registered)\n";
        return kUnusable;
    }
    if (options.list) {
        for (const TestCase& c : chosen) {
            out() << c.name << "\n";
        }
        return kPassed;
    }

    JunitReport report(suite_name(argc, argv));
    std::size_t failed = 0;
    for (const TestCase& c : chosen) {
        report.run_case(c.name, [&c] { run_guarded(c); });
        failed += report.cases().back().failures.empty() ? 0U : 1U;
    }
    err() << chosen.size() << " test case(s), " << failed << " failed\n";
    if (!report.write_if_requested(argc, argv)) {
        err() << "cannot write the JUnit report\n";
        return kUnusable;
    }
    // `failures()` also covers an assertion made outside every case, before the run started.
    return failed != 0 || failures() != 0 ? kFailed : kPassed;
}

int run_tests(int argc, const char* const* argv) {
    return run_test_cases(registered_test_cases(), argc, argv);
}

} // namespace tessera::testing
