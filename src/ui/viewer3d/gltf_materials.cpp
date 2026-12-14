// SPDX-License-Identifier: MIT

#include "gltf_materials.hpp"
#include <tessera/rendering/image/image_loader.hpp>
#include <tessera/rendering/image/image_resize.hpp>

#include <algorithm>
#include <cgltf.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace tessera::ui::viewer3d {
namespace {

void add_diagnostic(std::vector<Diagnostic>& diagnostics, DiagnosticCode code,
                    const std::string& detail) {
    for (const Diagnostic& existing : diagnostics) {
        if (existing.code == code && existing.detail == detail) {
            return;
        }
    }
    diagnostics.push_back(Diagnostic{code, detail});
}

[[nodiscard]] bool finite(float value) noexcept {
    return std::isfinite(value);
}

[[nodiscard]] TextureTransform fold_transform(const cgltf_texture_view& view) noexcept {
    TextureTransform out{};
    if (!view.has_transform) {
        return out;
    }
    // Only texcoord 0 folds in V1; validate already diagnosed other texcoords. A transform for a
    // slot without UV0 data is still recorded (the shader chooses), texcoord kept for fidelity.
    out.offset[0] = view.transform.offset[0];
    out.offset[1] = view.transform.offset[1];
    out.rotation = view.transform.rotation;
    out.scale[0] = view.transform.scale[0];
    out.scale[1] = view.transform.scale[1];
    out.texcoord = view.transform.has_texcoord ? view.transform.texcoord : 0;
    return out;
}

[[nodiscard]] std::int32_t
texture_image_index(const cgltf_texture_view& view, const cgltf_data* data,
                    const std::vector<std::int32_t>& image_map) noexcept {
    if (view.texture == nullptr || view.texture->image == nullptr) {
        return kNoTexture;
    }
    const auto source_index = static_cast<std::size_t>(view.texture->image - data->images);
    if (source_index >= image_map.size()) {
        return kNoTexture;
    }
    return image_map[source_index];
}

[[nodiscard]] TextureView map_view(const cgltf_texture_view& view, const cgltf_data* data,
                                   const std::vector<std::int32_t>& image_map) {
    TextureView out{};
    out.image = texture_image_index(view, data, image_map);
    out.transform = fold_transform(view);
    return out;
}

[[nodiscard]] AlphaMode map_alpha(cgltf_alpha_mode mode) noexcept {
    switch (mode) {
    case cgltf_alpha_mode_opaque:
        return AlphaMode::Opaque;
    case cgltf_alpha_mode_mask:
        return AlphaMode::Mask;
    case cgltf_alpha_mode_blend:
        return AlphaMode::Blend;
    case cgltf_alpha_mode_max_enum:
        break;
    }
    return AlphaMode::Opaque;
}

} // namespace

