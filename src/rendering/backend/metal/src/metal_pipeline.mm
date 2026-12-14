// SPDX-License-Identifier: MIT

// Metal pipelines (ADR-053 slice 2, docs/design/gpu/metal-backend.md section 2).
//
// A pipeline is built from MSL, not SPIR-V: `PipelineDesc::shader_id` resolves against the MSL
// table (metal_shader_registry.hpp), which is generated at build time by ADR-049's cross-compile
// path. A pipeline that names an id with no MSL fails loudly rather than drawing nothing, and a
// pipeline that supplies SPIR-V but no id is rejected the same way: Metal cannot consume SPIR-V,
// and silently ignoring the words would produce an empty pipeline.
//
// The MSL is compiled with `newLibraryWithSource:` at pipeline creation. That is not "runtime
// shader compilation in production" in the sense the rule forbids (no shader *authoring* at run
// time, no shipping GLSL): the source is a build-time artifact embedded in the binary, and the
// compile happens once per pipeline, not per frame. A metallib precompile is the follow-up that
// removes even that cost; it needs the Metal toolchain, which the build host may not have.

#include "metal_internal.hpp"

#include "tessera/rendering/metal/metal_shader_registry.hpp"

#include <stdexcept>
#include <string>

namespace tessera::rendering::metal {

MetalPipeline::MetalPipeline(id<MTLRenderPipelineState> state, std::uint32_t sample_count,
                             std::uint32_t push_constant_size,
                             std::uint32_t fragment_push_constant_index,
                             std::uint32_t fragment_storage_buffer_index, bool uses_vertex_stream,
                             std::uint32_t texture_array_size)
    : state_(state),
      texture_array_size_(texture_array_size),
      sample_count_(sample_count),
      push_constant_size_(push_constant_size),
      fragment_push_constant_index_(fragment_push_constant_index),
      fragment_storage_buffer_index_(fragment_storage_buffer_index),
      uses_vertex_stream_(uses_vertex_stream) {}

std::uint32_t MetalPipeline::sample_count() const {
    return sample_count_;
}

namespace {

// Compiles one MSL source into a library. `what` names the stage in the error, so a shader that
// fails to compile says which one.
[[nodiscard]] id<MTLLibrary> compile_library(id<MTLDevice> device, std::string_view source,
                                             const char* what) {
    NSError* error = nil;
    NSString* text = [[NSString alloc] initWithBytes:source.data()
                                              length:source.size()
                                            encoding:NSUTF8StringEncoding];
    if (text == nil) {
        throw std::runtime_error(std::string("metal: ") + what + " MSL is not valid UTF-8");
    }
    id<MTLLibrary> library = [device newLibraryWithSource:text options:nil error:&error];
    if (library == nil) {
        std::string message = std::string("metal: ") + what + " MSL failed to compile";
        if (error != nil && error.localizedDescription != nil) {
            message += ": ";
            message += error.localizedDescription.UTF8String;
        }
        throw std::runtime_error(message);
    }
    return library;
}

[[nodiscard]] MTLVertexFormat to_metal_vertex_format(rhi::VertexFormat format) {
    return static_cast<MTLVertexFormat>(vertex_format(format));
}

} // namespace

std::unique_ptr<rhi::ComputePipeline>
MetalDevice::create_compute_pipeline(const rhi::ComputePipelineDesc& desc) {
    if (desc.storage_buffer_count == 0 || desc.storage_buffer_count > rhi::kMaxComputeStorageBuffers ||
        desc.push_constant_size % 4 != 0) {
        throw std::invalid_argument(
            "metal create_compute_pipeline: storage_buffer_count must be "
            "1..kMaxComputeStorageBuffers and push_constant_size a multiple of 4");
    }
    // Metal consumes MSL, so the shader id names the kernel; SPIR-V words cannot be used here.
    if (desc.shader_id.empty()) {
        throw std::invalid_argument(
            "metal create_compute_pipeline: a shader_id is required (Metal consumes MSL)");
    }
    const MslProgram* program = find_msl_program(desc.shader_id);
    if (program == nullptr || program->compute_source.empty()) {
        throw std::runtime_error("metal create_compute_pipeline: no MSL compute program for shader id '" +
                                 std::string(desc.shader_id) +
                                 "' (configure with -DTESSERA_SHADER_CROSS=ON)");
    }
    if (desc.push_constant_size != 0 && program->compute_push_constant_index == kNoMslBuffer) {
        throw std::runtime_error("metal create_compute_pipeline: shader id '" +
                                 std::string(desc.shader_id) + "' declares no push-constant block");
    }
    if (program->compute_local_size_x == 0 || program->compute_local_size_y == 0 ||
        program->compute_local_size_z == 0) {
        throw std::runtime_error("metal create_compute_pipeline: shader id '" +
                                 std::string(desc.shader_id) + "' records no threadgroup size");
    }

    id<MTLLibrary> library = compile_library(device_, program->compute_source, "compute");
    NSString* entry = [[NSString alloc] initWithUTF8String:program->compute_entry.data()];
    id<MTLFunction> function = [library newFunctionWithName:entry];
    if (function == nil) {
        throw std::runtime_error("metal create_compute_pipeline: MSL entry point not found");
    }
    NSError* error = nil;
    id<MTLComputePipelineState> state = [device_ newComputePipelineStateWithFunction:function
                                                                               error:&error];
    if (state == nil) {
        std::string message = "metal create_compute_pipeline: the kernel failed to build";
        if (error != nil && error.localizedDescription != nil) {
            message += ": ";
            message += error.localizedDescription.UTF8String;
        }
        throw std::runtime_error(message);
    }
    const MTLSize threads = MTLSizeMake(program->compute_local_size_x, program->compute_local_size_y,
                                        program->compute_local_size_z);
    // The size is a fact of the kernel; the device may allow fewer threads for this pipeline (a
    // register-heavy kernel), and a dispatch above that limit is undefined, so refuse it here.
    if (threads.width * threads.height * threads.depth > state.maxTotalThreadsPerThreadgroup) {
        throw std::runtime_error("metal create_compute_pipeline: shader id '" +
                                 std::string(desc.shader_id) +
                                 "' needs more threads per threadgroup than this device allows");
    }
    return std::make_unique<MetalComputePipeline>(state, desc.storage_buffer_count,
                                                  desc.push_constant_size,
                                                  program->compute_push_constant_index, threads);
}

std::unique_ptr<rhi::Pipeline> MetalDevice::create_pipeline(const rhi::PipelineDesc& desc) {
    if (desc.vertex_layout.stride == 0 && desc.vertex_layout.attribute_count > 0) {
        throw std::invalid_argument(
            "metal create_pipeline: a vertex attribute layout needs a non-zero stride");
    }
    if (!rhi::is_supported_sample_count(desc.sample_count)) {
        throw std::invalid_argument("metal create_pipeline: unsupported sample count");
    }
    // Dual-source blending needs the second fragment output. The device reports whether it can
    // express it, and a request it cannot honour is refused rather than mapped to another blend
    // (RHI 1.5, docs/design/gpu/rhi.md section 4.1).
    if (needs_dual_source(desc.blend) && !supports_dual_source_blend()) {
        throw std::runtime_error(
            "metal create_pipeline: dual-source blending is not supported on this device");
    }

    // Metal consumes MSL, so the shader id is the only way to name a program. SPIR-V words are
    // accepted by the RHI but cannot be used here; a caller that supplies only SPIR-V gets a clear
    // error instead of an empty pipeline.
    if (desc.shader_id.empty()) {
        throw std::invalid_argument(
            "metal create_pipeline: a shader_id is required (Metal consumes MSL, not SPIR-V)");
    }
    const MslProgram* program = find_msl_program(desc.shader_id);
    if (program == nullptr) {
        throw std::runtime_error("metal create_pipeline: no MSL program for shader id '" +
                                 std::string(desc.shader_id) +
                                 "' (configure with -DTESSERA_SHADER_CROSS=ON)");
    }
    if (program->vertex_source.empty() || program->fragment_source.empty()) {
        throw std::runtime_error("metal create_pipeline: shader id '" +
                                 std::string(desc.shader_id) + "' has an empty MSL stage");
    }
    // A read-only storage buffer (RHI 1.12, ADR-068) is only bindable if the program's fragment MSL
    // declares one; refuse the request instead of building a pipeline whose bind can never reach
    // the shader. The slot the pipeline reports is the program's, so a pipeline that did not ask
    // for the buffer reports none and bind_storage_buffer rejects it.
    if (desc.storage_buffer && !supports_storage_buffers()) {
        throw std::runtime_error("metal create_pipeline: this device has no storage buffers");
    }
    if (desc.storage_buffer && program->fragment_storage_buffer_index == kNoMslBuffer) {
        throw std::runtime_error("metal create_pipeline: shader id '" +
                                 std::string(desc.shader_id) +
                                 "' declares no storage buffer in its fragment MSL");
    }
    const std::uint32_t storage_index =
        desc.storage_buffer ? program->fragment_storage_buffer_index : kNoMslBuffer;
    // The descriptor and the program must agree on the texture array: a program that indexes an
    // array needs bind_texture_array to fill it (and a device that reports the capability), and a
    // program with the single pair would ignore one.
    if (desc.texture_array && texture_array_capacity() == 0) {
        throw std::runtime_error("metal create_pipeline: this device has no texture array");
    }
    if (desc.texture_array != (program->fragment_texture_array_size != 0)) {
        throw std::runtime_error("metal create_pipeline: shader id '" + std::string(desc.shader_id) +
                                 (desc.texture_array ? "' has no texture array in its fragment MSL"
                                                     : "' indexes a texture array; set texture_array"));
    }
    // The second sampled image (RHI 1.27) has no slot in this backend's argument layout yet, so
    // the request refuses instead of sampling the primary image twice: the caller composites
    // blended layers as `normal` (counted).
    if (desc.second_sampled) {
        throw std::runtime_error(
            "metal create_pipeline: a second sampled image is not supported on this device");
    }
    // The draw-3D seam (RHI 1.28, ADR-099) is a later slice here: depth/cull/topology state is
    // refused instead of being dropped, so no caller draws a mesh it believes is culled.
    if (desc.depth.test || desc.depth.write || desc.cull != static_cast<rhi::CullMode>(0) ||
        desc.topology != rhi::PrimitiveTopology::TriangleList) {
        throw std::runtime_error(
            "metal create_pipeline: draw 3D is not implemented on this device yet "
            "(draw3d_capabilities() is all false)");
    }

    id<MTLLibrary> vertex_library = compile_library(device_, program->vertex_source, "vertex");
    id<MTLLibrary> fragment_library = compile_library(device_, program->fragment_source, "fragment");

    NSString* vertex_name = [[NSString alloc] initWithUTF8String:program->vertex_entry.data()];
    NSString* fragment_name = [[NSString alloc] initWithUTF8String:program->fragment_entry.data()];
    id<MTLFunction> vertex_function = [vertex_library newFunctionWithName:vertex_name];
    id<MTLFunction> fragment_function = [fragment_library newFunctionWithName:fragment_name];
    if (vertex_function == nil || fragment_function == nil) {
        throw std::runtime_error("metal create_pipeline: MSL entry point not found");
    }

    MTLRenderPipelineDescriptor* descriptor = [[MTLRenderPipelineDescriptor alloc] init];
    descriptor.vertexFunction = vertex_function;
    descriptor.fragmentFunction = fragment_function;
    descriptor.rasterSampleCount = desc.sample_count;

    MTLRenderPipelineColorAttachmentDescriptor* attachment = descriptor.colorAttachments[0];
    attachment.pixelFormat = static_cast<MTLPixelFormat>(pixel_format(desc.color_format));
    const BlendState blend = blend_state(desc.blend);
    attachment.blendingEnabled = blend.enabled ? YES : NO;
    if (blend.enabled) {
        attachment.sourceRGBBlendFactor = static_cast<MTLBlendFactor>(blend.source_color);
        attachment.destinationRGBBlendFactor = static_cast<MTLBlendFactor>(blend.destination_color);
        attachment.rgbBlendOperation = static_cast<MTLBlendOperation>(blend.color_operation);
        attachment.sourceAlphaBlendFactor = static_cast<MTLBlendFactor>(blend.source_alpha);
        attachment.destinationAlphaBlendFactor =
            static_cast<MTLBlendFactor>(blend.destination_alpha);
        attachment.alphaBlendOperation = static_cast<MTLBlendOperation>(blend.alpha_operation);
    }

    // The vertex layout comes from the RHI descriptor, not from the shader: the MSL declares
    // `[[stage_in]]` attributes by location, and Metal needs the stride and formats here.
    //
    // The stream sits at kVertexStreamIndex, not buffer(0): the vertex stage's push-constant block
    // is buffer(0), and a vertex stream there would be overwritten by it. A fullscreen program has
    // no attributes (it reads `vertex_id`), so it gets no descriptor at all.
    if (desc.vertex_layout.attribute_count > 0) {
        MTLVertexDescriptor* vertex_descriptor = [[MTLVertexDescriptor alloc] init];
        vertex_descriptor.layouts[kVertexStreamIndex].stride = desc.vertex_layout.stride;
        vertex_descriptor.layouts[kVertexStreamIndex].stepFunction = MTLVertexStepFunctionPerVertex;
        for (std::uint32_t index = 0; index < desc.vertex_layout.attribute_count; ++index) {
            const rhi::VertexAttribute& attribute = desc.vertex_layout.attributes[index];
            vertex_descriptor.attributes[attribute.location].format =
                to_metal_vertex_format(attribute.format);
            vertex_descriptor.attributes[attribute.location].offset = attribute.offset;
            vertex_descriptor.attributes[attribute.location].bufferIndex = kVertexStreamIndex;
        }
        descriptor.vertexDescriptor = vertex_descriptor;
    }

    NSError* error = nil;
    id<MTLRenderPipelineState> state = [device_ newRenderPipelineStateWithDescriptor:descriptor
                                                                              error:&error];
    if (state == nil) {
        std::string message = "metal create_pipeline: newRenderPipelineStateWithDescriptor failed";
        if (error != nil && error.localizedDescription != nil) {
            message += ": ";
            message += error.localizedDescription.UTF8String;
        }
        throw std::runtime_error(message);
    }

    return std::make_unique<MetalPipeline>(state, desc.sample_count, desc.push_constant_size,
                                           program->fragment_push_constant_index, storage_index,
                                           desc.vertex_layout.attribute_count > 0,
                                           program->fragment_texture_array_size);
}

} // namespace tessera::rendering::metal
