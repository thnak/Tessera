// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/property_dirty.hpp"

namespace tessera::ui::animation {
namespace {

bool starts_with(std::string_view value, std::string_view prefix) {
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

bool is_custom_property(std::string_view property) {
    return property.size() > 2 && property[0] == '-' && property[1] == '-';
}

} // namespace

bool is_layout_property(std::string_view property) {
    // A custom property is a `var()` source for any declaration, layout properties included, so an
    // animation of it can move a box. It is treated as layout-feeding (and therefore essential);
    // the registration that types it does not narrow where its consumers can be.
    if (is_custom_property(property)) {
        return true;
    }
    // Border color is paint-only: only the border widths and styles feed the layout boxes. Treating
    // it as layout would relayout the scene for a color fade (and make color interpolation request
    // layout work, which V1 does not do).
    if (property == "border-color" || property == "border-top-color" ||
        property == "border-right-color" || property == "border-bottom-color" ||
        property == "border-left-color") {
        return false;
    }
    if (property == "display" || property == "position" || property == "box-sizing" ||
        property == "width" || property == "height" || property == "min-width" ||
        property == "min-height" || property == "max-width" || property == "max-height" ||
        property == "aspect-ratio" || property == "gap" || property == "row-gap" ||
        property == "column-gap" || property == "font-family" || property == "font-size" ||
        property == "font-weight" || property == "font-feature-settings" ||
        property == "font-kerning" || property == "font-variant-ligatures" ||
        property == "font-variant-numeric" || property == "font-variant-caps" ||
        property == "font-variant-east-asian" || property == "font-variant-position" ||
        property == "font-variant-alternates" || property == "font-style" ||
        property == "line-height" || property == "letter-spacing" || property == "word-spacing" ||
        property == "white-space" || property == "white-space-collapse" ||
        property == "text-align" || property == "text-transform" || property == "writing-mode" ||
        property == "line-clamp" || property == "overflow-wrap" || property == "word-break" ||
        property == "text-indent" || property == "text-wrap" || property == "scrollbar-gutter" ||
        property == "order" ||
        // An `inside` marker is a first-line box of the item's first Text, so its position and
        // type (the counter's width) feed that Text's wrap (docs/design/list-style-inside.md).
        // A counter's value changes the same marker text, so the counter longhands reflow too
        // (docs/design/counters.md).
        property == "list-style-position" || property == "list-style-type" ||
        property == "list-style-image" || property == "counter-reset" ||
        property == "counter-increment" || property == "counter-set") {
        return true;
    }
    return starts_with(property, "margin-") || starts_with(property, "padding-") ||
           starts_with(property, "border-") || starts_with(property, "flex-") ||
           starts_with(property, "grid-") || starts_with(property, "align-") ||
           starts_with(property, "justify-") || starts_with(property, "inset-inline-") ||
           property == "top" || property == "right" || property == "bottom" || property == "left";
}

bool is_essential_animation_property(std::string_view property) {
    // `visibility` gates hit testing and focus, so freezing it would leave a hidden node live.
    return is_layout_property(property) || property == "transform" || property == "translate" ||
           property == "rotate" || property == "scale" || property == "opacity" ||
           property == "visibility";
}

bool is_non_essential_animation(const style::KeyframeBlock& block) {
    bool any = false;
    for (const style::KeyframeStep& step : block.steps) {
        for (const style::Declaration& declaration : step.declarations) {
            if (is_essential_animation_property(declaration.property)) {
                return false;
            }
            any = true;
        }
    }
    return any;
}

Dirty dirty_for_property(std::string_view property) {
    if (is_custom_property(property)) {
        // Setting a custom property changes no computed value by itself: its `var()` consumers must
        // be re-resolved, which the style stage does. Then layout and paint follow, because a
        // consumer may be `width`, `color` or anything between. Marking the full chain is the only
        // sound answer without walking the declaration graph per frame.
        return Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render;
    }
    // The scene's hidden flag comes from the style stage, which must run when a held exit
    // transition finishes (issue #1313).
    if (property == "visibility") {
        return Dirty::Style | Dirty::Paint | Dirty::Render;
    }
    if (property == "display") {
        return Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render;
    }
    if (is_layout_property(property)) {
        return Dirty::Layout | Dirty::Paint | Dirty::Render;
    }
    return Dirty::Paint | Dirty::Render;
}

Dirty dirty_for_declarations(const std::vector<style::Declaration>& declarations) {
    Dirty dirty = Dirty::Clean;
    for (const style::Declaration& declaration : declarations) {
        dirty = dirty | dirty_for_property(declaration.property);
    }
    return dirty;
}

bool paint_dirties_subtree(std::string_view property) {
    // A node's opacity multiplies each primitive its descendants emit (paint-pass.md section
    // 14.1), so fading a parent changes the children's pixels even though `opacity` is not an
    // inherited CSS property. `clip-path` is the same kind of property: it clips every primitive
    // the subtree emits (ADR-068), so animating it on a parent repaints the children too. A layout
    // property re-dirties its subtree through layout instead.
    return property == "opacity" || property == "clip-path";
}

bool declarations_dirty_paint_subtree(const std::vector<style::Declaration>& declarations) {
    for (const style::Declaration& declaration : declarations) {
        if (paint_dirties_subtree(declaration.property)) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::ui::animation
