// SPDX-License-Identifier: MIT

#include "tessera/appfw/host_override_banner.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <memory>
#include <utility>

namespace tessera::appfw {
namespace {

// Offset inside the overlay host's private id range, apart from the other framework panels.
constexpr ui::NodeId kFirstLineId = ui::OverlayHost::kFirstNodeId + (ui::NodeId{1} << 41);

void fill(ui::Node& content, const std::vector<std::string>& lines) {
    while (!content.children().empty()) {
        static_cast<void>(content.remove_child(*content.children().front()));
    }
    for (std::size_t index = 0; index < lines.size(); ++index) {
        ui::Node& text =
            content.add_child(std::make_unique<ui::Node>(kFirstLineId + ui::NodeId{index}));
        text.set_element_kind("Text");
        text.set_class_name("tessera-host-override-line");
        // Inline, so the banner is visible whatever the application's stylesheet says.
        static_cast<void>(text.set_inline_style_text("background-color", "#b00020"));
        static_cast<void>(text.set_inline_style_text("color", "#ffffff"));
        static_cast<void>(text.set_inline_style_text("padding", "4px 8px"));
        ui::PaintData paint;
        paint.text = lines[index];
        text.set_paint_data(std::move(paint));
    }
}

} // namespace

std::vector<std::string> host_override_lines(const std::vector<ActiveOverride>& active) {
    std::vector<std::string> lines;
    lines.reserve(active.size());
    for (const ActiveOverride& entry : active) {
        lines.push_back("TEST OVERRIDE " + entry.from + " -> " + entry.to +
                        (entry.auth_attached ? " (auth attached)" : " (no auth)"));
    }
    return lines;
}

HostOverrideBanner::HostOverrideBanner(ui::OverlayHost& overlays, HostOverrideService& service)
    : overlays_(&overlays),
      service_(&service) {
    subscription_ = service.active_changed().subscribe(
        [](void* context, const std::uint64_t&) {
            static_cast<HostOverrideBanner*>(context)->show();
        },
        this);
    show();
}

HostOverrideBanner::~HostOverrideBanner() {
    if (handle_) {
        static_cast<void>(overlays_->close(handle_));
    }
}

void HostOverrideBanner::show() {
    std::vector<std::string> lines = host_override_lines(service_->active());
    if (lines.empty()) {
        return;
    }
    if (handle_) {
        if (ui::Node* content = overlays_->content(handle_)) {
            fill(*content, lines);
            return;
        }
        static_cast<void>(overlays_->close(handle_)); // not mounted yet: replace it
    }
    ui::OverlaySpec spec;
    spec.id = std::string(kElementId);
    spec.layer = ui::OverlayLayer::Toast;
    spec.priority = 1'000'000; // above every application toast
    spec.persistent = true;
    spec.dismiss_on_escape = false;
    spec.dismiss_on_outside = false;
    spec.mount = [lines = std::move(lines)](ui::Node& content) { fill(content, lines); };
    handle_ = overlays_->open(std::move(spec));
}

} // namespace tessera::appfw
