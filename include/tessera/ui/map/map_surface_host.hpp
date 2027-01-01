// SPDX-License-Identifier: MIT
//
// The surface host of the Map component (docs/design/map-component.md section 13): it puts a
// MapView into the empty box the TSX `Map` frame reserves. It uploads the composed image to a
// texture, draws it in the node's paint slot, routes pointer drag, wheel and keys to the view, and
// publishes the view's accessibility text on the node. Register it once with
// AppHost::add_tick_host and AppHost::add_node_paint_hook (or the FramePipeline equivalents).
//
// The view is resized to the node's box, so CSS decides the map's size. A settled map renders and
// damages nothing. attach() keeps `root`, which must outlive the host: when the node is destroyed
// and built again (route change) the host re-binds to the new node with the same element id, and
// is dormant meanwhile. Keep the view and the device alive while attached; detach every view (or
// destroy the host) before the tree dies.

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/frame/tick_host.hpp"
#include "tessera/ui/map/map_view.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/event.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::map {

struct MapHostTick {
    std::size_t rendered = 0; // maps whose texture was written
    std::size_t rebound = 0;  // maps re-bound to a rebuilt node
    std::size_t animating = 0;
};

class MapSurfaceHost final : public paint::NodePaintHook, public frame::TickHost {
public:
    explicit MapSurfaceHost(rendering::rhi::Device& device)
        : device_(&device) {}
    MapSurfaceHost(const MapSurfaceHost&) = delete;
    MapSurfaceHost& operator=(const MapSurfaceHost&) = delete;
    ~MapSurfaceHost() override;

    // Finds the node with element id `element_id` under `root` and shows `view` in it. False when
    // there is no such node, or the node or view is already attached.
    bool attach(Node& root, std::string_view element_id, MapView& view);
    void detach(const MapView& view);
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }

    // Advances zoom tweens, asks for tiles, renders what changed and marks those boxes dirty.
    MapHostTick tick(double dt_seconds);

    // True while a zoom tween runs or a view still has a picture to draw.
    [[nodiscard]] bool animating() const noexcept;

    void set_reduced_motion(bool enabled) override;
    [[nodiscard]] bool advance(double dt_seconds) override;
    void paint_node_content(const Node& node, const rendering::rhi::Rect& border_box, float opacity,
                            paint::PaintSink& sink) const override;
    void on_device_lost() override;

    // A replacement or recovered device: textures are rebuilt on the next tick.
    void set_device(rendering::rhi::Device& device);

private:
    struct Entry {
        Node* root = nullptr;
        Node* node = nullptr; // null while dormant
        std::uint32_t serial = 0;
        std::string element_id;
        MapView* view = nullptr;
        MapImage image;
        std::unique_ptr<rendering::rhi::Texture> texture;
        bool stale = true; // the texture does not hold the view's picture
        // Borrowed by the node's aria pairs.
        std::string label;
        std::string value;
        std::string live;
    };

    static void on_event(void* context, const Event& event);
    void bind(Entry& entry);
    void unbind(Entry& entry) noexcept;
    // Re-validates every node pointer when the scene's shape changed; returns the re-binds.
    std::size_t sync_nodes() const;
    void publish(Entry& entry) const;

    rendering::rhi::Device* device_;
    // unique_ptr: the node bindings hold each entry's address.
    mutable std::vector<std::unique_ptr<Entry>> entries_;
    mutable std::uint64_t epoch_ = 0;
};

} // namespace tessera::ui::map
