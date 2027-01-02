// SPDX-License-Identifier: MIT
//
// The input and output of one formatting-context computation (ADR-143 section 3.1) and the
// normalized cache key derived from an input. Internal to src/ui/layout: the public layout types
// keep their names (the scene-side `LayoutInput` is why these are `ContextInput`/`ContextOutput`).

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace tessera::ui::layout::ctx {

enum class RunMode : std::uint8_t {
    ComputeSize,   // measure only: the output size is valid, no child layout is stored
    PerformLayout, // full layout: every in-flow child, absolute child and baseline is placed
};

// Chosen once when a node's style is applied (`display`; leaf for text, images and measured
// elements). The dispatcher switches on this one byte; there is no virtual call per node.
enum class ContextKind : std::uint8_t {
    Block,
    Flex,
    Grid,
    Table,
    GridLanes,
    Leaf,
    Hidden,
};

inline constexpr std::size_t kContextKindCount = 7;

[[nodiscard]] constexpr std::size_t kind_index(ContextKind kind) noexcept {
    return static_cast<std::size_t>(kind);
}

struct Point {
    float x = 0.0f;
    float y = 0.0f;
    [[nodiscard]] bool operator==(const Point&) const noexcept = default;
};

struct Size {
    float width = 0.0f;
    float height = 0.0f;
    [[nodiscard]] bool operator==(const Size&) const noexcept = default;
};

// A size whose axes may each be unknown. An empty axis means "not decided by the parent" (and, for
// `parent_size`, "cyclic": a percentage against it does not resolve).
struct OptionalSize {
    std::optional<float> width;
    std::optional<float> height;
    [[nodiscard]] bool operator==(const OptionalSize&) const noexcept = default;
};

// One axis of available space. `Definite` carries the number; the other two are the CSS
// min-content and max-content constraints (they replace the old engine's Exactly / AtMost /
// Undefined).
struct AvailableSpace {
    enum class Kind : std::uint8_t { Definite, MinContent, MaxContent };
    Kind kind = Kind::MaxContent;
    float value = 0.0f; // meaningful for Definite only

    [[nodiscard]] static constexpr AvailableSpace definite(float value) noexcept {
        return AvailableSpace{Kind::Definite, value};
    }
    [[nodiscard]] static constexpr AvailableSpace min_content() noexcept {
        return AvailableSpace{Kind::MinContent, 0.0f};
    }
    [[nodiscard]] static constexpr AvailableSpace max_content() noexcept {
        return AvailableSpace{Kind::MaxContent, 0.0f};
    }
    [[nodiscard]] bool operator==(const AvailableSpace&) const noexcept = default;
};

struct AvailableSpaceSize {
    AvailableSpace width = AvailableSpace::max_content();
    AvailableSpace height = AvailableSpace::max_content();
    [[nodiscard]] bool operator==(const AvailableSpaceSize&) const noexcept = default;
};

struct ContextInput {
    OptionalSize known;       // dimensions the parent already decided (stretched item, grid area)
    OptionalSize parent_size; // the containing block, to resolve percentages (empty = cyclic)
    AvailableSpaceSize avail;
    RunMode mode = RunMode::ComputeSize;
    // `known.height` is what the item's content came to inside a column of automatic height, so a
    // percentage `flex-basis` below it does not resolve (CSS Flexbox 1 section 9.8).
    bool content_height = false;

    [[nodiscard]] bool operator==(const ContextInput&) const noexcept = default;
};

struct ContextOutput {
    Size size;                           // border box
    Size content_size;                   // scrollable overflow extent
    std::optional<float> first_baseline; // from the top of the border box
    [[nodiscard]] bool operator==(const ContextOutput&) const noexcept = default;
};

// What a cache entry is keyed on: the two known dimensions and the available space of both axes.
// Normalized by `make_key`: an axis with a known dimension ignores its available space (the key
// holds max-content and zero there), and a non-definite available space holds zero as its value,
// so two inputs that a context would answer identically compare equal. The run mode is not part of
// the key (a `PerformLayout` entry answers a `ComputeSize` query, never the other way round) and
// neither is `parent_size` (see docs/design/layout-contexts.md, "What the key leaves out").
struct ContextKey {
    float known_width = 0.0f;
    float known_height = 0.0f;
    float avail_width = 0.0f;
    float avail_height = 0.0f;
    bool has_known_width = false;
    bool has_known_height = false;
    AvailableSpace::Kind width_kind = AvailableSpace::Kind::MaxContent;
    AvailableSpace::Kind height_kind = AvailableSpace::Kind::MaxContent;
    // A known height leaves `avail_height` unused, so it holds `ContextInput::content_height`
    // there (as 1) and the key, which every cache slot stores, does not grow.
    [[nodiscard]] bool operator==(const ContextKey&) const noexcept = default;
};

[[nodiscard]] ContextKey make_key(const ContextInput& input) noexcept;

} // namespace tessera::ui::layout::ctx
