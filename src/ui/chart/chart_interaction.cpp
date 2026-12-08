// SPDX-License-Identifier: MIT
//
// ChartInteraction: state, spec derivation, pointer, legend and keyboard. Zoom, pan and gesture
// input are in chart_interaction_zoom.cpp.

#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/chart/chart_overlay.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::chart {

namespace {

const OptionsChartScene kEmptyScene;

bool category_type(ChartType t) noexcept {
    return t == ChartType::Bar || t == ChartType::Line || t == ChartType::Area;
}

bool same_tooltip(const ChartTooltip& a, const ChartTooltip& b) noexcept {
    if (a.visible != b.visible || a.entries.size() != b.entries.size() ||
        a.position.x != b.position.x || a.position.y != b.position.y ||
        a.crosshair.vertical != b.crosshair.vertical ||
        a.crosshair.horizontal != b.crosshair.horizontal || a.crosshair.x != b.crosshair.x ||
        a.crosshair.y != b.crosshair.y || a.title != b.title) {
        return false;
    }
    for (std::size_t i = 0; i < a.entries.size(); ++i) {
        const ChartTooltipEntry& x = a.entries[i];
        const ChartTooltipEntry& y = b.entries[i];
        if (x.series != y.series || x.index != y.index || x.value_text != y.value_text) {
            return false;
        }
    }
    return true;
}

} // namespace

ChartInteraction::ChartInteraction(ChartSpec base, ChartEvents events)
    : base_(std::move(base)),
      events_(std::move(events)) {
    legend_.resize(base_.series.size());
    configure_from_options();
    filtered_ = apply_legend(base_, legend_, 0.35f, &kept_);
    domain_ = chart_domain(filtered_);
    viewport_ =
        ChartViewport(domain_.x, domain_.y, base_.options.zoom.type, base_.options.zoom.min_span);
    brush_ = ChartBrush(domain_.x);
    configure_from_options();
    if (base_.options.selection.enabled && base_.options.selection.x_min &&
        base_.options.selection.x_max) {
        (void)brush_.set_window({*base_.options.selection.x_min, *base_.options.selection.x_max});
    }
    apply_window();
    dirty_ = false;
}

void ChartInteraction::configure_from_options() {
    viewport_.set_type(base_.options.zoom.type);
    viewport_.set_min_span(base_.options.zoom.min_span);
    ChartAnimationOptions a = base_.options.animations;
    a.reduced_motion = a.reduced_motion || reduced_motion_;
    viewport_.set_animation(a);
}

void ChartInteraction::set_reduced_motion(bool reduced) {
    reduced_motion_ = reduced;
    configure_from_options();
    if (reduced && viewport_.animating()) {
        viewport_.finish();
        apply_window();
    }
}

void ChartInteraction::set_base_spec(const ChartSpec& spec) {
    base_ = spec;
    configure_from_options();
    rebuild();
}

void ChartInteraction::rebuild() {
    std::optional<ChartFocus> focus;
    if (keynav_.focus()) {
        focus = to_full(*keynav_.focus());
    }
    legend_.resize(base_.series.size());
    filtered_ = apply_legend(base_, legend_, 0.35f, &kept_);
    domain_ = chart_domain(filtered_);
    viewport_.set_domain(domain_.x, domain_.y);
    brush_.set_domain(domain_.x);
    std::erase_if(selected_, [&](const ChartFocus& f) {
        return f.series >= base_.series.size() || f.index >= chart_point_count(base_, f.series);
    });
    apply_window();
    keynav_.clear();
    if (focus) {
        if (const auto drawn = to_drawn(*focus)) {
            (void)keynav_.set_focus(effective_, drawn->series, drawn->index);
        }
    }
}

void ChartInteraction::apply_window() {
    const auto& zoom = base_.options.zoom;
    ChartWindowedSpec w = apply_chart_window(
        filtered_, domain_, zoom.enabled ? viewport_.window_x() : domain_.x,
        zoom.enabled ? viewport_.window_y() : domain_.y, zoom.enabled && zoom.auto_scale);
    effective_ = std::move(w.spec);
    offset_ = w.category_offset;
    dirty_ = true;
}

