// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_tween.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace {

using Record = ChartTweenRecord;

// Not clamped at 1: a spring overshoots its target. The finished tween returns the target through
// mix's `done`, so the end is still exact.
float lerp(float a, float b, float t) noexcept {
    return t <= 0.0f ? a : a + (b - a) * t;
}

// Interpolates every field; the end points are returned exactly so a finished tween equals its
// target bit for bit. `done` is the raw progress reaching 1 (an eased t can pass 1 mid-flight).
Record mix(const Record& from, const Record& to, float t, bool done) noexcept {
    if (t <= 0.0f && !done) {
        Record r = from;
        r.life = to.life;
        r.emphasis = 0.0f;
        return r;
    }
    if (done) {
        Record r = to;
        r.emphasis = 0.0f;
        return r;
    }
    Record r = to;
    r.rect.x = lerp(from.rect.x, to.rect.x, t);
    r.rect.y = lerp(from.rect.y, to.rect.y, t);
    r.rect.width = lerp(from.rect.width, to.rect.width, t);
    r.rect.height = lerp(from.rect.height, to.rect.height, t);
    r.center.x = lerp(from.center.x, to.center.x, t);
    r.center.y = lerp(from.center.y, to.center.y, t);
    r.radius = lerp(from.radius, to.radius, t);
    r.y = lerp(from.y, to.y, t);
    r.start_angle = lerp(from.start_angle, to.start_angle, t);
    r.end_angle = lerp(from.end_angle, to.end_angle, t);
    r.opacity = std::clamp(lerp(from.opacity, to.opacity, t), 0.0f, 1.0f);
    // An overshoot back through zero must not give a negative size.
    r.radius = std::max(r.radius, 0.0f);
    r.rect.width = std::max(r.rect.width, 0.0f);
    r.rect.height = std::max(r.rect.height, 0.0f);
    r.emphasis = 0.0f;
    return r;
}

// The shape an item grows from or shrinks to: flat on the baseline, zero radius, zero sweep.
Record collapsed(Record r, const ChartTweenBaseline& baseline, bool fade) noexcept {
    if (baseline.axis == ChartGrowAxis::Vertical) {
        r.rect.y = baseline.coord;
        r.rect.height = 0.0f;
        r.y = baseline.coord;
    } else {
        r.rect.x = baseline.coord;
        r.rect.width = 0.0f;
    }
    r.radius = 0.0f;
    r.end_angle = r.start_angle;
    if (fade) {
        r.opacity = 0.0f;
    }
    return r;
}

float clamp01(double v) noexcept {
    if (!(v > 0.0)) {
        return 0.0f;
    }
    return v >= 1.0 ? 1.0f : static_cast<float>(v);
}

// True when an idle (snapped) update would settle to exactly the current output: same records
// in the same order, key and interpolated geometry equal. The caller then keeps its items
// instead of rebuilding them (the O(N) sort + item copy of a data update whose drawn marks did
// not move); the settled output is bit-identical because settle writes `to` and `from = to` is
// already the current record.
inline bool same_geometry(const Record& a, const Record& b) noexcept {
    return a.key == b.key && a.rect.x == b.rect.x && a.rect.y == b.rect.y &&
           a.rect.width == b.rect.width && a.rect.height == b.rect.height &&
           a.center.x == b.center.x && a.center.y == b.center.y && a.radius == b.radius &&
           a.y == b.y && a.start_angle == b.start_angle && a.end_angle == b.end_angle &&
           a.opacity == b.opacity;
}

} // namespace

float chart_spring_ease(float t, float damping_ratio) noexcept {
    if (!(t > 0.0f)) {
        return 0.0f;
    }
    if (t >= 1.0f) {
        return 1.0f;
    }
    // Decay rate chosen so the envelope is under half a percent at t = 1.
    constexpr double kDecay = 5.298;   // ln(1 / 0.005)
    constexpr double kCritical = 7.43; // e^-w (1 + w) = 0.005
    const float ratio = std::isfinite(damping_ratio) ? damping_ratio : 0.55f;
    const double zeta = std::clamp<double>(ratio, 0.1, 1.0);
    const double x = t;
    double s = 0.0;
    double end = 0.0;
    if (zeta >= 1.0) {
        s = 1.0 - std::exp(-kCritical * x) * (1.0 + kCritical * x);
        end = 1.0 - std::exp(-kCritical) * (1.0 + kCritical);
    } else {
        const double w0 = kDecay / zeta;
        const double wd = w0 * std::sqrt(1.0 - zeta * zeta);
        const double k = zeta * w0 / wd;
        s = 1.0 - std::exp(-kDecay * x) * (std::cos(wd * x) + k * std::sin(wd * x));
        end = 1.0 - std::exp(-kDecay) * (std::cos(wd) + k * std::sin(wd));
    }
    return static_cast<float>(s + (1.0 - end) * x);
}

