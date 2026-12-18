// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/markdown/document.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The bounded CommonMark subset parser of the Markdown component (docs/specs/components/Markdown.md
// sections 3, 4 and 9). Input, block count, nesting depth, inline count and inline nesting are
// capped by the constants below; exceeding a cap reports a diagnostic and stops the affected work
// rather than recursing or allocating without bound.
namespace tessera::ui::markdown {

inline constexpr std::size_t kMaxMarkdownSourceBytes = 64U * 1024U;
inline constexpr std::size_t kMaxMarkdownBlocks = 512;
inline constexpr std::size_t kMaxMarkdownBlockNesting = 8;
inline constexpr std::size_t kMaxMarkdownInlines = 1024;
inline constexpr std::size_t kMaxMarkdownInlineNesting = 8;
inline constexpr std::size_t kMaxMarkdownLinkUrlBytes = 2048;
inline constexpr std::size_t kMaxMarkdownTableColumns = 16;
inline constexpr std::size_t kMaxMarkdownTableRows = 128;

enum class DiagnosticCode : std::uint8_t {
    InputTooLarge,
    BlockLimit,
    NestingLimit,
    InlineLimit,
    InlineNestingLimit,
    UnclosedFence,
    MalformedLink,
    MalformedImage,
    MalformedTable,
    TableLimit,
};

struct Diagnostic {
    DiagnosticCode code = DiagnosticCode::MalformedLink;
    std::size_t line = 1;   // 1-based source line
    std::size_t column = 1; // 1-based byte column
    std::string message;
};

struct ParseResult {
    Document document;
    std::vector<Diagnostic> diagnostics;
    bool truncated = false;
};

[[nodiscard]] std::string_view to_string(DiagnosticCode code) noexcept;

// Parses one Markdown source. Deterministic, allocation bounded by the source cap and the AST
// limits; never throws for malformed input (a diagnostic records what was refused or truncated).
[[nodiscard]] ParseResult parse_markdown(std::string_view source);

} // namespace tessera::ui::markdown