bool ChartInteraction::advance(double dt_ms) {
    if (!viewport_.advance(dt_ms)) {
        return false;
    }
    apply_window();
    return true;
}

void ChartInteraction::set_drawn(const ChartSpec* drawn, const OptionsChartScene* scene) {
    drawn_spec_ = drawn;
    scene_ = scene;
    keynav_.validate(effective_);
    (void)refresh_tooltip();
}

ChartFocus ChartInteraction::to_full(const ChartFocus& drawn) const {
    ChartFocus f = drawn;
    if (f.series < kept_.size()) {
        f.series = kept_[f.series];
    }
    if (category_type(base_.type)) {
        f.index += offset_;
    }
    return f;
}

std::optional<ChartFocus> ChartInteraction::to_drawn(const ChartFocus& full) const {
    const auto it = std::ranges::find(kept_, full.series);
    if (it == kept_.end()) {
        return std::nullopt;
    }
    ChartFocus f{static_cast<std::size_t>(it - kept_.begin()), full.index};
    if (category_type(base_.type)) {
        if (f.index < offset_) {
            return std::nullopt;
        }
        f.index -= offset_;
    }
    if (f.index >= chart_point_count(effective_, f.series)) {
        return std::nullopt;
    }
    return f;
}

std::optional<std::pair<double, double>>
ChartInteraction::fractions(rendering::path::PointF p) const {
    if (scene_ == nullptr || !(scene_->plot.width > 0.0f) || !(scene_->plot.height > 0.0f)) {
        return std::nullopt;
    }
    const auto& r = scene_->plot;
    const double ax = std::clamp(static_cast<double>((p.x - r.x) / r.width), 0.0, 1.0);
    const double ay = std::clamp(static_cast<double>((p.y - r.y) / r.height), 0.0, 1.0);
    if (scene_->horizontal) {
        return std::pair{ay, ax}; // categories run top to bottom, values left to right
    }
    return std::pair{ax, 1.0 - ay};
}

ChartPointEvent ChartInteraction::point_event(rendering::path::PointF pointer,
                                              const std::optional<ChartTooltipEntry>& datum) const {
    ChartPointEvent e;
    e.x = pointer.x;
    e.y = pointer.y;
    if (datum) {
        const ChartFocus full = to_full({datum->series, datum->index});
        e.series_index = static_cast<std::int32_t>(full.series);
        e.data_point_index = static_cast<std::int32_t>(full.index);
        e.value = datum->value;
    }
    return e;
}

bool ChartInteraction::refresh_tooltip() {
    ChartTooltip next;
    if (pointer_ && !over_ui(*pointer_) && drawn_spec_ != nullptr && scene_ != nullptr) {
        next = build_chart_tooltip(*drawn_spec_, *scene_, *pointer_);
        for (ChartTooltipEntry& e : next.entries) {
            const ChartFocus full = to_full({e.series, e.index});
            e.series = full.series;
            e.index = full.index;
        }
    }
    if (same_tooltip(next, tooltip_)) {
        return false;
    }
    tooltip_ = std::move(next);
    return true;
}

bool ChartInteraction::pointer_move(rendering::path::PointF pointer) {
    pointer_ = pointer;
    const bool ui = update_ui_hover(pointer);
    const bool changed = refresh_tooltip() || ui;
    if (events_.on_mouse_move && drawn_spec_ != nullptr && scene_ != nullptr) {
        events_.on_mouse_move(point_event(pointer, chart_datum_at(*drawn_spec_, *scene_, pointer)));
    }
    return changed;
}

bool ChartInteraction::pointer_leave() {
    pointer_.reset();
    const bool hot = std::exchange(reset_hot_, false);
    const bool legend = legend_leave();
    return refresh_tooltip() || hot || legend;
}

bool ChartInteraction::toggle_selected(const ChartFocus& full) {
    const auto it = std::ranges::find(selected_, full);
    const bool now = it == selected_.end();
    if (now) {
        selected_.push_back(full);
    } else {
        selected_.erase(it);
    }
    if (events_.on_data_point_selection) {
        events_.on_data_point_selection(
            {static_cast<std::int32_t>(full.series), static_cast<std::int32_t>(full.index), now});
    }
    return true;
}

