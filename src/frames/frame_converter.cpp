// SPDX-License-Identifier: MIT

#include "convert_plan.hpp"
#include "tessera/frames/frame_converter.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"

#include <algorithm>
#include <span>
#include <vector>

#ifdef TESSERA_FRAMES_HAS_KERNEL
namespace {
alignas(4) const std::uint32_t kConvertSpv[] =
#include "frame_convert_comp_spv.h"
    ;
} // namespace
#endif

namespace tessera::frames {

namespace rhi = tessera::rendering::rhi;
namespace fg = tessera::rendering::frame_graph;

struct FrameConverter::Core {
    // A pipeline owns one descriptor set, so each band has its own to stay bound in one list.
    struct BandWork {
        std::unique_ptr<rhi::ComputePipeline> pipeline;
        std::unique_ptr<rhi::Buffer> input;
    };

    rhi::Device* device = nullptr;
    std::size_t max_band_bytes = 0;
    ImageDesc desc;
    DisplaySettings settings;
    detail::ConvertPlan plan;
    bool ready = false;
    std::vector<BandWork> bands;
    std::unique_ptr<rhi::Buffer> output;
    std::unique_ptr<rhi::Buffer> lut;
    const DisplayLut* lut_written = nullptr;
    rhi::Texture* graph_destination = nullptr;
    ConvertStats stats;

