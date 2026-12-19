// SPDX-License-Identifier: MIT
//
// The custom element contributed by acme.conformance: `ui/elements.json` declares its id, props,
// events, input, focus and semantics; this header is the native implementation the application
// compiles (ADR-028, ADR-082 slice 7).

#pragma once

#include "tessera/element/custom_element.hpp"
#include "tessera/element/event.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/snapshot.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/boundary/error.hpp"

#include <expected>
#include <memory>
#include <string>

namespace acme {

class ConformanceGauge final : public tessera::element::CustomElement {
public:
    std::expected<void, tessera::ui::boundary::Error>
    on_attach(tessera::element::CustomElementContext& context) override;

    std::expected<void, tessera::ui::boundary::Error>
    on_update(const tessera::element::CustomElementUpdate& update) override;

    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D pixel_size) override;

    tessera::element::EventResult
    on_event(const tessera::element::ElementEvent& event,
             tessera::element::CustomEventDispatch& dispatch) override;

    std::expected<void, tessera::ui::boundary::Error>
    on_render(tessera::element::CustomElementRenderContext& context) override;

    void on_detach() override;
    void on_semantics(tessera::element::SemanticsBuilder& builder) override;
    [[nodiscard]] tessera::element::CustomElementSnapshot snapshot() const override;

private:
    double value_ = 0.0;
    std::string label_;
};

// The runtime manifest matching `ui/elements.json` and the compile-time registry entry.
[[nodiscard]] tessera::element::ElementManifest conformance_gauge_manifest();
[[nodiscard]] std::unique_ptr<tessera::element::CustomElement> make_conformance_gauge();

} // namespace acme
