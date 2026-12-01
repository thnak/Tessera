// SPDX-License-Identifier: MIT
//
// Markdown-lite for the preview pane: headings (#, ##, ###), bullets (- or *) and **bold**. The
// result is a flat list of runs, because the TSX preview can only lay out static Text nodes: a
// run is a piece of text with a style, and a Break run ends a line. The preview shows them in a
// wrapping row (ui/MdRun.tsx).
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace notes {

enum class RunKind : int {
    Plain = 0,
    Heading1 = 1,
    Heading2 = 2,
    Heading3 = 3,
    Bullet = 4, // the marker of a list item; the item's text follows as runs
    Bold = 5,
    Break = 6,
};

struct Run {
    int kind = 0;
    std::string text;

    [[nodiscard]] bool operator==(const Run&) const = default;
};

[[nodiscard]] std::vector<Run> parse_markdown(std::string_view body);

} // namespace notes
