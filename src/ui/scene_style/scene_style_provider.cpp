// SPDX-License-Identifier: MIT

#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

namespace tessera::ui::paint {

SceneStyleProvider::SceneStyleProvider(const style::CompiledStyleSheet& sheet,
                                       style::SceneStyleTree& tree)
    : sheet_(&sheet),
      tree_(&tree) {}

style::ComputedStyle SceneStyleProvider::compute(const Node& node) {
    return tree_->compute(*sheet_, node);
}

const style::ComputedStyle& SceneStyleProvider::resolve(const Node& node) {
    return tree_->memo_active() ? tree_->resolve(*sheet_, node) : StyleProvider::resolve(node);
}

std::optional<style::ComputedStyle> SceneStyleProvider::starting_style(const Node& node) {
    if (sheet_ == nullptr || tree_ == nullptr || !sheet_->has_starting_style()) {
        return std::nullopt;
    }
    return tree_->compute_starting(*sheet_, node);
}

bool SceneStyleProvider::has_starting_style() const noexcept {
    return sheet_ != nullptr && sheet_->has_starting_style();
}

const style::FontFeatureValuesTable* SceneStyleProvider::font_feature_values() const {
    return sheet_ != nullptr ? &sheet_->font_feature_values() : nullptr;
}

std::optional<style::ComputedStyle>
SceneStyleProvider::compute_pseudo_element(const Node& node, std::string_view element,
                                           const style::ComputedStyle& element_style) {
    const style::StyleNode* view = tree_->view(node);
    return view == nullptr ? std::nullopt
                           : sheet_->compute_pseudo_element(*view, element, element_style);
}

std::optional<std::string> SceneStyleProvider::marker_content(const Node& node,
                                                              std::string_view content) {
    if (sheet_ == nullptr || tree_ == nullptr) {
        return std::nullopt;
    }
    return tree_->resolve_marker_content(*sheet_, node, content);
}

void SceneStyleProvider::begin_restyle(bool keep_entries) {
    tree_->begin_memo(keep_entries);
}

void SceneStyleProvider::end_restyle() {
    tree_->end_memo();
}

} // namespace tessera::ui::paint
