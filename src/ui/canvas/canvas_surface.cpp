// SPDX-License-Identifier: MIT

#include "tessera/ui/canvas/canvas_host.hpp"
#include "tessera/ui/canvas/canvas_surface.hpp"

namespace tessera::ui::canvas {

CanvasSurface::~CanvasSurface() {
    detach();
}

void CanvasSurface::draw(paint::PaintSink& sink, const CanvasDrawContext& context) const {
    if (draw_ != nullptr) {
        draw_(sink, context);
    }
}

bool CanvasSurface::advance(double) {
    return false;
}

void CanvasSurface::on_pointer(const CanvasPointerEvent& event) {
    if (pointer_handler_ != nullptr) {
        pointer_handler_(*this, event);
    }
}

void CanvasSurface::invalidate() noexcept {
    if (host_ == nullptr || node_ == nullptr || painting_) {
        return; // unattached, or mid-paint: the recording emission is this frame already
    }
    host_->damage_surface(*this);
}

bool CanvasSurface::attach(CanvasHost& host, Node& node, float opacity) {
    return host.register_surface(*this, node, opacity);
}

void CanvasSurface::detach() noexcept {
    if (host_ != nullptr) {
        host_->detach_surface(*this);
    }
}

} // namespace tessera::ui::canvas
