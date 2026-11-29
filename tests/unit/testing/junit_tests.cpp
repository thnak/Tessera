// SPDX-License-Identifier: MIT
//
// The JUnit writer's contract (issue #839): well-formed escaped XML, failures attributed to the
// case that raised them, a passing case is a self-closed element, and the output is byte-identical
// across runs. The deliberately failing assertions below are run inside `run_case` and then
// subtracted from the global counter, so this binary itself exits 0.

#include "tessera/testing/expect.hpp"
#include "tessera/testing/junit.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace {

namespace testing = tessera::testing;

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

testing::JunitReport build() {
    const int failures_before = testing::failures();
    const std::size_t messages_before = testing::g_messages.size();
    testing::JunitReport report("suite <&>");
    report.run_case("passes", [] { testing::expect(true, "ok"); });
    report.run_case("fails \"quoted\"", [] {
        testing::expect_eq(1, 2, "one is two <b>");
        testing::expect(false, "second");
    });
    // The failures above are the report's subject, not this binary's: remove them from the global
    // counter so a real assertion failure elsewhere in this file still fails the binary.
    testing::g_failures = failures_before;
    testing::g_messages.resize(messages_before);
    return report;
}

} // namespace

int main(int, char** argv) {
    const testing::JunitReport report = build();
    const std::string xml = report.to_xml();

    testing::expect_eq(report.cases().size(), std::size_t{2}, "two cases recorded");
    testing::expect_eq(report.cases()[0].failures.size(), std::size_t{0}, "passing case clean");
    testing::expect_eq(report.cases()[1].failures.size(), std::size_t{2}, "failing case has both");
    testing::expect(
        contains(xml, "<testsuite name=\"suite &lt;&amp;&gt;\" tests=\"2\" failures=\"1\""),
        "suite header counts failing cases and escapes the name");
    testing::expect(contains(xml, "name=\"passes\" time=\"0\"/>"), "passing case self-closes");
    testing::expect(contains(xml, "name=\"fails &quot;quoted&quot;\""), "case name escaped");
    testing::expect(contains(xml, "one is two &lt;b&gt;"), "message escaped");
    testing::expect(contains(xml, "<failure message=\"one is two &lt;b&gt;\">"),
                    "message attribute is the first line");
    testing::expect_eq(testing::xml_escape(std::string("a\x01"
                                                       "b")),
                       std::string("ab"), "control characters dropped");
    testing::expect_eq(build().to_xml(), build().to_xml(), "output is deterministic");

    const std::string file = std::string(argv[0]) + ".junit.xml";
    const std::string flag = "--junit=" + file;
    const char* args[] = {"prog", flag.c_str()};
    testing::expect(report.write_if_requested(2, args), "write succeeded");
    std::ifstream in(file, std::ios::binary);
    const std::string written((std::istreambuf_iterator<char>(in)),
                              std::istreambuf_iterator<char>());
    testing::expect_eq(written, xml, "file holds the report");
    std::remove(file.c_str());
    const char* none[] = {"prog"};
    testing::expect(report.write_if_requested(1, none), "no flag, nothing written, no failure");

    return testing::failures();
}
