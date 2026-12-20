// SPDX-License-Identifier: MIT
//
// The add-on custom element of the shader golden (issue #1137): a full-NDC quad drawn with the
// manifest-resolved add-on shader. The generated registry resolves `elements.json`'s
// `pipeline.shader` (`acme.uvgradient`) into `ElementManifest::shader_pipeline`, so `on_attach`
// builds the pipeline through the ordinary `rhi::PipelineDesc`/`Device::create_pipeline` path -
// the same convention every other pipeline uses - and the vertex buffer matches the manifest's
// packed layout (position float2 at 0, uv float2 at 8, stride 16).

#include "tessera/element/custom_element.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <array>
#include <cstdint>
#include <exception>
#include <expected>
#include <memory>
#include <string>

namespace acme {
namespace {

namespace rhi = tessera::rendering::rhi;

struct Vertex {
    float x;
    float y;
    float u;
    float v;
};

// Two triangles covering the whole target in NDC.
constexpr std::array<Vertex, 6> kQuad = {{
    {-1.0F, -1.0F, 0.0F, 0.0F},
    {1.0F, -1.0F, 1.0F, 0.0F},
    {-1.0F, 1.0F, 0.0F, 1.0F},
    {-1.0F, 1.0F, 0.0F, 1.0F},
    {1.0F, -1.0F, 1.0F, 0.0F},
    {1.0F, 1.0F, 1.0F, 1.0F},
}};

tessera::ui::boundary::Error failure(const char* what, const std::string& detail) {
    tessera::ui::boundary::Error error;
    error.code = "TESSERA_ELEMENT_ATTACH";
    error.message = std::string(what) + ": " + detail;
    error.kind = tessera::ui::boundary::ErrorClass::Recoverable;
    return error;
}

} // namespace

class UVQuad final : public tessera::element::CustomElement {
public:
    std::expected<void, tessera::ui::boundary::Error>
    on_attach(tessera::element::CustomElementContext& context) override {
        rhi::Device* device = context.device();
        if (device == nullptr) {
            return {}; // CPU-only host: nothing to create, nothing to draw
        }
        try {
            // The manifest-resolved descriptor: shader id, add-on SPIR-V words and the layout
            // the compiler packed from the shader manifest.
            pipeline_ = device->create_pipeline(tessera::element::pipeline_desc(*manifest()));
            vertices_ =
                device->create_buffer({kQuad.size() * sizeof(Vertex), rhi::BufferUsage::Vertex});
            vertices_->write(kQuad.data(), kQuad.size() * sizeof(Vertex));
        } catch (const std::exception& error) {
            pipeline_.reset();
            vertices_.reset();
            return std::unexpected(failure("UVQuad attach", error.what()));
        }
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_update(const tessera::element::CustomElementUpdate&) override {
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error> on_resize(rhi::Extent2D) override {
        return {};
    }

    tessera::element::EventResult on_event(const tessera::element::ElementEvent&,
                                           tessera::element::CustomEventDispatch&) override {
        return tessera::element::EventResult::Ignored;
    }

    void on_detach() override {
        pipeline_.reset();
        vertices_.reset();
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_render(tessera::element::CustomElementRenderContext& context) override {
        rhi::CommandList* commands = context.commands();
        if (commands == nullptr || pipeline_ == nullptr || vertices_ == nullptr) {
            return {};
        }
        const rhi::Extent2D pixels = context.pixel_size();
        commands->bind_pipeline(*pipeline_);
        commands->set_viewport(rhi::Viewport{0.0F, 0.0F, static_cast<float>(pixels.width),
                                             static_cast<float>(pixels.height), 0.0F, 1.0F});
        commands->set_scissor(rhi::Scissor{0, 0, pixels.width, pixels.height});
        commands->bind_vertex_buffer(*vertices_);
        commands->draw(static_cast<std::uint32_t>(kQuad.size()));
        return {};
    }

private:
    std::unique_ptr<rhi::Pipeline> pipeline_;
    std::unique_ptr<rhi::Buffer> vertices_;
};

} // namespace acme