float chart_ease(const ChartAnimationOptions& options, float t) noexcept {
    return options.spring ? chart_spring_ease(t, options.spring_damping)
                          : animation::ease(options.easing, t);
}

bool ChartTween::snaps() const noexcept {
    return !options_.enabled || options_.reduced_motion;
}

void ChartTween::set_options(ChartAnimationOptions options) {
    options_ = std::move(options);
    if (snaps()) {
        finish();
    }
}

void ChartTween::start(std::span<const ChartTweenRecord> final_records, ChartInitialDraw mode,
                       ChartTweenBaseline baseline) {
    items_.clear();
    items_.reserve(final_records.size());
    mode_ = mode;
    sweeping_ = false;
    line_progress_ = 1.0f;
    sweep_progress_ = 1.0f;
    running_ = false;
    elapsed_ms_ = 0.0;
    item_duration_ms_ = std::max(0.0, options_.speed_ms);
    total_ms_ = 0.0;

    const bool animate = !snaps() && mode != ChartInitialDraw::None && item_duration_ms_ > 0.0;
    const double delay = std::max(0.0, options_.delay_ms);
    const double stagger = options_.gradually ? std::max(0.0, options_.gradually_delay_ms) : 0.0;
    for (std::size_t i = 0; i < final_records.size(); ++i) {
        Item item;
        item.to = final_records[i];
        item.to.life = Record::Life::Stable;
        item.from = (animate && mode == ChartInitialDraw::Grow)
                        ? collapsed(item.to, baseline, false)
                        : item.to;
        // A line draw is one motion of the whole line: no per-item stagger.
        item.delay_ms =
            delay + (mode == ChartInitialDraw::LineDraw ? 0.0 : static_cast<double>(i) * stagger);
        total_ms_ = std::max(total_ms_, item.delay_ms + item_duration_ms_);
        items_.push_back(item);
    }
    if (animate && mode == ChartInitialDraw::LineDraw) {
        line_progress_ = 0.0f;
        total_ms_ = std::max(total_ms_, delay + item_duration_ms_);
    } else if (animate && mode == ChartInitialDraw::Sweep) {
        sweeping_ = !items_.empty();
        sweep_progress_ = sweeping_ ? 0.0f : 1.0f;
        for (Item& item : items_) {
            item.delay_ms = 0.0; // the sweep is one global motion, delayed once below
        }
        total_ms_ = delay + item_duration_ms_;
    }
    running_ =
        animate && (total_ms_ > 0.0) && (!items_.empty() || mode == ChartInitialDraw::LineDraw);
    if (!running_) {
        sweeping_ = false;
        line_progress_ = 1.0f;
        sweep_progress_ = 1.0f;
        elapsed_ms_ = total_ms_;
    }
    refresh();
}

