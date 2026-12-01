// SPDX-License-Identifier: MIT

#include "markdown.hpp"

namespace notes {
namespace {

constexpr int kind(RunKind value) { return static_cast<int>(value); }

// Splits `line` at **...** pairs; an unmatched ** stays literal text.
void inline_runs(std::string_view line, int plain, std::vector<Run>& out) {
    std::size_t pos = 0;
    while (pos < line.size()) {
        const std::size_t open = line.find("**", pos);
        const std::size_t close = open == std::string_view::npos ? open : line.find("**", open + 2);
        if (close == std::string_view::npos) {
            out.push_back({plain, std::string(line.substr(pos))});
            return;
        }
        if (open > pos) {
            out.push_back({plain, std::string(line.substr(pos, open - pos))});
        }
        if (close > open + 2) {
            out.push_back(
                {kind(RunKind::Bold), std::string(line.substr(open + 2, close - open - 2))});
        }
        pos = close + 2;
    }
}

} // namespace

std::vector<Run> parse_markdown(std::string_view body) {
    std::vector<Run> runs;
    std::size_t pos = 0;
    bool first = true;
    while (pos <= body.size()) {
        std::size_t end = body.find('\n', pos);
        if (end == std::string_view::npos) {
            end = body.size();
        }
        std::string_view line = body.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        pos = end + 1;
        if (!first) {
            runs.push_back({kind(RunKind::Break), {}});
        }
        first = false;
        if (line.starts_with("### ")) {
            inline_runs(line.substr(4), kind(RunKind::Heading3), runs);
        } else if (line.starts_with("## ")) {
            inline_runs(line.substr(3), kind(RunKind::Heading2), runs);
        } else if (line.starts_with("# ")) {
            inline_runs(line.substr(2), kind(RunKind::Heading1), runs);
        } else if (line.starts_with("- ") || line.starts_with("* ")) {
            runs.push_back({kind(RunKind::Bullet), {}});
            inline_runs(line.substr(2), kind(RunKind::Plain), runs);
        } else {
            inline_runs(line, kind(RunKind::Plain), runs);
        }
        if (end >= body.size()) {
            break;
        }
    }
    return runs;
}

} // namespace notes
