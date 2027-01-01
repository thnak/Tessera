// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style {

// One embedded stylesheet as codegen emits it (docs/specs/compiled-stylesheet-v1.md section 9):
// the project path, used by diagnostics, and the blob bytes. `<module>_stylesheets.hpp` includes
// this header and builds its registration table from this type, so the engine and the generated
// table cannot drift apart.
struct EmbeddedStylesheet {
    std::string_view path;
    std::span<const std::uint8_t> bytes;
};

// Serialized prepared stylesheet (ADR-048, docs/specs/compiled-stylesheet-v1.md). The bytes are
// deterministic: identical prepared data always serializes to identical bytes.
// 2: a rule carries its enclosing `@scope` regions (issue #622), so the item body gained a field.
// 3: the sheet-local typed keyword/colour tables and each declaration's typed scalar value
// (ADR-085 slice 3), so the payload begins with the tables and every declaration gained 8 bytes.
// 4: the aggregate table (ADR-085 slice 5): kind + text per entry, referenced by `ValueTag::Ref`.
// 5: a rule carries whether it came from `@starting-style` (issue #1313), so the rule body gained
// a boolean.
inline constexpr std::uint32_t kStylesheetBlobFormatVersion = 5;
// Bumped whenever a change to the engine alters what prepared data means (selector forms, property
// expansion, supported at-rules) without changing the layout of the blob. 2: `::part()` selectors
// now match a part element across the component boundary (issue #235), so a blob that carries one
// means something different to the engine that wrote it under 1. 3: the CSS Grid longhands are
// accepted and `display: grid` lays out as a grid rather than a flex container (issue #249), so the
// same declarations mean something different to an engine that wrote them under 2. 4: `:has()` is
// matched and `@scope` is evaluated (issue #622), so a selector or at-rule a blob carries now has a
// meaning it did not have under 3. 5: `animation-timeline` is a registered longhand (issue #1721),
// so a blob carrying it now binds its animation to the frame's root scroller instead of dropping
// the declaration as unknown. 6: `background-position`, `background-repeat` and `background-size`
// are registered longhands (issue #1883 slice 5), so a blob carrying them now computes and paints
// them instead of dropping them as unknown. 8: `@starting-style` rules are applied to the starting
// style cascade (issue #1313), so a blob carrying them now animates entry transitions instead of
// dropping them as unknown. 9: `animation-range` is a registered longhand (issue #1721), so a blob
// carrying it now narrows its scroll-driven animation to the range.
inline constexpr std::uint32_t kStylesheetEngineSchemaVersion = 9;

enum class BlobErrorCode : std::uint8_t {
    Truncated,
    BadMagic,
    UnsupportedFormatVersion,
    EngineSchemaMismatch,
    HashMismatch,
    Corrupt,
};

struct BlobError {
    BlobErrorCode code = BlobErrorCode::Corrupt;
    std::string message;
};

[[nodiscard]] std::vector<std::uint8_t> serialize_stylesheet(const PreparedStyleSheet& prepared);

// Validates the header, bounds and every index before returning; never reads outside `bytes` and
// never throws on malformed input. When `expected_hash` is set the blob's source hash must match.
[[nodiscard]] std::expected<PreparedStyleSheet, BlobError>
load_stylesheet_blob(std::span<const std::uint8_t> bytes,
                     std::optional<std::uint64_t> expected_hash = std::nullopt);

} // namespace tessera::ui::style