void ChartTween::update(std::span<const ChartTweenRecord> next, ChartTweenBaseline baseline) {
    // Idle fast path: the tween is not running and this update would only settle (animations
    // off, reduced motion, dynamic off, or a zero dynamic duration), and the new records are
    // the current output unchanged. Keeping the items is exactly what settle_output would
    // produce, so the drawn frame and every later tween match by source index stay identical,
    // without the O(N) key sort and item rebuild a no-move data update used to pay. The
    // lifecycle fields reset exactly as the slow path's settle does.
    const bool settles = snaps() || !options_.dynamic || !(options_.dynamic_speed_ms > 0.0);
    if (!running_ && settles && next.size() == current_.size() &&
        std::ranges::equal(next, current_, same_geometry)) {
        mode_ = ChartInitialDraw::None;
        sweeping_ = false;
        line_progress_ = 1.0f;
        sweep_progress_ = 1.0f;
        elapsed_ms_ = 0.0;
        item_duration_ms_ = 0.0;
        total_ms_ = 0.0;
        for (Item& item : items_) {
            item.to.life = Record::Life::Stable;
            item.from = item.to;
        }
        apply_hover();
        return;
    }
    if (!running_ && settles) {
        // Settling update with moved records: the slow path below matches every record by key
        // (an O(N log N) sort plus a full item rebuild) only to settle_output(), which discards
        // each item's `from` and keeps exactly `next`, in order, as Stable items — unmatched
        // records are not kept as Leaving when the update cannot animate. Overwriting the held
        // items with `next` and settling therefore produces the identical output and lifecycle
        // in O(N) with no allocation beyond a possible growth resize.
        items_.resize(next.size());
        for (std::size_t i = 0; i < next.size(); ++i) {
            items_[i].to = next[i];
            items_[i].to.life = Record::Life::Stable;
            items_[i].from = items_[i].to;
            items_[i].delay_ms = 0.0;
        }
        mode_ = ChartInitialDraw::None;
        sweeping_ = false;
        sweep_progress_ = 1.0f;
        line_progress_ = 1.0f;
        elapsed_ms_ = 0.0;
        item_duration_ms_ = 0.0;
        total_ms_ = 0.0;
        running_ = false;
        settle_output();
        return;
    }
    std::vector<Item> items;
    items.reserve(next.size() + current_.size());
    std::vector<std::size_t> prior(current_.size());
    for (std::size_t i = 0; i < prior.size(); ++i) {
        prior[i] = i;
    }
    std::ranges::stable_sort(
        prior, [this](std::size_t a, std::size_t b) { return current_[a].key < current_[b].key; });
    std::vector<bool> matched(current_.size(), false);
    auto find_prior = [&](std::size_t key) -> const Record* {
        auto it = std::ranges::lower_bound(prior, key, {},
                                           [this](std::size_t i) { return current_[i].key; });
        if (it == prior.end() || current_[*it].key != key) {
            return nullptr;
        }
        matched[*it] = true;
        return &current_[*it];
    };

    const bool animate = !snaps() && options_.dynamic && options_.dynamic_speed_ms > 0.0;
    for (const Record& rec : next) {
        Item item;
        item.to = rec;
        item.to.life = Record::Life::Stable;
        const Record* old = find_prior(rec.key);
        if (old != nullptr) {
            item.from = *old;
        } else {
            item.from = collapsed(item.to, baseline, true);
            item.to.life = Record::Life::Entering;
        }
        items.push_back(item);
    }
    if (animate) {
        for (std::size_t i = 0; i < current_.size(); ++i) {
            if (matched[i]) {
                continue;
            }
            Item item;
            item.from = current_[i];
            item.to = collapsed(current_[i], baseline, true);
            item.to.life = Record::Life::Leaving;
            items.push_back(item);
        }
    }
    items_ = std::move(items);
    mode_ = ChartInitialDraw::None;
    sweeping_ = false;
    sweep_progress_ = 1.0f;
    line_progress_ = 1.0f;
    elapsed_ms_ = 0.0;
    item_duration_ms_ = animate ? options_.dynamic_speed_ms : 0.0;
    total_ms_ = item_duration_ms_;
    running_ = animate && !items_.empty();
    if (!running_) {
        settle_output();
        return;
    }
    refresh();
}

void ChartTween::settle_output() {
    std::erase_if(items_, [](const Item& i) { return i.to.life == Record::Life::Leaving; });
    for (Item& item : items_) {
        item.to.life = Record::Life::Stable;
        item.from = item.to;
    }
    running_ = false;
    sweeping_ = false;
    line_progress_ = 1.0f;
    sweep_progress_ = 1.0f;
    elapsed_ms_ = total_ms_;
    refresh();
}

void ChartTween::refresh() {
    current_.resize(items_.size());
    const double dur = item_duration_ms_;
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const Item& item = items_[i];
        float t = 1.0f;
        if (running_) {
            t = dur > 0.0 ? clamp01((elapsed_ms_ - item.delay_ms) / dur) : 1.0f;
            if (t > 0.0f && t < 1.0f) {
                t = chart_ease(options_, t);
            }
        }
        const bool done = !running_ || dur <= 0.0 || (elapsed_ms_ - item.delay_ms) >= dur;
        current_[i] = mix(item.from, item.to, t, done);
    }
    if (running_ && (mode_ == ChartInitialDraw::LineDraw || sweeping_)) {
        const float raw =
            dur > 0.0 ? clamp01((elapsed_ms_ - std::max(0.0, options_.delay_ms)) / dur) : 1.0f;
        const float p =
            (raw > 0.0f && raw < 1.0f) ? std::clamp(chart_ease(options_, raw), 0.0f, 1.0f) : raw;
        if (mode_ == ChartInitialDraw::LineDraw) {
            line_progress_ = p;
        } else {
            sweep_progress_ = p;
        }
    }
    if (sweeping_ && !current_.empty()) {
        const float origin = items_.front().to.start_angle;
        const float total = items_.back().to.end_angle - origin;
        const float limit = origin + sweep_progress_ * total;
        const bool forward = total >= 0.0f;
        auto clip = [&](float a) { return forward ? std::min(a, limit) : std::max(a, limit); };
        for (Record& r : current_) {
            r.start_angle = clip(r.start_angle);
            r.end_angle = clip(r.end_angle);
        }
    }
    apply_hover();
}

