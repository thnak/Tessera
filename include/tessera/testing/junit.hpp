// SPDX-License-Identifier: MIT
//
// JUnit XML output for a `tessera_testing` binary (issue #839). This is the part of the issue that
// needs no framework decision: it does not discover, filter or register anything, it only turns the
// cases a `main()` already runs into the file CI dashboards read. Whichever of the options in
// `docs/design/app-testing-tsx.md` the owner picks, this writer stays valid, because it depends
// only on `expect.hpp`'s failure counter and message list.
//
// Determinism (`docs/guides/testing-your-app.md` section 9): the report carries no timestamp, host
// name or duration, so two runs of the same binary produce byte-identical XML. `time` is always 0;
// a dashboard that wants durations gets them from ctest.
//
// The output path comes from an explicit `--junit=<path>` argument, never an environment variable,
// for the reason `note_case` gives: a test's behaviour must not depend on the machine it runs on.

#pragma once

#include "tessera/testing/expect.hpp"

#include <cstddef>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::testing {

// XML 1.0 text escaping. Characters outside the XML 1.0 `Char` production (most C0 controls) are
// dropped rather than emitted, since a document containing them is not well-formed.
[[nodiscard]] inline std::string xml_escape(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        const auto code = static_cast<unsigned char>(ch);
        switch (ch) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        case '\'':
            out += "&apos;";
            break;
        default:
            if (code >= 0x20 || ch == '\t' || ch == '\n' || ch == '\r') {
                out += ch;
            }
            break;
        }
    }
    return out;
}

struct JunitCase {
    std::string name;
    std::vector<std::string> failures;
};

class JunitReport {
public:
    explicit JunitReport(std::string suite_name)
        : suite_(std::move(suite_name)) {}

    // Runs one case, announces it like `note_case`, and attributes every failure raised inside it.
    void run_case(std::string_view name, const std::function<void()>& body) {
        note_case(name);
        const std::size_t first = g_messages.size();
        body();
        JunitCase record{std::string(name), {}};
        record.failures.assign(g_messages.begin() + static_cast<std::ptrdiff_t>(first),
                               g_messages.end());
        cases_.push_back(std::move(record));
    }

    [[nodiscard]] const std::vector<JunitCase>& cases() const noexcept {
        return cases_;
    }

    [[nodiscard]] std::string to_xml() const {
        std::size_t failing = 0;
        for (const JunitCase& c : cases_) {
            failing += c.failures.empty() ? 0U : 1U;
        }
        std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<testsuite name=\"" +
                          xml_escape(suite_) + "\" tests=\"" + std::to_string(cases_.size()) +
                          "\" failures=\"" + std::to_string(failing) +
                          "\" errors=\"0\" skipped=\"0\" time=\"0\">\n";
        for (const JunitCase& c : cases_) {
            xml += "  <testcase classname=\"" + xml_escape(suite_) + "\" name=\"" +
                   xml_escape(c.name) + "\" time=\"0\"";
            if (c.failures.empty()) {
                xml += "/>\n";
                continue;
            }
            xml += ">\n";
            for (const std::string& message : c.failures) {
                xml += "    <failure message=\"" + xml_escape(first_line(message)) + "\">" +
                       xml_escape(message) + "</failure>\n";
            }
            xml += "  </testcase>\n";
        }
        xml += "</testsuite>\n";
        return xml;
    }

    // Writes the report when `--junit=<path>` is among the arguments; returns false only when the
    // flag was given and the file could not be written.
    [[nodiscard]] bool write_if_requested(int argc, const char* const* argv) const {
        constexpr std::string_view kFlag = "--junit=";
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg.starts_with(kFlag)) {
                std::ofstream out(std::string(arg.substr(kFlag.size())), std::ios::binary);
                out << to_xml();
                return static_cast<bool>(out);
            }
        }
        return true;
    }

private:
    static std::string first_line(const std::string& text) {
        return text.substr(0, text.find('\n'));
    }

    std::string suite_;
    std::vector<JunitCase> cases_;
};

} // namespace tessera::testing
