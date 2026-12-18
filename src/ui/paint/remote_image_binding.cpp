// SPDX-License-Identifier: MIT

#include "tessera/ui/dirty.hpp"
#include "tessera/ui/paint/image_src.hpp"
#include "tessera/ui/paint/remote_image_binding.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <memory>
#include <optional>
#include <utility>

namespace tessera::ui::paint {
namespace {

// One source per UI thread: the composition root installs it, a generated Image binds to it.
thread_local RemoteImageSource* g_current_source = nullptr;

} // namespace

RemoteImageSource* RemoteImageSource::current() noexcept {
    return g_current_source;
}

RemoteImageSource* RemoteImageSource::install_current(RemoteImageSource* source) noexcept {
    RemoteImageSource* previous = g_current_source;
    g_current_source = source;
    return previous;
}

RemoteImageBinding::RemoteImageBinding(Node* node, RemoteImageSource* source) noexcept
    : node_(node),
      source_(source),
      ambient_(source == nullptr) {}

RemoteImageSource* RemoteImageBinding::active() noexcept {
    if (!ambient_) {
        return source_;
    }
    RemoteImageSource* now = RemoteImageSource::current();
    if (source_ == nullptr) {
        source_ = now;
        return now;
    }
    if (now != source_) {
        // The ambient source went away (the window device that installed it was destroyed): its
        // leases died with it, so they are forgotten, never released into a freed object.
        leases_.clear();
        source_ = now;
    }
    return source_;
}

RemoteImageBinding::~RemoteImageBinding() {
    detach();
}

RemoteImageView RemoteImageBinding::resolve(std::string_view url) {
    if (detached_) {
        return {};
    }
    if (classify_image_src(url) != ImageSrcKind::network) {
        return RemoteImageView{RemoteImageState::failed, RemoteImageFailure::rejected, {}, 0};
    }
    RemoteImageSource* source = active();
    if (source == nullptr) {
        return RemoteImageView{RemoteImageState::failed, RemoteImageFailure::no_source, {}, 0};
    }
    for (const Lease& lease : leases_) {
        if (lease.url == url) {
            return source->view(lease.id);
        }
    }
    if (leases_.size() >= kMaxLeases) {
        return RemoteImageView{RemoteImageState::failed, RemoteImageFailure::refused, {}, 0};
    }
    const std::uint64_t id = source->acquire(url, this);
    if (id == 0) {
        return RemoteImageView{RemoteImageState::failed, RemoteImageFailure::rejected, {}, 0};
    }
    std::string copied;
    copied.assign(url);
    leases_.push_back(Lease{std::move(copied), id});
    return source->view(id);
}

void RemoteImageBinding::detach() noexcept {
    if (RemoteImageSource* source = active(); source != nullptr) {
        for (const Lease& lease : leases_) {
            source->release(lease.id);
        }
    }
    leases_.clear();
    node_ = nullptr;
    detached_ = true;
}

void RemoteImageBinding::retain_only(std::string_view keep) noexcept {
    RemoteImageSource* source = active();
    std::size_t kept = 0;
    for (std::size_t index = 0; index < leases_.size(); ++index) {
        if (leases_[index].url == keep) {
            if (kept != index) {
                leases_[kept] = std::move(leases_[index]);
            }
            ++kept;
        } else if (source != nullptr) {
            source->release(leases_[index].id);
        }
    }
    leases_.resize(kept);
}

void RemoteImageBinding::on_remote_image_changed() {
    // Runs from the completion drain. Paint (not Layout): an Image's box is its style's; the bytes
    // only change what is drawn inside it, and the mark is what wakes a render-on-demand host.
    if (node_ != nullptr) {
        node_->mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

void bind_remote_image(PaintData& data, Node* node, RemoteImageSource* source) {
    if (data.kind != PaintKind::Image) {
        return;
    }
    PaintImageStyle& image = data.image_mut();
    PaintImageExtras& extras = image.extras_mut();
    if (!extras.remote) {
        extras.remote = std::make_shared<RemoteImageBinding>(node, source);
    }
    if (!extras.lazy && classify_image_src(image.asset) == ImageSrcKind::network) {
        (void)extras.remote->resolve(image.asset);
    }
}

void apply_image_src(Node& node, std::string_view src, RemoteImageSource* source) {
    const std::optional<PaintData>& current = node.paint_data();
    if (!current.has_value() || current->kind != PaintKind::Image) {
        return;
    }
    PaintData next = *current;
    PaintImageStyle& image = next.image_mut();
    image.asset = src;
    if (image.remote() != nullptr) {
        // The binding is the node's for its whole life; only the URL it holds changes.
        image.remote()->retain_only(src);
    }
    if (classify_image_src(src) == ImageSrcKind::network) {
        bind_remote_image(next, &node, source);
    }
    node.set_paint_data(std::move(next));
    // The payload borrows `src`; a caller that rewrote its string in place (same address, new
    // bytes) would compare equal, so the paint mark is explicit.
    node.mark_dirty(Dirty::Paint | Dirty::Render);
}

} // namespace tessera::ui::paint
