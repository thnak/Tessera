// SPDX-License-Identifier: MIT
//
// The clock: what is on screen, how playback advances and when the next tick is wanted.

#include "lottie_binding_impl.hpp"
#include "tessera/rendering/rhi/types.hpp"

#include <algorithm>
#include <cstddef>

namespace tessera::ui::lottie {
namespace {

namespace rhi = rendering::rhi;

// The most time one tick may add beyond the frame it was asked for: a stalled or occluded window
// resumes where it was instead of jumping.
constexpr double kMaxStep = 0.25;
constexpr double kNever = std::numeric_limits<double>::infinity();
// When to ask again after the executor refused a task.
constexpr double kRetry = 0.02;
// A completion the queue dropped is found by a tick this long after the post.
constexpr double kLostCompletion = 0.25;

} // namespace

// Under the window's root, rendered, and not scrolled or clipped out of it.
bool LottieBinding::Impl::on_screen() const {
    if (host == nullptr) {
        return false;
    }
    const rhi::Rect box = host->world_bounds();
    float left = box.x;
    float top = box.y;
    float right = box.x + box.width;
    float bottom = box.y + box.height;
    const Node* top_node = host;
    for (const Node* node = host; node != nullptr; node = node->parent()) {
        if (!node->visible() || !node->rendered() ||
            (node->parent() != nullptr && node->parent()->parked())) {
            return false;
        }
        top_node = node;
        if (node == host ||
            (node->parent() != nullptr && !node->scrollable_x() && !node->scrollable_y())) {
            continue;
        }
        const rhi::Rect clip = node->world_bounds();
        left = std::max(left, clip.x);
        top = std::max(top, clip.y);
        right = std::min(right, clip.x + clip.width);
        bottom = std::min(bottom, clip.y + clip.height);
    }
    const bool under_root =
        content.root == nullptr || top_node == content.root(content.context);
    return under_root && right > left && bottom > top;
}

void LottieBinding::Impl::tick(double now_s) {
    if (!attached) {
        return;
    }
    const double since = now_s - last_now_s;
    last_now_s = now_s;
    if (load_due && host != nullptr) {
        load();
    }
    harvest();
    if (loaded) {
        const bool reduced =
            content.reduced_motion != nullptr && content.reduced_motion(content.context);
        playback.set_reduced_motion(reduced);
        const bool visible = on_screen();
        if (visible && counting && since > 0.0) {
            const double limit = std::max(kMaxStep, playback.seconds_to_next_frame() + 0.05);
            report_complete = playback.advance(std::min(since, limit)) || report_complete;
        }
        counting = visible && playback.running();
    }
    request();
    deliver();
    arm(now_s);
}

void LottieBinding::Impl::deliver() {
    const auto call = [this](LottieEventKind kind) {
        const Route route = routes[static_cast<std::size_t>(kind)];
        if (route.handler != nullptr) {
            route.handler(route.context);
        }
    };
    if (std::exchange(report_error, false)) {
        call(LottieEventKind::Error);
    }
    if (std::exchange(report_complete, false)) {
        call(LottieEventKind::Complete);
    }
}

void LottieBinding::Impl::arm(double now_s) const {
    double at = kNever;
    if (report_error || report_complete || (load_due && host != nullptr)) {
        at = now_s;
    } else if (counting) {
        at = now_s + playback.seconds_to_next_frame();
    }
    if (retry) {
        at = std::min(at, now_s + kRetry);
    } else if (job != nullptr && job->pending != LottieJob::Task::None) {
        at = std::min(at, now_s + kLostCompletion);
    }
    wake(at);
}

} // namespace tessera::ui::lottie
