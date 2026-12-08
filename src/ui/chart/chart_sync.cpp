// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/chart/chart_sync.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {
namespace {

ChartWindow to_fraction(const ChartWindow& w, const ChartWindow& full) noexcept {
    const double span = full.span();
    if (!(span > 0.0)) {
        return {0.0, 1.0};
    }
    return {std::clamp((w.lo - full.lo) / span, 0.0, 1.0),
            std::clamp((w.hi - full.lo) / span, 0.0, 1.0)};
}

ChartWindow from_fraction(const ChartWindow& f, const ChartWindow& full) noexcept {
    return {full.lo + f.lo * full.span(), full.lo + f.hi * full.span()};
}

bool near(const ChartWindow& a, const ChartWindow& b) noexcept {
    return std::fabs(a.lo - b.lo) < 1e-9 && std::fabs(a.hi - b.hi) < 1e-9;
}

} // namespace

ChartSyncGroup::Slot* ChartSyncGroup::find(Member who) noexcept {
    for (Slot& s : slots_) {
        if (s.id == who && s.live) {
            return &s;
        }
    }
    return nullptr;
}

ChartSyncGroup::Member ChartSyncGroup::join() {
    const Member id = next_++;
    slots_.push_back({id, 0, true});
    return id;
}

void ChartSyncGroup::leave(Member member) noexcept {
    if (Slot* s = find(member)) {
        s->live = false;
    }
    if (cursor_owner_ == member) {
        cursor_.reset();
        cursor_owner_ = 0;
    }
}

std::size_t ChartSyncGroup::members() const noexcept {
    return static_cast<std::size_t>(
        std::ranges::count_if(slots_, [](const Slot& s) { return s.live; }));
}

bool ChartSyncGroup::publish_window(Member who, ChartWindow fraction) {
    Slot* me = find(who);
    if (me == nullptr || !std::isfinite(fraction.lo) || !std::isfinite(fraction.hi)) {
        return false;
    }
    fraction.lo = std::clamp(fraction.lo, 0.0, 1.0);
    fraction.hi = std::clamp(fraction.hi, 0.0, 1.0);
    if (!(fraction.hi > fraction.lo) || near(fraction, window_)) {
        return false;
    }
    window_ = fraction;
    ++version_;
    me->seen = version_;
    return true;
}

std::optional<ChartWindow> ChartSyncGroup::take_window(Member who) {
    Slot* me = find(who);
    if (me == nullptr || me->seen == version_) {
        return std::nullopt;
    }
    me->seen = version_;
    return window_;
}

void ChartSyncGroup::publish_cursor(Member who, std::optional<double> fraction) {
    if (find(who) == nullptr) {
        return;
    }
    if (fraction.has_value() && std::isfinite(*fraction)) {
        cursor_ = std::clamp(*fraction, 0.0, 1.0);
        cursor_owner_ = who;
    } else if (cursor_owner_ == who) {
        cursor_.reset();
        cursor_owner_ = 0;
    }
}

std::optional<double> ChartSyncGroup::cursor_for(Member who) const noexcept {
    return cursor_owner_ == who ? std::nullopt : cursor_;
}

ChartSyncResult sync_chart(ChartSyncGroup& group, ChartSyncGroup::Member member, ChartSyncRole role,
                           ChartInteraction& interaction, bool animate) {
    ChartSyncResult result;
    const bool brush = role == ChartSyncRole::Brush;
    const ChartWindow& full =
        brush ? interaction.brush().domain() : interaction.viewport().full_x();
    if (const auto other = group.take_window(member)) {
        const ChartWindow window = from_fraction(*other, full);
        result.applied = brush ? interaction.set_brush_window(window)
                               : interaction.set_view_window(window, animate);
    } else {
        const ChartWindow own = to_fraction(
            brush ? interaction.brush().window() : interaction.viewport().target_x(), full);
        result.published = group.publish_window(member, own);
    }
    if (const auto mine = interaction.pointer_fraction()) {
        group.publish_cursor(member, mine);
    } else if (const auto theirs = group.cursor_for(member)) {
        result.cursor = interaction.set_pointer_fraction(theirs);
    } else {
        group.publish_cursor(member, std::nullopt);
        result.cursor = interaction.set_pointer_fraction(std::nullopt);
    }
    return result;
}

bool ChartInteraction::set_brush_window(const ChartWindow& window) {
    if (brush_.window() == window || !brush_.set_window(window)) {
        return false;
    }
    dirty_ = true;
    return true;
}

bool ChartInteraction::set_view_window(const ChartWindow& window, bool animate) {
    if (!zoom_enabled() || !viewport_.set_window(window, viewport_.target_y(), animate)) {
        return false;
    }
    if (!viewport_.animating()) {
        apply_window();
    }
    return true;
}

std::optional<double> ChartInteraction::pointer_fraction() const {
    if (!pointer_ || scene_ == nullptr || !(scene_->plot.width > 0.0f) ||
        (synced_pointer_ && synced_pointer_->x == pointer_->x &&
         synced_pointer_->y == pointer_->y)) {
        return std::nullopt;
    }
    const auto& r = scene_->plot;
    if (pointer_->x < r.x || pointer_->x > r.right() || pointer_->y < r.y ||
        pointer_->y > r.bottom()) {
        return std::nullopt;
    }
    return static_cast<double>((pointer_->x - r.x) / r.width);
}

bool ChartInteraction::set_pointer_fraction(std::optional<double> fraction) {
    if (!fraction) {
        if (!synced_pointer_) {
            return false;
        }
        synced_pointer_.reset();
        return pointer_leave();
    }
    if (scene_ == nullptr || !(scene_->plot.width > 0.0f)) {
        return false;
    }
    const auto& r = scene_->plot;
    const rendering::path::PointF at{r.x + static_cast<float>(*fraction) * r.width,
                                     r.y + r.height * 0.5f};
    synced_pointer_ = at;
    return pointer_move(at);
}

} // namespace tessera::ui::chart
