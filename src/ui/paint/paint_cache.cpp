// SPDX-License-Identifier: MIT
// Bounded per-node paint cache: deterministic keys/LRU/bytes + hit replay (recorder in
// paint_cache_recorder.cpp; rationale/bypass list in paint_cache.hpp).

#include "tessera/ui/paint/paint_cache.hpp"

#include <cstring>
#include <iterator>
#include <utility>

namespace tessera::ui::paint {
namespace {

bool same_rect(const rhi::Rect& lhs, const rhi::Rect& rhs) {
    return lhs.x == rhs.x && lhs.y == rhs.y && lhs.width == rhs.width && lhs.height == rhs.height;
}

bool same_matrix(const rhi::Mat3& lhs, const rhi::Mat3& rhs) {
    for (int index = 0; index < 9; ++index) {
        if (lhs.m[index] != rhs.m[index]) {
            return false;
        }
    }
    return true;
}

bool same_signature_impl(const PaintCacheSignature& lhs, const PaintCacheSignature& rhs) {
    return lhs.node == rhs.node && same_rect(lhs.bounds, rhs.bounds) &&
           same_matrix(lhs.transform, rhs.transform) && lhs.scrollable_x == rhs.scrollable_x &&
           lhs.scrollable_y == rhs.scrollable_y && lhs.scroll_x == rhs.scroll_x &&
           lhs.scroll_y == rhs.scroll_y && lhs.scrollport_left == rhs.scrollport_left &&
           lhs.scrollport_top == rhs.scrollport_top &&
           lhs.scrollport_right == rhs.scrollport_right &&
           lhs.scrollport_bottom == rhs.scrollport_bottom && lhs.interpolated == rhs.interpolated &&
           same_matrix(lhs.painted_world, rhs.painted_world) &&
           lhs.frame_active == rhs.frame_active &&
           same_matrix(lhs.frame_inverse, rhs.frame_inverse) &&
           lhs.sink_supports_transform == rhs.sink_supports_transform &&
           same_rect(lhs.paint_rect, rhs.paint_rect) && lhs.clip_hash == rhs.clip_hash &&
           lhs.clip_depth == rhs.clip_depth && lhs.opacity_bits == rhs.opacity_bits &&
           lhs.metrics_source_id == rhs.metrics_source_id &&
           lhs.device_scale_bits == rhs.device_scale_bits &&
           lhs.image_selection == rhs.image_selection &&
           lhs.media_fingerprint == rhs.media_fingerprint &&
           lhs.image_layout_bits == rhs.image_layout_bits &&
           lhs.reduce_effects == rhs.reduce_effects && lhs.high_contrast == rhs.high_contrast &&
           lhs.lcd_text == rhs.lcd_text && lhs.isolate_groups == rhs.isolate_groups &&
           lhs.in_layer == rhs.in_layer && lhs.glass_max_blur_radius == rhs.glass_max_blur_radius &&
           lhs.glass_max_backdrop_area == rhs.glass_max_backdrop_area &&
           lhs.list_ordinal == rhs.list_ordinal && lhs.list_item == rhs.list_item &&
           lhs.sink_supports_shape_clip == rhs.sink_supports_shape_clip;
}

std::uint64_t mix(std::uint64_t seed, std::uint64_t value) {
    seed ^= value; // FNV-1a: determinism, not the oracle
    seed *= 1099511628211ull;
    return seed;
}

std::uint64_t float_bits(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

std::size_t owned_string_bytes(const std::optional<PaintData>& payload) {
    if (!payload.has_value()) {
        return 0;
    }
    std::size_t bytes = payload->text.capacity();
    if (payload->decoration().has_value()) {
        bytes += payload->decoration()->preedit_text.capacity();
    }
    return bytes;
}

std::size_t op_bytes(const PaintOp& op) {
    if (const auto* text = std::get_if<DrawTextOp>(&op.payload)) {
        return text->text.capacity();
    }
    if (const auto* asset = std::get_if<DrawAssetOp>(&op.payload)) {
        return asset->asset.capacity();
    }
    return 0;
}

} // namespace

// Exact equality incl. floats (replayed verbatim); NaN never matches, keeping it a stable miss.
bool same_paint_signature(const PaintCacheSignature& lhs, const PaintCacheSignature& rhs) {
    return same_signature_impl(lhs, rhs);
}

PaintCounts PaintRecord::counts() const {
    PaintCounts out;
    if (const PaintRecordCounts* c = counts_.get()) {
        out.backgrounds = c->backgrounds;
        out.borders = c->borders;
        out.clips = c->clips;
        out.texts = c->texts;
        out.vectors = c->vectors;
        out.images = c->images;
        out.gradients = c->gradients;
        out.shadows = c->shadows;
        out.text_shadows = c->text_shadows;
        out.transforms = c->transforms;
        out.backdrops = c->backdrops;
        out.paths = c->paths;
    }
    return out;
}

void PaintRecord::set_counts(const PaintCounts& in) {
    const auto narrow = [](std::size_t v) { return static_cast<std::uint32_t>(v); };
    PaintRecordCounts& c = counts_.ensure();
    c.backgrounds = narrow(in.backgrounds);
    c.borders = narrow(in.borders);
    c.clips = narrow(in.clips);
    c.texts = narrow(in.texts);
    c.vectors = narrow(in.vectors);
    c.images = narrow(in.images);
    c.gradients = narrow(in.gradients);
    c.shadows = narrow(in.shadows);
    c.text_shadows = narrow(in.text_shadows);
    c.transforms = narrow(in.transforms);
    c.backdrops = narrow(in.backdrops);
    c.paths = narrow(in.paths);
}

std::uint64_t extend_paint_clip_hash(std::uint64_t seed, const RoundedClip& clip) {
    seed = mix(seed, float_bits(clip.rect.x));
    seed = mix(seed, float_bits(clip.rect.y));
    seed = mix(seed, float_bits(clip.rect.width));
    seed = mix(seed, float_bits(clip.rect.height));
    seed = mix(seed, float_bits(clip.top_left));
    seed = mix(seed, float_bits(clip.top_right));
    seed = mix(seed, float_bits(clip.bottom_right));
    seed = mix(seed, float_bits(clip.bottom_left));
    return seed;
}

std::uint64_t extend_paint_clip_hash(std::uint64_t seed, const ShapeClipDraw& clip) {
    const rendering::gpu::clip::ClipRecord& record = clip.record;
    seed = mix(seed, 0x5eedc11ull);
    seed = mix(seed, record.kind);
    seed = mix(seed, record.flags);
    seed = mix(seed, record.vertex_count);
    seed = mix(seed, float_bits(record.x));
    seed = mix(seed, float_bits(record.y));
    seed = mix(seed, float_bits(record.width));
    seed = mix(seed, float_bits(record.height));
    for (const float radius : record.radii) {
        seed = mix(seed, float_bits(radius));
    }
    for (const rendering::gpu::clip::ClipVertex& vertex : clip.vertices) {
        seed = mix(seed, float_bits(vertex.x));
        seed = mix(seed, float_bits(vertex.y));
    }
    return seed;
}

void replay_paint_ops(const std::vector<PaintOp>& ops,
                      const std::vector<GradientPayload>& gradients, PaintSink& sink) {
    replay_paint_ops(ops, gradients, {}, sink);
}

void replay_paint_ops(const std::vector<PaintOp>& ops,
                      const std::vector<GradientPayload>& gradients,
                      const std::vector<ShapeClipDraw>& shape_clips, PaintSink& sink) {
    replay_paint_ops(ops, gradients, shape_clips, {}, sink);
}

PaintCache::PaintCache(PaintCacheConfig config)
    : config_(config) {}

bool PaintCache::enabled() const {
    return config_.max_entries > 0 && config_.max_bytes > 0 && enabled_;
}

void PaintCache::set_enabled(bool enabled) {
    enabled_ = enabled;
}

void PaintCache::note_bypass() {
    ++counters_.bypasses;
}

void PaintCache::note_miss() {
    ++counters_.misses;
}

const PaintRecord* PaintCache::find(const PaintCacheSignature& signature,
                                    const std::optional<PaintData>& payload) {
    if (!enabled()) {
        ++counters_.misses;
        return nullptr;
    }
    const auto found = entries_.find(signature.node);
    if (found == entries_.end() || !same_paint_signature(found->second.key->signature, signature) ||
        !(found->second.key->payload == payload)) {
        ++counters_.misses;
        return nullptr;
    }
    // Most-recently-used sits at the back; a hit only splices the list node (no allocation).
    lru_.splice(lru_.end(), lru_, found->second.lru);
    ++counters_.hits;
    const PaintRecord& record = found->second.record;
    counters_.replayed_draws += record.ops.size() + (record.pushed_clip ? 1 : 0) +
                                (record.pushed_shape_clip ? 1 : 0) +
                                (record.pushed_transform ? 1 : 0) + (record.pushed_layer ? 1 : 0);
    return &record;
}

void PaintCache::insert(PaintCacheSignature signature, const std::optional<PaintData>& payload,
                        PaintRecord record) {
    if (!enabled()) {
        return;
    }
    const NodeId node = signature.node;
    if (const auto existing = entries_.find(node); existing != entries_.end()) {
        bytes_ -= existing->second.key->bytes;
        lru_.erase(existing->second.lru);
        entries_.erase(existing);
    }

    const std::size_t bytes = entry_bytes(signature, payload, record);
    const std::size_t calls = record.ops.size() + (record.pushed_clip ? 1 : 0) +
                              (record.pushed_shape_clip ? 1 : 0) +
                              (record.pushed_transform ? 1 : 0) + (record.pushed_layer ? 1 : 0);
    // Evict until it fits both budgets; an oversized entry is simply not stored.
    while (!entries_.empty() &&
           (entries_.size() + 1 > config_.max_entries || bytes_ + bytes > config_.max_bytes)) {
        evict_one();
    }
    if (entries_.size() + 1 > config_.max_entries || bytes_ + bytes > config_.max_bytes) {
        return;
    }

    Entry entry;
    entry.key = std::make_unique<EntryKey>();
    entry.key->signature = std::move(signature);
    entry.key->payload = payload;
    entry.record = std::move(record);
    entry.key->bytes = bytes;

    lru_.push_back(node);
    entry.lru = std::prev(lru_.end());
    bytes_ += bytes;
    entries_.emplace(node, std::move(entry));
    counters_.recorded_draws += calls;
}

void PaintCache::erase(NodeId node) {
    const auto found = entries_.find(node);
    if (found == entries_.end()) {
        return;
    }
    bytes_ -= found->second.key->bytes;
    lru_.erase(found->second.lru);
    entries_.erase(found);
}

void PaintCache::invalidate() {
    ++counters_.invalidations;
    clear();
}

void PaintCache::clear() {
    entries_.clear();
    lru_.clear();
    retained_owners_.clear();
    bytes_ = 0;
}

void PaintCache::evict_one() {
    if (lru_.empty()) {
        return;
    }
    const NodeId victim = lru_.front();
    lru_.pop_front();
    if (const auto found = entries_.find(victim); found != entries_.end()) {
        bytes_ -= found->second.key->bytes;
        entries_.erase(found);
    }
    ++counters_.evictions;
}

std::size_t PaintCache::entry_bytes(const PaintCacheSignature& /*signature*/,
                                    const std::optional<PaintData>& payload,
                                    const PaintRecord& record) {
    std::size_t bytes = sizeof(Entry) + sizeof(EntryKey) + sizeof(NodeId) + 2 * sizeof(void*);
    bytes += record.ops.capacity() * sizeof(PaintOp);
    // The gradient side table (#731), charged at its own element size.
    bytes += record.gradient_capacity() * sizeof(GradientPayload);
    bytes += record.shape_clip_capacity() * sizeof(ShapeClipDraw);
    {
        const auto& paths = record.paths();
        bytes += sizeof(PaintPathTable);
        for (const auto& segments : paths) {
            bytes += sizeof(segments) + segments.capacity() * sizeof(rendering::path::PathSegment);
        }
    }
    for (const ShapeClipDraw& shape : record.shape_clips()) {
        bytes += shape.vertices.capacity() * sizeof(rendering::gpu::clip::ClipVertex);
    }
    bytes += owned_string_bytes(payload);
    for (const PaintOp& op : record.ops) {
        bytes += op_bytes(op);
    }
    return bytes;
}

PaintCacheStats PaintCache::stats() const {
    PaintCacheStats result = counters_;
    result.entries = entries_.size();
    result.bytes = bytes_;
    return result;
}

} // namespace tessera::ui::paint
