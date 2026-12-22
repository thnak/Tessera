// SPDX-License-Identifier: MIT
//
// RHI 1.35 (issue #1302): the external texture import seam on the null backend. The seam's shape,
// the shared descriptor validation, the sampled-only refusal, and the deterministic import /
// acquire / release / bind records. No GPU and no wall clock.

#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <stdexcept>
#include <utility>

int main() {
    using namespace tessera::rendering;

    // External texture import exists since 1.35 (issue #1302); rhi_null_tests pins the exact
    // published version, so a later additive minor must not fail this test.
    if (rhi::kRhiVersionMajor != 1 || rhi::kRhiVersionMinor < 35 ||
        rhi::kRhiVersion != ((1u << 16) | rhi::kRhiVersionMinor)) {
        tessera::testing::err() << "unexpected RHI version constants\n";
        return 1;
    }

    rhi::ExternalTextureDesc desc;
    desc.handle_type = rhi::ExternalHandleType::D3D11Texture;
    desc.handle = 0x1234;
    desc.fence_type = rhi::ExternalFenceType::D3D12Fence;
    desc.fence_handle = 0x5678;
    desc.extent = {64, 64};
    desc.format = rhi::ExternalTextureFormat::Bgra8Unorm;

    // The shared shape rule: handle/kind, extent, the fence pairing, and even NV12 dimensions.
    if (!rhi::valid_external_texture_desc(desc)) {
        tessera::testing::err() << "a well-formed descriptor should validate\n";
        return 2;
    }
    const auto rejects = [](const rhi::ExternalTextureDesc& bad) {
        return !rhi::valid_external_texture_desc(bad);
    };
    rhi::ExternalTextureDesc bad = desc;
    bad.handle = 0;
    if (!rejects(bad)) {
        tessera::testing::err() << "a zero handle should be rejected\n";
        return 3;
    }
    bad = desc;
    bad.handle_type = rhi::ExternalHandleType::None;
    if (!rejects(bad)) {
        tessera::testing::err() << "an unnamed handle type should be rejected\n";
        return 4;
    }
    bad = desc;
    bad.extent = {0, 64};
    if (!rejects(bad)) {
        tessera::testing::err() << "a zero extent should be rejected\n";
        return 5;
    }
    bad = desc;
    bad.fence_handle = 0;
    if (!rejects(bad)) {
        tessera::testing::err() << "a named fence type without a handle should be rejected\n";
        return 6;
    }
    bad = desc;
    bad.fence_type = rhi::ExternalFenceType::None;
    if (!rejects(bad)) {
        tessera::testing::err() << "a fence handle without a fence type should be rejected\n";
        return 7;
    }
    bad = desc;
    bad.format = rhi::ExternalTextureFormat::Nv12;
    bad.extent = {65, 64};
    if (!rejects(bad)) {
        tessera::testing::err() << "an odd NV12 extent should be rejected\n";
        return 8;
    }

    // The split form (RHI 1.39) belongs to the two-plane formats, P010 included.
    bad = desc;
    bad.chroma_handle = 0x55;
    rhi::ExternalTextureDesc split = bad;
    split.format = rhi::ExternalTextureFormat::P010;
    split.extent = {64, 64};
    rhi::ExternalTextureDesc odd_split = split;
    odd_split.extent = {64, 63};
    if (!rejects(bad) || !rhi::valid_external_texture_desc(split) || !rejects(odd_split)) {
        tessera::testing::err() << "a chroma handle needs an even NV12 or P010 picture\n";
        return 8;
    }

    // The default null device reports nothing and refuses the import as unsupported, without
    // falling back to a copy. The refusal is counted, not silent.
    auto plain = null::create_null_device(rhi::DeviceDesc{});
    const rhi::ExternalTextureCaps empty = plain->external_texture_caps();
    if (empty.d3d11_texture || empty.d3d12_resource || empty.bgra8 || empty.rgba8 || empty.nv12 ||
        empty.nv12_sampling || empty.p010 || empty.nv12_split || empty.p010_split ||
        empty.fence_sync) {
        tessera::testing::err() << "the default null device must report no external textures\n";
        return 9;
    }
    auto* plain_stats = null::null_external_texture_stats(*plain);
    if (plain_stats == nullptr) {
        tessera::testing::err() << "the null device exposes its external-texture counters\n";
        return 10;
    }
    const auto refused = plain->import_external_texture(desc);
    if (refused.has_value() || refused.error() != rhi::ExternalTextureError::Unsupported ||
        plain_stats->unsupported_caps_rejections != 1 || plain_stats->imports != 0) {
        tessera::testing::err() << "an import without the capability should be unsupported\n";
        return 11;
    }
    // A command list from that device refuses the bind too, and counts the refusal.
    null::NullExternalTexture foreign(desc, *plain_stats);
    auto plain_commands = plain->create_command_list();
    auto* plain_null = dynamic_cast<null::NullCommandList*>(plain_commands.get());
    bool bind_refused = false;
    try {
        plain_commands->bind_external_texture(0, foreign);
    } catch (const std::runtime_error&) {
        bind_refused = true;
    }
    if (!bind_refused || plain_null == nullptr ||
        plain_null->stats().external_texture_refusals != 1) {
        tessera::testing::err() << "a bind without the capability should be refused and counted\n";
        return 12;
    }

    // The opt-in null device reports every handle family and format, NV12 sampling included.
    auto device = null::create_null_external_texture_device(rhi::DeviceDesc{});
    const rhi::ExternalTextureCaps caps = device->external_texture_caps();
    if (!caps.d3d11_texture || !caps.d3d12_resource || !caps.bgra8 || !caps.rgba8 || !caps.nv12 ||
        !caps.nv12_sampling || !caps.p010 || !caps.nv12_split || !caps.p010_split ||
        !caps.fence_sync || caps.imports(rhi::ExternalTextureFormat::Bgra8Unorm, true) ||
        !caps.imports(rhi::ExternalTextureFormat::P010, true)) {
        tessera::testing::err() << "the external null device should report the full capability\n";
        return 13;
    }
    auto* stats = null::null_external_texture_stats(*device);
    if (stats == nullptr) {
        tessera::testing::err() << "the external null device exposes its counters\n";
        return 14;
    }

    // Sampled-only: a descriptor that asks to render into the import is refused and counted, never
    // silently treated as a sampled binding.
    rhi::ExternalTextureDesc render_target = desc;
    render_target.usage = rhi::ExternalTextureUsage::RenderTarget;
    const auto write_refused = device->import_external_texture(render_target);
    if (write_refused.has_value() ||
        write_refused.error() != rhi::ExternalTextureError::SampledOnly ||
        stats->sampled_only_refusals != 1 || stats->imports != 0) {
        tessera::testing::err() << "a render-target import should be refused as sampled-only\n";
        return 15;
    }
    // A malformed descriptor is refused before the capability, not at draw time.
    rhi::ExternalTextureDesc malformed = desc;
    malformed.extent = {0, 0};
    const auto invalid = device->import_external_texture(malformed);
    if (invalid.has_value() || invalid.error() != rhi::ExternalTextureError::InvalidArgument ||
        stats->imports != 0) {
        tessera::testing::err() << "a malformed import should be invalid\n";
        return 16;
    }

    // A valid import carries the descriptor's identity, and the per-frame handshake is recorded.
    auto imported = device->import_external_texture(desc);
    if (!imported.has_value()) {
        tessera::testing::err() << "a valid import should succeed\n";
        return 17;
    }
    if ((*imported)->extent().width != 64 || (*imported)->extent().height != 64 ||
        (*imported)->format() != rhi::ExternalTextureFormat::Bgra8Unorm ||
        (*imported)->color().matrix != rhi::YuvMatrix::Bt709 ||
        (*imported)->color().range != rhi::YuvRange::Limited || stats->imports != 1) {
        tessera::testing::err() << "the import did not record its identity\n";
        return 18;
    }
    (*imported)->acquire(7);
    const std::uint64_t released = (*imported)->release();
    if (stats->acquires != 1 || stats->releases != 1 || stats->last_acquired_fence_value != 7 ||
        released != 8 || stats->last_released_fence_value != 8) {
        tessera::testing::err() << "the acquire/release handshake was not recorded\n";
        return 19;
    }
    // An import that names no fence answers 0 (the caller synchronizes CPU-side).
    rhi::ExternalTextureDesc no_fence = desc;
    no_fence.fence_type = rhi::ExternalFenceType::None;
    no_fence.fence_handle = 0;
    auto unfenced = device->import_external_texture(no_fence);
    if (!unfenced.has_value()) {
        tessera::testing::err() << "an unfenced import should succeed\n";
        return 20;
    }
    (*unfenced)->acquire(3);
    if ((*unfenced)->release() != 0) {
        tessera::testing::err() << "an unfenced release should answer 0\n";
        return 21;
    }
    // A release with no prior acquire has no edge to signal, like the real backends.
    auto unacquired = device->import_external_texture(desc);
    if (!unacquired.has_value() || (*unacquired)->release() != 0) {
        tessera::testing::err() << "a release without an acquire should answer 0\n";
        return 31;
    }

    // NV12 imports with its color info and binds like a single-plane import on this recording
    // device (the pixels do not exist; the record is the observable).
    rhi::ExternalTextureDesc nv12 = desc;
    nv12.extent = {64, 32};
    nv12.format = rhi::ExternalTextureFormat::Nv12;
    nv12.color.matrix = rhi::YuvMatrix::Bt2020;
    nv12.color.range = rhi::YuvRange::Full;
    nv12.color.primaries = rhi::YuvPrimaries::Bt2020;
    nv12.color.transfer = rhi::YuvTransfer::Pq;
    nv12.color.siting = rhi::ChromaSiting::TopLeft;
    auto nv12_texture = device->import_external_texture(nv12);
    if (!nv12_texture.has_value() ||
        (*nv12_texture)->format() != rhi::ExternalTextureFormat::Nv12 ||
        (*nv12_texture)->color().matrix != rhi::YuvMatrix::Bt2020 ||
        (*nv12_texture)->color().range != rhi::YuvRange::Full) {
        tessera::testing::err() << "an NV12 import did not record its color info\n";
        return 22;
    }
    rhi::ExternalTextureDesc odd_nv12 = nv12;
    odd_nv12.extent = {63, 32};
    const auto odd = device->import_external_texture(odd_nv12);
    if (odd.has_value() || odd.error() != rhi::ExternalTextureError::InvalidArgument) {
        tessera::testing::err() << "an odd NV12 import should be invalid\n";
        return 23;
    }

    // Binding: after a pipeline, at the sampled-image slot. Every refusal is
    // counted, so the null backend catches a contract error without a GPU.
    auto pipeline = device->create_pipeline(rhi::PipelineDesc{});
    auto commands = device->create_command_list();
    auto* null_commands = dynamic_cast<null::NullCommandList*>(commands.get());
    if (null_commands == nullptr) {
        tessera::testing::err() << "unexpected command list type\n";
        return 24;
    }
    bool missing_pipeline = false;
    try {
        commands->bind_external_texture(0, **imported);
    } catch (const std::logic_error&) {
        missing_pipeline = true;
    }
    if (!missing_pipeline || null_commands->stats().external_texture_refusals != 1) {
        tessera::testing::err() << "a bind without a pipeline should be refused\n";
        return 25;
    }
    commands->bind_pipeline(*pipeline);
    bool wrong_slot = false;
    try {
        commands->bind_external_texture(1, **imported);
    } catch (const std::invalid_argument&) {
        wrong_slot = true;
    }
    if (!wrong_slot || null_commands->stats().external_texture_refusals != 2) {
        tessera::testing::err() << "a bind at a slot other than 0 should be refused\n";
        return 26;
    }
    commands->bind_external_texture(0, **imported);
    bool wrong_program = false;
    try {
        commands->bind_external_texture(0, **nv12_texture);
    } catch (const std::logic_error&) {
        wrong_program = true;
    }
    if (!wrong_program || null_commands->stats().external_texture_refusals != 3) {
        tessera::testing::err() << "NV12 needs a pipeline that samples it\n";
        return 32;
    }
    rhi::PipelineDesc nv12_desc;
    nv12_desc.nv12_sampled = true;
    auto nv12_pipeline = device->create_pipeline(nv12_desc);
    commands->bind_pipeline(*nv12_pipeline);
    commands->bind_external_texture(0, **nv12_texture);
    const null::NullCommandStats& bind_stats = null_commands->stats();
    if (bind_stats.external_texture_binds != 2 || bind_stats.external_texture_records.size() != 2) {
        tessera::testing::err() << "the external binds were not recorded\n";
        return 27;
    }
    const null::NullExternalTextureBind& bgra_record = bind_stats.external_texture_records[0];
    if (bgra_record.slot != 0 || bgra_record.extent.width != 64 ||
        bgra_record.format != rhi::ExternalTextureFormat::Bgra8Unorm) {
        tessera::testing::err() << "the BGRA bind record mismatch\n";
        return 28;
    }
    const null::NullExternalTextureBind& nv12_record = bind_stats.external_texture_records[1];
    if (nv12_record.format != rhi::ExternalTextureFormat::Nv12 ||
        nv12_record.color.matrix != rhi::YuvMatrix::Bt2020 ||
        nv12_record.color.range != rhi::YuvRange::Full ||
        nv12_record.color.primaries != rhi::YuvPrimaries::Bt2020 ||
        nv12_record.color.transfer != rhi::YuvTransfer::Pq ||
        nv12_record.color.siting != rhi::ChromaSiting::TopLeft) {
        tessera::testing::err() << "the NV12 bind record mismatch\n";
        return 29;
    }
    if (bind_stats.command_order.empty() ||
        bind_stats.command_order.back() != null::NullCommandKind::BindExternalTexture) {
        tessera::testing::err() << "the bind was not recorded in command order\n";
        return 30;
    }

    tessera::testing::out() << "rhi_external_texture_null: ok\n";
    return 0;
}
