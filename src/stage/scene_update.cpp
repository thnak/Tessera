// SPDX-License-Identifier: MIT

#include "tessera/diagnostics/trace.hpp"
#include "tessera/stage/scene.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::stage {

namespace {
constexpr float kPi = 3.14159265358979323846F;
} // namespace

Mat4 Camera::projection(float aspect) const noexcept {
    return perspective(fov_y_degrees * (kPi / 180.0F), aspect, near_plane, far_plane);
}

Frustum Frustum::from_view_projection(const Mat4& vp) noexcept {
    // Gribb and Hartmann: each plane is the sum or difference of the last row and another row.
    const auto row = [&](int r, int c) { return vp.m[r * 4 + c]; };
    Frustum f;
    const auto set = [&](int index, int axis, float sign) {
        for (int c = 0; c < 4; ++c) {
            f.planes[index][c] = row(3, c) + sign * row(axis, c);
        }
        const float len = std::sqrt(f.planes[index][0] * f.planes[index][0] +
                                    f.planes[index][1] * f.planes[index][1] +
                                    f.planes[index][2] * f.planes[index][2]);
        if (len > 0.0F) {
            for (float& v : f.planes[index]) {
                v /= len;
            }
        }
    };
    set(0, 0, 1.0F);  // left
    set(1, 0, -1.0F); // right
    set(2, 1, 1.0F);  // bottom
    set(3, 1, -1.0F); // top
    set(4, 2, 1.0F);  // near
    set(5, 2, -1.0F); // far
    return f;
}

bool Frustum::intersects(const Aabb& box) const noexcept {
    for (const auto& p : planes) {
        // The corner furthest along the plane normal: if even it is behind, the box is outside.
        const float x = p[0] >= 0.0F ? box.max.x : box.min.x;
        const float y = p[1] >= 0.0F ? box.max.y : box.min.y;
        const float z = p[2] >= 0.0F ? box.max.z : box.min.z;
        if (p[0] * x + p[1] * y + p[2] * z + p[3] < 0.0F) {
            return false;
        }
    }
    return true;
}

void StageScene::rebuild_order() {
    order_.clear();
    // Iterative preorder: a parent always precedes its children, so the transform sweep is one
    // pass.
    std::vector<std::uint32_t> stack{0};
    while (!stack.empty()) {
        const std::uint32_t slot = stack.back();
        stack.pop_back();
        order_.push_back(slot);
        // Push children in reverse so the first child is visited first.
        const std::size_t mark_size = stack.size();
        for (std::uint32_t c = hierarchy_[slot].first_child; c != kNone;
             c = hierarchy_[c].next_sibling) {
            stack.push_back(c);
        }
        std::reverse(stack.begin() + static_cast<std::ptrdiff_t>(mark_size), stack.end());
    }
    order_valid_ = true;
}

Aabb StageScene::local_bounds(std::uint32_t slot) const noexcept {
    const MeshData& m = mesh_[side_[slot]];
    switch (m.geometry) {
    case GeometryKind::box:
        return {m.size * -0.5F, m.size * 0.5F};
    case GeometryKind::sphere:
        return {{-m.size.x, -m.size.x, -m.size.x}, {m.size.x, m.size.x, m.size.x}};
    case GeometryKind::plane:
        return {{-m.size.x * 0.5F, -m.size.y * 0.5F, 0.0F},
                {m.size.x * 0.5F, m.size.y * 0.5F, 0.0F}};
    case GeometryKind::none:
        break;
    }
    return {};
}

UpdateStats StageScene::update() {
    const diagnostics::TraceSpan trace_span(trace_, "stage.update",
                                            diagnostics::TraceCategory::Stage);
    UpdateStats stats;
    if (!order_valid_) {
        rebuild_order();
    }
    touched_.clear();
    for (const std::uint32_t slot : order_) {
        if (slot == 0) {
            continue;
        }
        const std::uint32_t parent = hierarchy_[slot].parent;
        const bool changed =
            (flags_[slot] & kTransformDirty) != 0 || (flags_[parent] & kChanged) != 0;
        const bool geometry = (flags_[slot] & kGeometryDirty) != 0;
        if (!changed && !geometry) {
            continue;
        }
        touched_.push_back(slot);
        if (changed) {
            const Local& l = local_[slot];
            world_[slot] = multiply(world_[parent], compose(l.position, l.rotation, l.scale));
            const bool own = (flags_[slot] & kVisible) != 0;
            const bool inherited = (flags_[parent] & kEffVisible) != 0;
            flags_[slot] = static_cast<std::uint8_t>(
                own && inherited ? (flags_[slot] | kEffVisible) : (flags_[slot] & ~kEffVisible));
            flags_[slot] = static_cast<std::uint8_t>(flags_[slot] | kChanged);
            ++stats.transforms;
        }
        if (kind_[slot] == static_cast<std::uint8_t>(Kind::mesh)) {
            bounds_[slot] = transform_aabb(world_[slot], local_bounds(slot));
            ++stats.bounds;
        }
    }
    for (const std::uint32_t slot : touched_) {
        flags_[slot] = static_cast<std::uint8_t>(flags_[slot] &
                                                 ~(kChanged | kTransformDirty | kGeometryDirty));
    }
    if (!touched_.empty()) {
        bvh_valid_ = false;
    }
    return stats;
}

bool StageScene::world_transform(Handle handle, Mat34& out) const noexcept {
    if (!live(handle)) {
        return false;
    }
    out = world_[handle.index()];
    return true;
}

bool StageScene::world_bounds(Handle handle, Aabb& out) const noexcept {
    if (!live(handle) || kind_[handle.index()] != static_cast<std::uint8_t>(Kind::mesh)) {
        return false;
    }
    out = bounds_[handle.index()];
    return true;
}

bool StageScene::visible(Handle handle) const noexcept {
    return live(handle) && (flags_[handle.index()] & kEffVisible) != 0;
}

bool StageScene::local_position(Handle handle, Vec3& out) const noexcept {
    if (!live(handle)) {
        return false;
    }
    out = local_[handle.index()].position;
    return true;
}

void StageScene::collect(Kind kind, std::vector<Handle>& out) const {
    out.clear();
    std::vector<std::uint32_t> stack{0};
    while (!stack.empty()) {
        const std::uint32_t slot = stack.back();
        stack.pop_back();
        if (slot != 0 && kind_[slot] == static_cast<std::uint8_t>(kind)) {
            out.push_back(Handle::from_parts(slot, generation_[slot]));
        }
        const std::size_t mark_size = stack.size();
        for (std::uint32_t c = hierarchy_[slot].first_child; c != kNone;
             c = hierarchy_[c].next_sibling) {
            stack.push_back(c);
        }
        std::reverse(stack.begin() + static_cast<std::ptrdiff_t>(mark_size), stack.end());
    }
}

void StageScene::cull(const Frustum& frustum, std::vector<Handle>& out) const {
    out.clear();
    for (std::uint32_t slot = 1; slot < flags_.size(); ++slot) {
        if ((flags_[slot] & kAlive) == 0 || (flags_[slot] & kEffVisible) == 0 ||
            kind_[slot] != static_cast<std::uint8_t>(Kind::mesh)) {
            continue;
        }
        if (frustum.intersects(bounds_[slot])) {
            out.push_back(Handle::from_parts(slot, generation_[slot]));
        }
    }
}

} // namespace tessera::stage