    [[nodiscard]] bool same_shape(const ImageDesc& other) const noexcept {
        return desc.width == other.width && desc.height == other.height &&
               desc.format == other.format && desc.row_bytes() == other.row_bytes();
    }
};

FrameConverter::FrameConverter(rhi::Device& device, std::size_t max_band_bytes)
    : core_(std::make_unique<Core>()) {
    core_->device = &device;
    core_->max_band_bytes = std::min(max_band_bytes, kMaxStorageBinding);
}

FrameConverter::~FrameConverter() = default;

std::size_t FrameConverter::planned_bytes(const ImageDesc& desc) const noexcept {
    const detail::ConvertPlan plan = detail::plan_conversion(desc, core_->max_band_bytes);
    return plan.band_count == 0 ? 0 : plan.total_bytes(desc);
}

std::size_t FrameConverter::device_bytes() const noexcept {
    std::size_t bytes = core_->output != nullptr ? core_->output->size() : 0U;
    bytes += core_->lut != nullptr ? core_->lut->size() : 0U;
    for (const Core::BandWork& band : core_->bands) {
        bytes += band.input != nullptr ? band.input->size() : 0U;
    }
    return bytes;
}

ConvertSupport FrameConverter::prepare(const ImageDesc& desc, const DisplaySettings& settings) {
    Core& core = *core_;
    core.ready = false;
    const ConvertSupport support =
        conversion_support(*core.device, desc, settings, core.max_band_bytes);
    if (support != ConvertSupport::Supported) {
        return support;
    }
#ifdef TESSERA_FRAMES_HAS_KERNEL
    core.plan = detail::plan_conversion(desc, core.max_band_bytes);
    core.bands.resize(core.plan.band_count);
    for (std::uint32_t index = 0; index < core.plan.band_count; ++index) {
        Core::BandWork& band = core.bands[index];
        if (band.pipeline == nullptr) {
            rhi::ComputePipelineDesc pipeline;
            pipeline.spirv = kConvertSpv;
            pipeline.spirv_size = sizeof(kConvertSpv);
            pipeline.storage_buffer_count = 3;
            pipeline.push_constant_size = sizeof(detail::ConvertPush);
            band.pipeline = core.device->create_compute_pipeline(pipeline);
        }
        const std::size_t bytes = core.plan.input_bytes(core.plan.band(desc, index));
        if (band.input == nullptr || band.input->size() != bytes) {
            band.input = core.device->create_buffer({bytes, rhi::BufferUsage::Storage});
        }
    }
    const std::size_t out_bytes = core.plan.output_bytes(desc);
    if (core.output == nullptr || core.output->size() != out_bytes) {
        rhi::BufferDesc output{out_bytes, rhi::BufferUsage::Storage};
        output.gpu_read_write = true;
        core.output = core.device->create_buffer(output);
    }
    if (core.lut == nullptr) {
        core.lut = core.device->create_buffer({sizeof(DisplayLut), rhi::BufferUsage::Storage});
    }
    if (settings.lut != nullptr && settings.lut.get() != core.lut_written) {
        core.lut->write(settings.lut->data(), sizeof(DisplayLut));
        core.lut_written = settings.lut.get();
    }
#endif
    core.desc = desc;
    core.settings = settings; // keeps the table alive, so its address stays the written one
    core.ready = true;
    return ConvertSupport::Supported;
}

bool FrameConverter::write(const ImageHandle& frame) {
    Core& core = *core_;
    if (!core.ready || !frame || !core.same_shape(frame.desc())) {
        return false;
    }
    const ImageDesc& desc = frame.desc();
    const std::uint8_t* const source = frame.pixels().data();
    const std::size_t row_bytes = desc.row_bytes();
    for (std::uint32_t index = 0; index < core.plan.band_count; ++index) {
        const detail::Band band = core.plan.band(desc, index);
        rhi::Buffer& input = *core.bands[index].input;
        const auto copy = [&](std::size_t first, std::size_t rows, std::size_t at) {
            if (rows == 0) {
                return;
            }
            if (desc.pitch() == core.plan.in_pitch) {
                input.write(source + first * desc.pitch(), (rows - 1U) * desc.pitch() + row_bytes,
                            at);
            } else {
                for (std::size_t row = 0; row < rows; ++row) {
                    input.write(source + (first + row) * desc.pitch(), row_bytes,
                                at + row * core.plan.in_pitch);
                }
            }
            core.stats.cpu_bytes_copied += rows * row_bytes;
        };
        copy(band.in_first_row, band.in_rows, 0);
        copy(std::size_t{desc.height} + band.chroma_first_row, band.chroma_rows,
             core.plan.in_pitch * band.in_rows);
    }
    core.desc = desc; // levels, pattern and colour may change from frame to frame
    return true;
}

void FrameConverter::record(rhi::CommandList& commands, rhi::Texture& destination) {
    Core& core = *core_;
    if (!core.ready || destination.format() != rhi::TextureFormat::R8G8B8A8Unorm ||
        destination.extent().width != core.desc.width ||
        destination.extent().height != core.desc.height) {
        return;
    }
    for (std::uint32_t index = 0; index < core.plan.band_count; ++index) {
        const detail::Band band = core.plan.band(core.desc, index);
        Core::BandWork& work = core.bands[index];
        // The band before has been copied out of the shared output buffer.
        rhi::ResourceStateTransition reuse;
        reuse.buffer = core.output.get();
        reuse.before = rhi::ResourceState::TransferSrc;
        reuse.after = rhi::ResourceState::StorageWrite;
        commands.transition_resources(std::span{&reuse, 1});
        commands.bind_compute_pipeline(*work.pipeline);
        commands.bind_compute_buffer(0, *work.input);
        commands.bind_compute_buffer(1, *core.output);
        commands.bind_compute_buffer(2, *core.lut);
        const detail::ConvertPush push =
            detail::make_push(core.desc, core.settings, core.plan, band);
        commands.compute_push_constants(&push, sizeof(push));
        commands.dispatch((core.desc.width + 7U) / 8U, (band.rows + 7U) / 8U, 1);
        rhi::BufferTextureCopy copy;
        copy.region = {0, band.first_row, core.desc.width, band.rows};
        copy.buffer_row_pitch = core.plan.out_pitch;
        commands.copy_buffer_to_texture(*core.output, destination, copy);
        ++core.stats.dispatches;
    }
    ++core.stats.frames;
}

std::expected<fg::PassId, fg::FrameGraphError> FrameConverter::add_pass(fg::FrameGraph& graph,
                                                                        fg::ResourceId resource,
                                                                        rhi::Texture& destination) {
    core_->graph_destination = &destination;
    // The copy moves the texture to the transfer layout and back itself, so to the graph the pass
    // writes it in the state it is sampled in.
    const fg::ResourceAccess write{resource, fg::ResourceState::ShaderRead};
    fg::PassDesc pass;
    pass.kind = fg::PassKind::Compute;
    pass.name = "frame_convert";
    pass.self_managed = true;
    pass.writes = std::span{&write, 1};
    pass.record = [](void* user, const fg::FrameGraphPassContext& context) {
        auto& self = *static_cast<FrameConverter*>(user);
        self.record(*context.commands, *self.core_->graph_destination);
    };
    pass.user = this;
    return graph.add_pass(pass);
}

ConvertStats FrameConverter::stats() const noexcept {
    return core_->stats;
}

} // namespace tessera::frames
