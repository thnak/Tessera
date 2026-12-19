// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

namespace tessera::ui::style {
class CompiledStyleSheet;
} // namespace tessera::ui::style

namespace tessera::ui::paint {

// The default provider over a compiled stylesheet and a SceneStyleTree captured from the same
// scene. Reconstruct the tree when children are added or removed (see SceneStyleTree).
class SceneStyleProvider final : public StyleProvider {
public:
    SceneStyleProvider(const style::CompiledStyleSheet& sheet, style::SceneStyleTree& tree);

    [[nodiscard]] style::ComputedStyle compute(const Node& node) override;
    // Served from the tree's restyle memo while one is open (`begin_restyle`), else a copy.
    [[nodiscard]] const style::ComputedStyle& resolve(const Node& node) override;
    [[nodiscard]] std::optional<style::ComputedStyle> starting_style(const Node& node) override;
    [[nodiscard]] bool has_starting_style() const noexcept override;
    [[nodiscard]] const style::FontFeatureValuesTable* font_feature_values() const override;
    [[nodiscard]] std::optional<style::ComputedStyle>
    compute_pseudo_element(const Node& node, std::string_view element,
                           const style::ComputedStyle& element_style) override;
    [[nodiscard]] std::optional<std::string> marker_content(const Node& node,
                                                            std::string_view content) override;

    // Brackets one restyle: every node resolves once, from its parent's memoised style.
    void begin_restyle(bool keep_entries = false);
    void end_restyle();

private:
    const style::CompiledStyleSheet* sheet_ = nullptr;
    style::SceneStyleTree* tree_ = nullptr;
};

} // namespace tessera::ui::paint
