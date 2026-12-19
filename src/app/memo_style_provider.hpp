// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"

namespace tessera::app {

// One restyle's view of the host's style provider (issue #711). Layout input, scene sync,
// interaction sync and the transition/animation bridge all read the same computed style of the
// same node in one frame. Between `begin` and `end` the scene style tree memoises each node's
// cascade style from its parent's, so a node costs one compute (not one per ancestor) and every
// reader gets a reference instead of a copy. The entries outlive `end` so the paint pass reads
// them; every style input marks `Dirty::Style`, which rebuilds the tree, so none is served stale.
class MemoStyleProvider final : public ui::paint::StyleProvider {
public:
    void begin(ui::paint::SceneStyleProvider& inner, bool keep_entries = false) {
        inner_ = &inner;
        inner.begin_restyle(keep_entries);
    }
    void end() {
        if (inner_ != nullptr) {
            inner_->end_restyle();
            inner_ = nullptr;
        }
    }

    [[nodiscard]] ui::style::ComputedStyle compute(const ui::Node& node) override {
        return inner_->compute(node);
    }

    [[nodiscard]] std::optional<ui::style::ComputedStyle>
    compute_pseudo_element(const ui::Node& node, std::string_view element,
                           const ui::style::ComputedStyle& element_style) override {
        return inner_->compute_pseudo_element(node, element, element_style);
    }

    // Valid until `end`.
    [[nodiscard]] const ui::style::ComputedStyle& resolve(const ui::Node& node) override {
        return inner_->resolve(node);
    }

    [[nodiscard]] std::optional<ui::style::ComputedStyle>
    starting_style(const ui::Node& node) override {
        return inner_ != nullptr ? inner_->starting_style(node) : std::nullopt;
    }

    [[nodiscard]] bool has_starting_style() const noexcept override {
        return inner_ != nullptr && inner_->has_starting_style();
    }

private:
    ui::paint::SceneStyleProvider* inner_ = nullptr;
};

} // namespace tessera::app
