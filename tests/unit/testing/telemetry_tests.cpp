// SPDX-License-Identifier: MIT
//
// Opt-in test telemetry: the line format is exact, and a disabled writer leaves the failure output
// untouched. The file is a temporary the test names itself through telemetry_configure(); the
// environment variable is read by the same code on first use, so it is not set here.

#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/telemetry.hpp"

#include <cstdio>
#include <string>

namespace {

namespace t = tessera::testing;

std::string slurp(const std::string& path) {
    std::string text;
    if (std::FILE* file = std::fopen(path.c_str(), "rb")) {
        char buffer[256];
        std::size_t got = 0;
        while ((got = std::fread(buffer, 1, sizeof buffer, file)) > 0) {
            text.append(buffer, got);
        }
        std::fclose(file);
    }
    return text;
}

} // namespace

int main() {
    int bad = 0;
    auto check = [&bad](bool ok, const char* what) {
        if (!ok) {
            t::err() << "FAIL: " << what << "\n";
            ++bad;
        }
    };

    check(t::format_telemetry_line("case", "alpha", 1, 0, 12, 4242) ==
              R"({"event":"case","case":"alpha","cases":1,"failures":0,"ms":12,"pid":4242})",
          "line format is exact");
    check(t::format_telemetry_line("failure", "a\"b\\c\n", 2, 3, 0, 1) ==
              R"({"event":"failure","case":"a\"b\\c\n","cases":2,"failures":3,"ms":0,"pid":1})",
          "case names are JSON-escaped");

    const std::string path = "telemetry_test_output.jsonl";
    std::remove(path.c_str());

    // Disabled: nothing is created.
    t::telemetry_configure(nullptr);
    t::note_case("quiet");
    check(slurp(path).empty(), "disabled telemetry writes nothing");

    t::telemetry_configure(path.c_str());
    t::note_case("first");
    const int failures_before = t::g_failures;
    t::report_failure("synthetic failure");
    t::g_failures = failures_before;
    t::g_messages.pop_back();
    t::note_case("second");
    t::telemetry_configure(nullptr);

    const std::string text = slurp(path);
    std::size_t lines = 0;
    for (const char c : text) {
        lines += c == '\n' ? 1 : 0;
    }
    check(lines == 3, "one line per case and per failure");
    check(text.find(R"({"event":"case","case":"first","cases":1,"failures":0,"ms":)") == 0,
          "first line is the first case");
    check(text.find(R"("event":"failure","case":"first","cases":1,"failures":1,)") !=
              std::string::npos,
          "the failure line names the case it happened in");
    check(text.find(R"("event":"case","case":"second","cases":2,"failures":1,)") !=
              std::string::npos,
          "counters accumulate across lines");
    check(text.find(R"("pid":)") != std::string::npos, "the process id is recorded");
    std::remove(path.c_str());
    return bad == 0 ? 0 : 1;
}
