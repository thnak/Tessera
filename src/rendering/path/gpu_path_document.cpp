// SPDX-License-Identifier: MIT

#include "tessera/rendering/path/gpu_path_document.hpp"
#include "tessera/rendering/path/gpu_path_scene.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>
#include <vector>

namespace tessera::rendering::path {

std::size_t GpuPathDocument::byte_size() const noexcept {
    const std::size_t words = encoded.segs.size() + encoded.strokes.size() + encoded.dashes.size();
    return words * sizeof(std::uint32_t) + encoded.dash_base.size() * sizeof(float) +
           encoded.local_boxes.size() * sizeof(std::array<float, 4>) +
           (encoded.rules.size() + encoded.colors.size()) * sizeof(std::uint32_t) + sizeof(*this);
}

float document_scale_bucket(float scale) noexcept {
    if (!std::isfinite(scale) || !(scale > 0.0f) || scale > kMaxDocumentScale) {
        return 0.0f;
    }
    float bucket = 1.0f;
    while (bucket < scale) {
        bucket *= 2.0f;
    }
    return bucket;
}

std::shared_ptr<const GpuPathDocument> make_gpu_document(std::span<const PathShape> shapes,
                                                         float max_scale) {
    if (!gpu_encodes_paints(shapes)) {
        return nullptr; // gradient paints stay on the CPU rasterizer (#1159)
    }
    auto document = std::make_shared<GpuPathDocument>();
    document->max_scale = std::max(max_scale, 1.0f);
    // A dash phase is per raster, not geometry: encode the document with grounded offsets so the
    // same encoded document serves every phase (the raster adds the phase back). Copy only when a
    // stroke actually carries an offset.
    std::vector<PathShape> grounded;
    bool needs_grounding = false;
    for (const PathShape& shape : shapes) {
        if (shape.paint.stroke.has_value() && shape.paint.stroke->dash_offset != 0.0f) {
            needs_grounding = true;
            break;
        }
    }
    if (needs_grounding) {
        grounded.assign(shapes.begin(), shapes.end());
        for (PathShape& shape : grounded) {
            if (shape.paint.stroke.has_value()) {
                shape.paint.stroke->dash_offset = 0.0f;
            }
        }
    }
    // 0.05 px of chord error in the device at the largest scale, in document units.
    const GpuPathScene scene =
        gpu_scene_from_shapes(needs_grounding ? std::span<const PathShape>(grounded) : shapes,
                              0.05f / document->max_scale);
    // The size arguments only clamp the per-path device boxes, which a document does not keep. The
    // flattener's own output always matches its contour metadata, so a refusal here would be a bug,
    // not bad input; keeping the document empty lets the cache caller fall back instead of serving
    // a partially encoded scene.
    auto encoded = encode_gpu_scene(scene, 0, 0, document->max_scale);
    if (!encoded) {
        return nullptr;
    }
    document->encoded = std::move(*encoded);
    document->encoded.paths.clear();
    document->encoded.paths.shrink_to_fit();
    return document;
}

PathAffine document_view(float scale) noexcept {
    PathAffine view;
    view.a = scale;
    view.d = scale;
    return view;
}

GpuPathDocumentCache::GpuPathDocumentCache(std::uint64_t max_bytes)
    : max_bytes_(max_bytes) {}

std::shared_ptr<const GpuPathDocument>
GpuPathDocumentCache::acquire(const PathTextureKey& key, std::span<const PathShape> shapes,
                              float scale) {
    const float bucket = document_scale_bucket(scale);
    if (bucket == 0.0f) {
        return nullptr;
    }
    // The same geometry at any size is one document: the size fields are not identity. A document
    // composite may key its flattened geometry separately from its texture, so an animated dash
    // phase reuses the encoding while each frame still owns its own texture (issue #1322).
    PathTextureKey identity = key;
    identity.width = 0;
    identity.height = 0;
    identity.scale_milli = 1000;
    if (key.document_geometry_id != 0) {
        identity.path_id = key.document_geometry_id;
        identity.path_version = key.document_geometry_version;
        identity.document_geometry_id = 0;
        identity.document_geometry_version = 0;
    }
    ++tick_;
    for (Entry& entry : entries_) {
        if (entry.bucket == bucket && entry.key == identity) {
            entry.last_used = tick_;
            ++stats_.hits;
            return entry.document;
        }
    }
    ++stats_.misses;
    auto document = make_gpu_document(shapes, bucket);
    if (!document) {
        return nullptr; // an encode refusal: the caller keeps the CPU route
    }
    const std::uint64_t cost = document->byte_size();
    // A document larger than the whole budget can never be cached. Inserting it would evict every
    // other document and still leave the cache over `max_bytes_`, so reject it the way
    // PathTextureCache rejects an oversized raster (`entry_too_large`): the caller keeps the CPU
    // route and the existing documents stay put.
    if (cost > max_bytes_) {
        return nullptr;
    }
    // Make room by dropping the least recently used documents. A document the rasterizer still
    // holds in a queued job stays alive through its shared pointer; only the cache forgets it.
    while (!entries_.empty() && stats_.bytes + cost > max_bytes_) {
        const auto oldest =
            std::min_element(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) {
                return a.last_used < b.last_used;
            });
        stats_.bytes -= oldest->document->byte_size();
        entries_.erase(oldest);
        ++stats_.evictions;
    }
    stats_.bytes += cost;
    entries_.push_back({identity, bucket, document, tick_});
    stats_.documents = static_cast<std::uint32_t>(entries_.size());
    return document;
}

GpuPathDocumentCache::Stats GpuPathDocumentCache::stats() const {
    Stats stats = stats_;
    stats.documents = static_cast<std::uint32_t>(entries_.size());
    return stats;
}

} // namespace tessera::rendering::path
