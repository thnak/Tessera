// SPDX-License-Identifier: MIT
//
// A diagnostic inside `@layer`, `@media` and the other block at-rules carries an offset into the
// whole sheet, not into the block, so a tool turns it into the right line.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::size_t line_of(std::string_view text, std::size_t offset) {
    return 1 + static_cast<std::size_t>(
                   std::count(text.begin(), text.begin() + std::min(offset, text.size()), '\n'));
}

std::vector<std::size_t> lines(std::string_view css) {
    std::vector<std::size_t> out;
    for (const style::StyleDiagnostic& diagnostic : style::prepare_stylesheet(css).diagnostics) {
        out.push_back(line_of(css, diagnostic.offset));
    }
    std::sort(out.begin(), out.end());
    return out;
}

void expect_line(std::string_view css, std::size_t line, const std::string& what) {
    const std::vector<std::size_t> found = lines(css);
    std::string got;
    for (const std::size_t value : found) {
        got += " " + std::to_string(value);
    }
    check(found == std::vector<std::size_t>{line},
          what + ": expected line " + std::to_string(line) + ", got" + got);
}

} // namespace

int main() {
    expect_line("a{}\n\n@layer x {\n  .y { bogus: 1px; }\n}\n", 4, "@layer");
    expect_line("a{}\n\n@media (min-width: 1px) {\n\n  .y { bogus: 1px; }\n}\n", 5, "@media");
    expect_line("@media (min-width: 1px) {\n  /* one\n     two */\n  @layer z {\n"
                "    .w { bogus: 1px; }\n  }\n}\n",
                5, "nested, behind a multi-line comment");
    expect_line("a{}\n@supports (color: red) {\n  .y {\n    bogus: 1px;\n  }\n}\n", 4, "@supports");
    expect_line("a{}\n@starting-style {\n  .y { bogus: 1px; }\n}\n", 3, "@starting-style");
    expect_line("a{}\n@layer x {\n  .y { color: red; .z { color: red } }\n}\n", 3,
                "a nested rule inside a block at-rule");
    expect_line("a{}\n@layer x {\n\n  @media bogus( { }\n}\n", 4, "a bad at-rule inside a block");
    return failures == 0 ? 0 : 1;
}