void ChartTween::apply_hover() {
    if (hovers_.empty()) {
        for (Record& r : current_) {
            r.emphasis = 0.0f;
        }
        return;
    }
    for (Record& r : current_) {
        r.emphasis = 0.0f;
        for (const Hover& h : hovers_) {
            if (h.key == r.key) {
                r.emphasis = (h.value > 0.0f && h.value < 1.0f)
                                 ? animation::ease(options_.easing, h.value)
                                 : h.value;
                break;
            }
        }
    }
}

void ChartTween::set_hover(std::size_t key, bool hovered) {
    const bool instant = snaps() || options_.hover_ms <= 0.0;
    if (hovered) {
        for (Hover& h : hovers_) {
            if (h.key != key) {
                h.target = 0.0f;
            }
        }
    }
    auto it = std::ranges::find(hovers_, key, &Hover::key);
    if (it == hovers_.end()) {
        if (!hovered) {
            return;
        }
        hovers_.push_back(Hover{key, 0.0f, 1.0f});
    } else {
        it->target = hovered ? 1.0f : 0.0f;
    }
    if (instant) {
        for (Hover& h : hovers_) {
            h.value = h.target;
        }
    }
    std::erase_if(hovers_, [](const Hover& h) { return h.value == 0.0f && h.target == 0.0f; });
    hover_active_ =
        std::ranges::any_of(hovers_, [](const Hover& h) { return h.value != h.target; });
    apply_hover();
}

void ChartTween::clear_hover() {
    for (Hover& h : hovers_) {
        h.target = 0.0f;
        if (snaps() || options_.hover_ms <= 0.0) {
            h.value = 0.0f;
        }
    }
    std::erase_if(hovers_, [](const Hover& h) { return h.value == 0.0f && h.target == 0.0f; });
    hover_active_ =
        std::ranges::any_of(hovers_, [](const Hover& h) { return h.value != h.target; });
    apply_hover();
}

bool ChartTween::advance(double dt_ms) {
    if (!(dt_ms > 0.0) || !std::isfinite(dt_ms) || !is_active()) {
        return false;
    }
    bool changed = false;
    if (running_) {
        elapsed_ms_ += dt_ms;
        if (elapsed_ms_ >= total_ms_) {
            settle_output();
        } else {
            refresh();
        }
        changed = true;
    }
    if (hover_active_) {
        const float step = static_cast<float>(dt_ms / options_.hover_ms);
        for (Hover& h : hovers_) {
            if (h.value < h.target) {
                h.value = std::min(h.target, h.value + step);
            } else if (h.value > h.target) {
                h.value = std::max(h.target, h.value - step);
            }
        }
        std::erase_if(hovers_, [](const Hover& h) { return h.value == 0.0f && h.target == 0.0f; });
        hover_active_ =
            std::ranges::any_of(hovers_, [](const Hover& h) { return h.value != h.target; });
        apply_hover();
        changed = true;
    }
    return changed;
}

void ChartTween::finish() {
    if (running_) {
        settle_output();
    }
    for (Hover& h : hovers_) {
        h.value = h.target;
    }
    std::erase_if(hovers_, [](const Hover& h) { return h.value == 0.0f && h.target == 0.0f; });
    hover_active_ = false;
    apply_hover();
}

float ChartTween::line_dash_phase(float path_length) const noexcept {
    return path_length * (1.0f - line_progress_);
}

double ChartTween::remaining_ms() const noexcept {
    double left = running_ ? std::max(0.0, total_ms_ - elapsed_ms_) : 0.0;
    for (const Hover& h : hovers_) {
        left = std::max(left, static_cast<double>(std::fabs(h.target - h.value)) *
                                  std::max(0.0, options_.hover_ms));
    }
    return left;
}

} // namespace tessera::ui::chart
