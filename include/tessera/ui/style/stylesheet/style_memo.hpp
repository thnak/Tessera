// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/stable_vector.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::ui::style {

// One query container in an ancestor chain, nearest last. The memo keeps the chain per slot so a
// `@container` rule resolves without walking the ancestors again (issue #693).
struct ContainerRef {
    const Node* node = nullptr;
    bool block_axis = false;
    std::string names; // whitespace-separated `container-name` list
};

// The computed styles of one selector-tree generation, one per slot of a `SlotTable`, plus the
// query-container chain each was computed under. Split out of `SceneStyleTree`, which decides when
// a style is computed; this only stores it.
//
// Styles live in a `StableVector` and `store` hands out references, so an element is never moved:
// `SceneStyleTree::resolve` returns references into it that stay valid for the generation. A flag
// array says whether a slot holds a style, so the hit path reads one byte per node instead of the
// style.
class StyleMemo {
public:
    void add_slot() {
        styles_.emplace_back();
        present_.push_back(0);
    }
    [[nodiscard]] std::size_t size() const {
        return styles_.size();
    }
    [[nodiscard]] bool has(std::size_t slot) const {
        return present_[slot] != 0;
    }
    [[nodiscard]] const ComputedStyle& at(std::size_t slot) const {
        return styles_[slot];
    }
    // The layout digest of the slot's style, 0 when it holds none.
    [[nodiscard]] std::uint64_t digest(std::size_t slot) const {
        return present_[slot] != 0 ? styles_[slot].cached_digest() : std::uint64_t{0};
    }
    const ComputedStyle& store(std::size_t slot, ComputedStyle&& style) {
        styles_[slot] = std::move(style);
        present_[slot] = 1;
        return styles_[slot];
    }
    // Drops the style itself, not just the flag: a dropped generation should not keep its shared
    // entries alive.
    void drop(std::size_t slot) {
        styles_[slot] = ComputedStyle{};
        present_[slot] = 0;
    }

    // The query-container chains are sized lazily, on the first resolve of a sheet that actually
    // has container queries: a sheet without them pays nothing.
    void ensure_chains() {
        if (chains_.size() < styles_.size()) {
            chains_.resize(styles_.size());
        }
    }
    [[nodiscard]] std::vector<ContainerRef>& chain(std::size_t slot) {
        return chains_[slot];
    }
    void clear_chain(std::size_t slot) {
        if (slot < chains_.size()) {
            chains_[slot].clear();
        }
    }

    // The registry's initial style for a node outside the captured tree. Every such node resolves
    // to the same value, so one copy serves them all.
    [[nodiscard]] const ComputedStyle& outside(const CompiledStyleSheet& sheet) {
        if (!outside_.has_value()) {
            outside_.emplace(sheet.registry().initial_style());
        }
        return *outside_;
    }

    // Starts a new generation: every style, chain and the outside style are dropped at once. The
    // flag array is the whole "has a style" state, so clearing it is one fill.
    void reset() {
        present_.assign(present_.size(), std::uint8_t{0});
        for (std::size_t slot = 0; slot < styles_.size(); ++slot) {
            styles_[slot] = ComputedStyle{};
        }
        chains_.clear();
        outside_.reset();
    }

private:
    StableVector<ComputedStyle, 256> styles_;
    std::vector<std::uint8_t> present_;
    std::vector<std::vector<ContainerRef>> chains_;
    std::optional<ComputedStyle> outside_;
};

} // namespace tessera::ui::style