bool ChartInteraction::is_selected(std::size_t series, std::size_t index) const {
    return std::ranges::find(selected_, ChartFocus{series, index}) != selected_.end();
}

bool ChartInteraction::click(rendering::path::PointF pointer) {
    if (scene_ != nullptr) {
        if (const auto entry = chart_legend_hit(*scene_, pointer)) {
            return legend_click(*entry);
        }
        if (over_reset(pointer)) {
            reset_hot_ = false;
            return reset_zoom();
        }
    }
    std::optional<ChartTooltipEntry> datum;
    if (drawn_spec_ != nullptr && scene_ != nullptr) {
        datum = chart_datum_at(*drawn_spec_, *scene_, pointer);
    }
    if (events_.on_click) {
        events_.on_click(point_event(pointer, datum));
    }
    return datum ? toggle_selected(to_full({datum->series, datum->index})) : false;
}

bool ChartInteraction::legend_click(std::size_t series) {
    if (series >= base_.series.size()) {
        return false;
    }
    bool changed = false;
    if (base_.options.legend.on_item_click == ChartLegendItemClick::Toggle) {
        changed = legend_.toggle(series);
        if (changed) {
            rebuild();
        }
    }
    if (events_.on_legend_click) {
        events_.on_legend_click({static_cast<std::int32_t>(series), legend_.hidden(series)});
    }
    return changed;
}

bool ChartInteraction::legend_hover(std::size_t series) {
    if (!base_.options.legend.highlight_on_hover || !legend_.highlight(series)) {
        return false;
    }
    rebuild();
    return true;
}

bool ChartInteraction::legend_leave() {
    if (!legend_.clear_highlight()) {
        return false;
    }
    rebuild();
    return true;
}

bool ChartInteraction::brush_key(ChartKey key, Modifier modifiers) {
    const bool shift = has_modifier(modifiers, Modifier::Shift);
    const bool alt = has_modifier(modifiers, Modifier::Alt);
    bool changed = false;
    if (key == ChartKey::Home) {
        changed = brush_.step(ChartBrushStep::SelectAll);
    } else if (key == ChartKey::Left || key == ChartKey::Right) {
        const bool right = key == ChartKey::Right;
        ChartBrushStep s = right ? ChartBrushStep::MoveRight : ChartBrushStep::MoveLeft;
        if (shift) {
            s = right ? ChartBrushStep::GrowEnd : ChartBrushStep::ShrinkEnd;
        } else if (alt) {
            s = right ? ChartBrushStep::ShrinkStart : ChartBrushStep::GrowStart;
        }
        changed = brush_.step(s);
    } else {
        return false;
    }
    if (changed && events_.on_selection) {
        events_.on_selection({brush_.window().lo, brush_.window().hi});
    }
    return changed;
}

bool ChartInteraction::key(ChartKey key, Modifier modifiers) {
    if (has_modifier(modifiers, Modifier::Control) && base_.options.selection.enabled) {
        return brush_key(key, modifiers);
    }
    const ChartKeyNavResult r = keynav_.key(effective_, key);
    if (r.activated && keynav_.focus()) {
        toggle_selected(to_full(*keynav_.focus()));
    }
    return r.handled;
}

std::optional<ChartFocus> ChartInteraction::focus() const {
    if (!keynav_.focus()) {
        return std::nullopt;
    }
    return to_full(*keynav_.focus());
}

std::string ChartInteraction::live_text() const {
    return keynav_.focus()
               ? chart_point_label(effective_, keynav_.focus()->series, keynav_.focus()->index)
               : std::string{};
}

std::vector<ChartKeyNavChild> ChartInteraction::keynav_children(std::size_t max) const {
    std::vector<ChartKeyNavChild> out = chart_keynav_children(
        effective_, scene_ != nullptr ? *scene_ : kEmptyScene, keynav_.focus(), max);
    for (ChartKeyNavChild& c : out) {
        c.point = to_full(c.point);
    }
    return out;
}

} // namespace tessera::ui::chart
