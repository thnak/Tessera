// SPDX-License-Identifier: MIT

#include "tessera/stage/scene.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::stage {

namespace {

constexpr float kInf = std::numeric_limits<float>::infinity();
constexpr std::uint32_t kLeafSize = 2;

// Slab test of a ray against a box; returns the entry distance (or 0 when the origin is inside)
// through `t_min` and whether the ray meets the box within [0, limit].
bool ray_box(const Ray& ray, const Aabb& box, float limit, float& t_min) noexcept {
    float t0 = 0.0F;
    float t1 = limit;
    const float o[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
    const float d[3] = {ray.direction.x, ray.direction.y, ray.direction.z};
    const float lo[3] = {box.min.x, box.min.y, box.min.z};
    const float hi[3] = {box.max.x, box.max.y, box.max.z};
    for (int a = 0; a < 3; ++a) {
        if (d[a] == 0.0F) {
            if (o[a] < lo[a] || o[a] > hi[a]) {
                return false;
            }
            continue;
        }
        const float inv = 1.0F / d[a];
        float near_t = (lo[a] - o[a]) * inv;
        float far_t = (hi[a] - o[a]) * inv;
        if (near_t > far_t) {
            std::swap(near_t, far_t);
        }
        t0 = std::max(t0, near_t);
        t1 = std::min(t1, far_t);
        if (t0 > t1) {
            return false;
        }
    }
    t_min = t0;
    return true;
}

} // namespace

bool StageScene::hit_slot(std::uint32_t slot, const Ray& ray, float limit, RayHit& hit) const {
    Mat34 inv;
    if (!invert(world_[slot], inv)) {
        return false;
    }
    // The local ray keeps the unnormalized direction, so t means the same distance in both spaces.
    const Vec3 o = transform_point(inv, ray.origin);
    const Vec3 d = transform_vector(inv, ray.direction);
    const MeshData& m = mesh_[side_[slot]];
    float t = kInf;
    Vec3 n{};
    switch (m.geometry) {
    case GeometryKind::box: {
        const Aabb box{m.size * -0.5F, m.size * 0.5F};
        float t_in = 0.0F;
        if (!ray_box(Ray{o, d}, box, limit, t_in)) {
            return false;
        }
        t = t_in;
        const Vec3 p = o + d * t;
        // The face whose plane the entry point lies on: the axis with the largest normalized
        // offset.
        const Vec3 half = m.size * 0.5F;
        const float ax = half.x > 0.0F ? std::abs(p.x) / half.x : 0.0F;
        const float ay = half.y > 0.0F ? std::abs(p.y) / half.y : 0.0F;
        const float az = half.z > 0.0F ? std::abs(p.z) / half.z : 0.0F;
        if (ax >= ay && ax >= az) {
            n = {p.x >= 0.0F ? 1.0F : -1.0F, 0.0F, 0.0F};
        } else if (ay >= az) {
            n = {0.0F, p.y >= 0.0F ? 1.0F : -1.0F, 0.0F};
        } else {
            n = {0.0F, 0.0F, p.z >= 0.0F ? 1.0F : -1.0F};
        }
        break;
    }
    case GeometryKind::sphere: {
        const float r = m.size.x;
        const float a = dot(d, d);
        const float b = dot(o, d);
        const float c = dot(o, o) - r * r;
        const float disc = b * b - a * c;
        if (a == 0.0F || disc < 0.0F) {
            return false;
        }
        const float root = std::sqrt(disc);
        t = (-b - root) / a;
        if (t < 0.0F) {
            t = (-b + root) / a;
        }
        if (t < 0.0F) {
            return false;
        }
        n = normalized(o + d * t);
        break;
    }
    case GeometryKind::plane: {
        if (d.z == 0.0F) {
            return false;
        }
        t = -o.z / d.z;
        const Vec3 p = o + d * t;
        if (t < 0.0F || std::abs(p.x) > m.size.x * 0.5F || std::abs(p.y) > m.size.y * 0.5F) {
            return false;
        }
        n = {0.0F, 0.0F, d.z < 0.0F ? 1.0F : -1.0F};
        break;
    }
    case GeometryKind::none:
        return false;
    }
    if (t > limit) {
        return false;
    }
    // A normal transforms by the inverse transpose.
    const auto& im = inv.m;
    const Vec3 nw{im[0] * n.x + im[4] * n.y + im[8] * n.z, im[1] * n.x + im[5] * n.y + im[9] * n.z,
                  im[2] * n.x + im[6] * n.y + im[10] * n.z};
    hit.handle = Handle::from_parts(slot, generation_[slot]);
    hit.distance = t;
    hit.point = ray.origin + ray.direction * t;
    hit.normal = normalized(nw);
    return true;
}

bool StageScene::raycast_linear(const Ray& ray, RayHit& hit) const {
    bool found = false;
    float best = kInf;
    for (std::uint32_t slot = 1; slot < flags_.size(); ++slot) {
        if ((flags_[slot] & kAlive) == 0 || (flags_[slot] & kEffVisible) == 0 ||
            kind_[slot] != static_cast<std::uint8_t>(Kind::mesh)) {
            continue;
        }
        RayHit candidate;
        // A strictly smaller distance wins, so a tie keeps the lower slot (the scan goes up).
        if (hit_slot(slot, ray, best, candidate) && candidate.distance < best) {
            best = candidate.distance;
            hit = candidate;
            found = true;
        }
    }
    return found;
}

void StageScene::rebuild_bvh() {
    bvh_.clear();
    bvh_items_.clear();
    for (std::uint32_t slot = 1; slot < flags_.size(); ++slot) {
        if ((flags_[slot] & kAlive) != 0 && (flags_[slot] & kEffVisible) != 0 &&
            kind_[slot] == static_cast<std::uint8_t>(Kind::mesh)) {
            bvh_items_.push_back(slot);
        }
    }
    bvh_valid_ = true;
    if (bvh_items_.empty()) {
        return;
    }
    struct Range {
        std::uint32_t node;
        std::uint32_t begin;
        std::uint32_t end;
    };
    bvh_.emplace_back();
    std::vector<Range> stack{{0, 0, static_cast<std::uint32_t>(bvh_items_.size())}};
    while (!stack.empty()) {
        const Range r = stack.back();
        stack.pop_back();
        Aabb box = bounds_[bvh_items_[r.begin]];
        Aabb centers{{kInf, kInf, kInf}, {-kInf, -kInf, -kInf}};
        for (std::uint32_t i = r.begin; i < r.end; ++i) {
            const Aabb& b = bounds_[bvh_items_[i]];
            box.min = {std::min(box.min.x, b.min.x), std::min(box.min.y, b.min.y),
                       std::min(box.min.z, b.min.z)};
            box.max = {std::max(box.max.x, b.max.x), std::max(box.max.y, b.max.y),
                       std::max(box.max.z, b.max.z)};
            const Vec3 c = (b.min + b.max) * 0.5F;
            centers.min = {std::min(centers.min.x, c.x), std::min(centers.min.y, c.y),
                           std::min(centers.min.z, c.z)};
            centers.max = {std::max(centers.max.x, c.x), std::max(centers.max.y, c.y),
                           std::max(centers.max.z, c.z)};
        }
        bvh_[r.node].box = box;
        const std::uint32_t count = r.end - r.begin;
        if (count <= kLeafSize) {
            bvh_[r.node].left_or_first = r.begin;
            bvh_[r.node].count = count;
            continue;
        }
        const Vec3 ext = centers.max - centers.min;
        const int axis = ext.x >= ext.y && ext.x >= ext.z ? 0 : (ext.y >= ext.z ? 1 : 2);
        const auto key = [&](std::uint32_t slot) {
            const Aabb& b = bounds_[slot];
            return axis == 0 ? b.min.x + b.max.x
                             : (axis == 1 ? b.min.y + b.max.y : b.min.z + b.max.z);
        };
        const std::uint32_t mid = r.begin + count / 2;
        std::nth_element(bvh_items_.begin() + r.begin, bvh_items_.begin() + mid,
                         bvh_items_.begin() + r.end, [&](std::uint32_t a, std::uint32_t b) {
                             const float ka = key(a);
                             const float kb = key(b);
                             return ka != kb ? ka < kb : a < b;
                         });
        const auto left = static_cast<std::uint32_t>(bvh_.size());
        bvh_.emplace_back();
        bvh_.emplace_back();
        bvh_[r.node].left_or_first = left;
        bvh_[r.node].count = 0;
        stack.push_back({left, r.begin, mid});
        stack.push_back({left + 1, mid, r.end});
    }
}

void StageScene::raycast_node(std::uint32_t node, const Ray& ray, RayHit& best, bool& found) const {
    const BvhNode& n = bvh_[node];
    const float limit = found ? best.distance : kInf;
    float t = 0.0F;
    if (!ray_box(ray, n.box, limit, t)) {
        return;
    }
    if (n.count == 0) {
        raycast_node(n.left_or_first, ray, best, found);
        raycast_node(n.left_or_first + 1, ray, best, found);
        return;
    }
    for (std::uint32_t i = n.left_or_first; i < n.left_or_first + n.count; ++i) {
        const std::uint32_t slot = bvh_items_[i];
        RayHit candidate;
        if (!hit_slot(slot, ray, found ? best.distance : kInf, candidate)) {
            continue;
        }
        // Equal distance: the lower slot wins, which is what the linear scan returns.
        if (!found || candidate.distance < best.distance ||
            (candidate.distance == best.distance && slot < best.handle.index())) {
            best = candidate;
            found = true;
        }
    }
}

bool StageScene::raycast(const Ray& ray, RayHit& hit) {
    if (!bvh_valid_) {
        rebuild_bvh();
    }
    if (bvh_.empty()) {
        return false;
    }
    bool found = false;
    RayHit best;
    raycast_node(0, ray, best, found);
    if (found) {
        hit = best;
    }
    return found;
}

} // namespace tessera::stage