std::expected<std::vector<DecodedModelImage>, LoadError>
gltf_decode_images(const cgltf_data* data, const LoadLimits& limits,
                   std::vector<Diagnostic>& diagnostics) {
    std::vector<DecodedModelImage> images;
    std::size_t total_bytes = 0;

    rendering::image::ImageLimits image_limits;
    image_limits.max_width = 4096;
    image_limits.max_height = 4096;
    // Decoded bytes are bounded by the viewer budget below, not the image loader's pixel cap:
    // a 4096x4096 RGBA8 raster is 64 MiB, still under the 96 MiB all-images default.
    image_limits.max_pixels = 64U * 1024U * 1024U;

    for (cgltf_size i = 0; i < data->images_count; ++i) {
        const cgltf_image& image = data->images[i];
        if (image.buffer_view == nullptr) {
            // External URI: bytes-only loader never fetches. The slot stays empty; material
            // mapping resolves references to it as kNoTexture.
            add_diagnostic(diagnostics, DiagnosticCode::ExternalImageSkipped, "external-image");
            continue;
        }
        const cgltf_buffer_view& view = *image.buffer_view;
        const std::uint8_t* base = cgltf_buffer_view_data(&view);
        if (base == nullptr) {
            return std::unexpected(LoadError{LoadErrorCode::Corrupt, "image-data"});
        }
        const std::size_t encoded_size = static_cast<std::size_t>(view.size);
        image_limits.max_input_bytes = encoded_size == 0 ? 1 : encoded_size;

        auto decoded = rendering::image::decode_image({base, encoded_size}, image_limits);
        if (!decoded) {
            // A bufferView image that stb cannot decode is corrupt data, not a missing file.
            const std::string what =
                image.mime_type != nullptr ? image.mime_type : "buffer-view-image";
            return std::unexpected(LoadError{LoadErrorCode::Corrupt, what});
        }

        rendering::image::DecodedImage raster = std::move(*decoded);
        const std::uint32_t cap = limits.max_texture_side;
        if (cap > 0 && (raster.width > cap || raster.height > cap) && raster.width > 0 &&
            raster.height > 0) {
            // Halve (integer division, never below 1) until both sides fit the cap.
            std::uint32_t target_w = raster.width;
            std::uint32_t target_h = raster.height;
            while (target_w > cap || target_h > cap) {
                target_w = std::max<std::uint32_t>(1, target_w / 2);
                target_h = std::max<std::uint32_t>(1, target_h / 2);
            }
            if (target_w != raster.width || target_h != raster.height) {
                raster = rendering::image::downscale_box(raster, target_w, target_h);
                add_diagnostic(diagnostics, DiagnosticCode::ImageDownscaled, "image-downscaled");
            }
        }

        total_bytes += raster.rgba.size();
        if (total_bytes > limits.max_decoded_image_bytes) {
            return std::unexpected(LoadError{LoadErrorCode::LimitExceeded, "decoded-image-bytes"});
        }

        DecodedModelImage out;
        out.width = raster.width;
        out.height = raster.height;
        out.rgba = std::move(raster.rgba);
        images.push_back(std::move(out));
    }
    return images;
}

std::expected<std::vector<Material>, LoadError>
gltf_map_materials(const cgltf_data* data, const std::vector<std::int32_t>& image_map,
                   bool primitives_need_default, std::int32_t& default_material_index,
                   std::vector<Diagnostic>& diagnostics) {
    std::vector<Material> materials;
    materials.reserve(static_cast<std::size_t>(data->materials_count) + 1);

    for (cgltf_size i = 0; i < data->materials_count; ++i) {
        const cgltf_material& source = data->materials[i];
        Material material{};
        const cgltf_pbr_metallic_roughness& pbr = source.pbr_metallic_roughness;
        for (int k = 0; k < 4; ++k) {
            material.base_color_factor[k] = pbr.base_color_factor[k];
        }
        material.metallic_factor = pbr.metallic_factor;
        material.roughness_factor = pbr.roughness_factor;
        for (int k = 0; k < 3; ++k) {
            material.emissive_factor[k] = source.emissive_factor[k];
        }
        material.emissive_strength =
            source.has_emissive_strength ? source.emissive_strength.emissive_strength : 1.0F;
        material.alpha_cutoff = source.alpha_cutoff;
        material.alpha_mode = map_alpha(source.alpha_mode);
        material.double_sided = source.double_sided != 0;
        material.unlit = source.unlit != 0;

        material.base_color = map_view(pbr.base_color_texture, data, image_map);
        material.metallic_roughness = map_view(pbr.metallic_roughness_texture, data, image_map);
        material.normal = map_view(source.normal_texture, data, image_map);
        material.occlusion = map_view(source.occlusion_texture, data, image_map);
        material.emissive = map_view(source.emissive_texture, data, image_map);

        // Finite factors are required for a shader record; validate checked the two PBR factors
        // and emissive strength, the rest are clamped here rather than failing the whole load.
        for (float& value : material.base_color_factor) {
            if (!finite(value)) {
                value = 1.0F;
            }
        }
        for (float& value : material.emissive_factor) {
            if (!finite(value)) {
                value = 0.0F;
            }
        }
        if (!finite(material.alpha_cutoff)) {
            material.alpha_cutoff = 0.5F;
        }
        materials.push_back(material);
    }

    default_material_index = kNoMaterial;
    if (primitives_need_default) {
        Material fallback{};
        default_material_index = static_cast<std::int32_t>(materials.size());
        materials.push_back(fallback);
        add_diagnostic(diagnostics, DiagnosticCode::NoMaterialDefaulted, "no-material");
    }
    return materials;
}

} // namespace tessera::ui::viewer3d
