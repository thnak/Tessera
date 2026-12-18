// SPDX-License-Identifier: MIT

#include "acme/conformance_gauge.hpp"
#include "tessera/element/property_value.hpp"
#include "tessera/ui/key_code.hpp"

#include <string>

namespace acme {
namespace {

namespace element = tessera::element;
namespace ui = tessera::ui;

std::string percent_text(double value) {
    return std::to_string(static_cast<int>(value * 100.0 + 0.5)) + "%";
}

} // namespace

std::expected<void, ui::boundary::Error>
ConformanceGauge::on_attach(element::CustomElementContext&) {
    return {};
}

std::expected<void, ui::boundary::Error>
ConformanceGauge::on_update(const element::CustomElementUpdate& update) {
    value_ = update.props != nullptr ? update.props->get_float("value") : 0.0;
    label_ = update.props != nullptr ? update.props->get_string("label") : std::string();
    return {};
}

std::expected<void, ui::boundary::Error>
ConformanceGauge::on_resize(tessera::rendering::rhi::Extent2D) {
    return {};
}

element::EventResult ConformanceGauge::on_event(const element::ElementEvent& event,
                                                element::CustomEventDispatch& dispatch) {
    const ui::InputEvent& input = event.event;
    const bool activate = (input.type == ui::InputEventType::PointerUp) ||
                          (input.type == ui::InputEventType::KeyDown &&
                           (input.key == ui::key::kEnter || input.key == ui::key::kSpace));
    if (!activate) {
        return element::EventResult::Ignored;
    }
    dispatch.emit("select", {element::PropertyValue::floating(value_)});
    return element::EventResult::Handled;
}

std::expected<void, ui::boundary::Error>
ConformanceGauge::on_render(element::CustomElementRenderContext&) {
    return {};
}

void ConformanceGauge::on_detach() {
    value_ = 0.0;
    label_.clear();
}

void ConformanceGauge::on_semantics(element::SemanticsBuilder& builder) {
    element::CustomElement::on_semantics(builder);
    builder.value = percent_text(value_);
    if (!label_.empty()) {
        builder.name = label_;
    }
}

element::CustomElementSnapshot ConformanceGauge::snapshot() const {
    element::CustomElementSnapshot snap = element::CustomElement::snapshot();
    snap.fields.push_back(
        {"value", "float", element::snapshot_value_text(element::PropertyValue::floating(value_))});
    snap.fields.push_back({"label", "string", label_});
    return snap;
}

element::ElementManifest conformance_gauge_manifest() {
    element::ElementManifest manifest;
    manifest.id = "acme.ConformanceGauge";
    manifest.cpp_class = "acme::ConformanceGauge";
    manifest.source = "ui/elements/ConformanceGauge.cpp";
    manifest.props = {
        {"value", element::PropType::Float, std::nullopt, 0.0, 1.0},
        {"label", element::PropType::String, element::PropertyValue::text(""), std::nullopt,
         std::nullopt},
    };
    manifest.events = {{"select", {{"value", element::PropType::Float, false}}}};
    manifest.input = {element::InputKind::Pointer, element::InputKind::Key};
    manifest.focusable = true;
    manifest.semantics = {"slider", "Conformance gauge", "",
                          "A gauge contributed by the acme.conformance add-on"};
    manifest.shaders = {"batched2d"};
    manifest.pipeline_shader = "batched2d";
    manifest.render_mode = element::RenderMode::OnDemand;
    manifest.test.unit = true;
    manifest.test.snapshot = true;
    return manifest;
}

std::unique_ptr<element::CustomElement> make_conformance_gauge() {
    return std::make_unique<ConformanceGauge>();
}

} // namespace acme
