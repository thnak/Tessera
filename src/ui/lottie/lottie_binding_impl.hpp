// SPDX-License-Identifier: MIT
//
// The state of a `LottieBinding`, shared by the files that implement it: the element
// (lottie_binding.cpp), the content the worker prepares (lottie_content.cpp) and the clock
// (lottie_tick.cpp).

#pragma once

#include "lottie_job.hpp"
#include "lottie_raster.hpp"
#include "tessera/rendering/path/lottie_animation.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/behavior/content_host.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/lottie/lottie_binding.hpp"
#include "tessera/ui/lottie/lottie_playback.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace tessera::runtime {
class IoTaskExecutor;
} // namespace tessera::runtime

namespace tessera::ui::lottie {

namespace path = rendering::path;
namespace rhi = rendering::rhi;

struct LottieBinding::Impl final : paint::NodePaintHook, LottieJobOwner {
    // The first child of the element. It dies with the scene around it, which is how the binding
    // learns that a removed branch took its node.
    class Sentinel final : public Node {
    public:
        Sentinel(NodeId id, Impl& impl)
            : Node(id),
              impl_(&impl) {}
        ~Sentinel() override {
            if (impl_ != nullptr) {
                impl_->sentinel = nullptr;
                impl_->host = nullptr;
            }
        }
        void forget() noexcept {
            impl_ = nullptr;
        }

    private:
        Impl* impl_;
    };

    struct Route {
        Handler handler = nullptr;
        void* context = nullptr;
    };

    Node* host = nullptr;
    Sentinel* sentinel = nullptr;
    behavior::Services services;
    behavior::ContentHost content;
    bool attached = false;

    std::string src;
    std::string marker;
    std::optional<bool> playing;
    bool default_playing = false;
    bool loop = false;
    double speed = 1.0;
    std::optional<double> segment_start;
    std::optional<double> segment_end;
    path::LottieFit fit = path::LottieFit::contain;

    std::array<Route, 2> routes{};
    std::shared_ptr<LottieJob> job; // the document, being decoded or decoded
    bool loaded = false;
    bool retry = false; // the executor refused the last task
    LottiePlayback playback;
    std::optional<path::LottieError> failure;
    bool load_due = false;
    bool report_error = false;
    bool report_complete = false;

    double last_now_s = 0.0;
    bool counting = false; // the previous tick ran the clock, so this one may add the time since

    mutable LottieRaster raster;
    // The raster size paint last saw, in pixels; zero before the first paint.
    mutable std::uint32_t want_width = 0;
    mutable std::uint32_t want_height = 0;

    ~Impl() override {
        detach();
        forget_node();
    }

    void forget_node() noexcept {
        if (sentinel != nullptr) {
            std::exchange(sentinel, nullptr)->forget();
        }
        host = nullptr;
    }

    void mark_dirty() {
        if (host != nullptr) {
            host->mark_dirty(Dirty::Paint | Dirty::Render);
        }
    }

    void wake(double at_s) const {
        if (attached) {
            services.deadline.request_deadline(this, at_s);
        }
    }

    // A prop changed outside a tick: ask for one.
    void changed() const {
        wake(last_now_s);
    }

    void attach(const behavior::Services& host_services) {
        detach();
        services = host_services;
        content = services.content != nullptr ? *services.content : behavior::ContentHost{};
        attached = true;
        last_now_s = services.now_s;
        counting = false;
        load_due = true;
        if (content.add_paint_hook != nullptr) {
            (void)content.add_paint_hook(content.context, *this);
        }
        changed();
    }

    void detach() {
        if (!attached) {
            return;
        }
        wake(std::numeric_limits<double>::infinity());
        if (content.remove_paint_hook != nullptr) {
            content.remove_paint_hook(content.context, *this);
        }
        attached = false;
        services = {};
        content = {};
        drop_job();
        mark_dirty();
    }

    void on_device_lost() override {
        raster.drop_texture();
    }

    // A task still queued does nothing; one running finishes into a job nobody reads.
    void drop_job() noexcept;
    void fail(path::LottieError error);
    void apply_range();
    [[nodiscard]] runtime::IoTaskExecutor* executor() const;
    void load();
    void post(LottieJob::Task task);
    // Takes over what the task in flight produced, if it is done.
    void harvest();
    // Loads a refused document again, or asks for the frame playback is on if it is not drawn.
    void request();
    void job_finished() override;
    // Under the window's root, rendered, and not scrolled or clipped out of it.
    [[nodiscard]] bool on_screen() const;
    void tick(double now_s);
    void deliver();
    void arm(double now_s) const;
    void paint_node_content(const Node& node, const rhi::Rect& border_box, float opacity,
                                                paint::PaintSink& sink) const override;
};

} // namespace tessera::ui::lottie
