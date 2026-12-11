// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/remote_image.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui {
struct PaintData;
} // namespace tessera::ui

// The node side of a network `Image` (#1300): `RemoteImageBinding` holds one lease per URL the node
// has asked for, turns a source change into a paint mark on its node, and releases everything when
// the node leaves. Generated code creates it through `bind_remote_image` (a literal `https://`
// `src`) or `apply_image_src` (a dynamic `src`), so app code never names it.
namespace tessera::ui::paint {

class RemoteImageBinding final : public RemoteImageHandle, public RemoteImageWaiter {
public:
    // One per node and source list: the payload's `src` plus at most `kMaxImageSources`
    // candidates, which is the bound on leases (a URL beyond it is refused, never queued).
    static constexpr std::size_t kMaxLeases = 9;

    // `node` is the node whose payload holds this binding (marked Paint dirty when a lease
    // changes). A non-null `source` is borrowed and must outlive the binding. A null `source` is
    // the ambient one: `RemoteImageSource::current()` at the first fetch, used only while it is
    // still current. That is what generated code asks for, so the app host's loader (installed by
    // the window device, which may be destroyed before the scene) can never be called after it is
    // gone: its leases are simply dropped.
    RemoteImageBinding(Node* node, RemoteImageSource* source) noexcept;
    ~RemoteImageBinding() override;

    RemoteImageBinding(const RemoteImageBinding&) = delete;
    RemoteImageBinding& operator=(const RemoteImageBinding&) = delete;

    [[nodiscard]] RemoteImageView resolve(std::string_view url) override;
    void detach() noexcept override;
    void on_remote_image_changed() override;

    // Drops every lease except the one for `keep` (a dynamic `src` changed: the old URL's fetch is
    // cancelled when nobody else wants it).
    void retain_only(std::string_view keep) noexcept override;

    [[nodiscard]] std::size_t lease_count() const noexcept {
        return leases_.size();
    }
    [[nodiscard]] bool detached() const noexcept {
        return detached_;
    }
    [[nodiscard]] RemoteImageSource* source() const noexcept {
        return source_;
    }
    [[nodiscard]] bool ambient() const noexcept {
        return ambient_;
    }

private:
    struct Lease {
        std::string url;
        std::uint64_t id = 0;
    };

    Node* node_ = nullptr;
    // The source to call now, or null: an ambient binding adopts `current()` on first use and
    // drops its leases (without calling anyone) once that source is no longer current.
    [[nodiscard]] RemoteImageSource* active() noexcept;

    RemoteImageSource* source_ = nullptr;
    std::vector<Lease> leases_;
    bool ambient_ = false;
    bool detached_ = false;
};

// Gives `data` (an Image payload) a binding to `node` when it has none, and starts the fetch of an
// `https://` `asset` now unless the payload is `lazy`. Called by generated code while the node is
// built; a no-op for a payload whose sources are all assets. A null `source` (the default) binds
// to the ambient source (see `RemoteImageBinding`): with none installed yet, the fetch starts at
// the first paint instead.
void bind_remote_image(PaintData& data, Node* node, RemoteImageSource* source = nullptr);

// A dynamic `src` (#1300 decision 4): validates `src` with the scheme rule at run time and stores
// it as the node's single source. `src` must outlive the payload (generated code passes its own
// member string). An `https://` value gets a binding (eager fetch unless `lazy`), an asset name is
// looked up in the bundle, a rejected scheme fails at paint time and reports `onError`. Leases for
// the previous URL are released. A node without an Image payload is left alone.
void apply_image_src(Node& node, std::string_view src, RemoteImageSource* source = nullptr);

} // namespace tessera::ui::paint
