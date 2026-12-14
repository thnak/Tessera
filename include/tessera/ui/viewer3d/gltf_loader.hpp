// SPDX-License-Identifier: MIT
//
// Synchronous load-from-bytes loader for the 3D viewer (ADR-099, docs/design/viewer3d.md sections
// 2, 3, 9 and 11, slice 1): cgltf parses, gltf_validate re-checks every range, index and count
// against the section 9 limits before any allocation is sized from the file, then the hierarchy is
// flattened into a CPU Model. No RHI, renderer or surface type appears here. The full design runs
// this work on a background task (section 3); this slice's synchronous API is its core, and the
// task wrapper arrives with the surface (slice 5).

#pragma once

#include "tessera/ui/viewer3d/model.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::viewer3d {

// Hostile-file limits (section 9): defaults configurable down, hard caps up. A limit at or below
// its default is used as given (0 means the default); above the cap it clamps to the cap, so a
// caller can tighten but never loosen past the hard cap.
struct LoadLimits {
    std::size_t max_file_bytes = 32U * 1024U * 1024U; // hard cap 256 MiB
    std::size_t max_nodes = 10000;                    // hard cap 100000
    std::size_t max_meshes = 2000;                    // hard cap 100000
    std::size_t max_primitives = 20000;               // hard cap 100000
    std::size_t max_triangles = 1000000;              // hard cap 4000000
    std::size_t max_textures = 16;                    // hard cap 64
    std::uint32_t max_texture_side = 2048;            // hard cap 4096 (larger images downscale)
    std::size_t max_decoded_image_bytes = 96U * 1024U * 1024U; // hard cap 512 MiB
    std::size_t max_node_depth = 64;                    // hard cap 256 (a cycle is also an error)
    std::size_t max_parse_bytes = 256U * 1024U * 1024U; // cgltf allocator cap: file size + slack
};

enum class LoadErrorCode : std::uint8_t {
    None,
    ParseFailed,          // cgltf rejected the bytes (bad magic, invalid JSON, truncated GLB)
    InvalidGltf,          // structurally invalid (bad ranges, cycles, wrong types)
    LimitExceeded,        // a section 9 limit (file size, counts, triangles, image bytes, depth)
    UnsupportedExtension, // a required extension the viewer does not implement (name in detail)
    MissingBuffer,        // a buffer/image names data this loader does not fetch (external URI)
    Corrupt,              // a reference past the end (accessor, index, material, texture, image)
    OutOfMemory,          // allocation failed or the parse memory cap tripped
};

struct LoadError {
    LoadErrorCode code = LoadErrorCode::None;
    std::string detail; // machine-readable hint: extension name, limit name, or what was corrupt
};

// One non-fatal finding from validate/flatten (ignored extension, ignored lights, bind pose...).
// The loader collects them in order; duplicates by (code, detail) are collapsed to one entry.
enum class DiagnosticCode : std::uint8_t {
    UnsupportedExtensionIgnored, // extensionsUsed only factor (ior/specular/clearcoat/...)
    PunctualLightsIgnored,       // KHR_lights_punctual: the viewer's rig is used
    AnimationsIgnored,           // skins/animations/morphs: bind pose shown
    CamerasIgnored,              // cameras in the file: the viewer owns the camera
    MultipleScenesIgnored,       // default scene only
    SparseAccessorsRejected,     // sparse data beyond zero-fill is out of V1 (section 1)
    TextureTransformIgnored,     // texcoord != 0: only UV0 folds in V1
    ImageDownscaled,             // over the per-side cap: halved at load, never rejected
    NoMaterialDefaulted,         // primitive named no material
    VertexColorApplied,          // COLOR_0 multiplied into the base color at load
    ExternalImageSkipped,        // image URI this loader does not fetch: slot left empty
};

struct Diagnostic {
    DiagnosticCode code = DiagnosticCode::UnsupportedExtensionIgnored;
    std::string detail; // extension name where meaningful, else a short reason
};

// The result plus its diagnostics. On error, model is empty and diagnostics collected before the
// failure are kept (they explain the partial parse).
struct LoadOutcome {
    Model model;
    std::vector<Diagnostic> diagnostics;
};

// Loads a .glb or .gltf (GLB binary, embedded base64 buffers/images, or bufferView images) from
// memory. External buffer/image URIs are not fetched: a buffer with an external URI fails with
// MissingBuffer; an external image is skipped with a diagnostic (slice 1 is bytes-only by design).
// Never throws across the seam and never sizes an allocation from an unvalidated count.
[[nodiscard]] std::expected<LoadOutcome, LoadError>
load_model_from_bytes(std::span<const std::uint8_t> bytes, LoadLimits limits = {});

// The section 9 defaults with any caller tightening applied and hard caps enforced.
[[nodiscard]] LoadLimits clamp_load_limits(LoadLimits limits) noexcept;

} // namespace tessera::ui::viewer3d
