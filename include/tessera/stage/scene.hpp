// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/stage/math.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::diagnostics {
class TraceRecorder;
}

// The Stage scene core (ADR-126 slice 0, docs/design/stage/scene-and-elements.md section 2): a
// retained scene of generation-checked handles over flat storage, a linear world-transform sweep,
// world bounds, dirty domains, frustum culling, ray picking (linear reference and a BVH) and a
// canonical text dump. CPU only; nothing here knows the RHI, a window or the 2D scene graph.

namespace tessera::stage {

// A 32-bit object name: 20 bits of slot index and 12 bits of generation. A handle to a removed
// object fails the generation check and is rejected, never dereferenced.
class Handle {
public:
    static constexpr std::uint32_t kIndexBits = 20;
    static constexpr std::uint32_t kGenerationBits = 12;
    static constexpr std::uint32_t kIndexMask = (1U << kIndexBits) - 1U;
    static constexpr std::uint32_t kInvalidRaw = 0xFFFFFFFFU;

    constexpr Handle() noexcept = default;
    [[nodiscard]] static constexpr Handle from_parts(std::uint32_t index,
                                                     std::uint32_t generation) noexcept {
        return Handle((generation << kIndexBits) | (index & kIndexMask));
    }
    [[nodiscard]] static constexpr Handle from_raw(std::uint32_t raw) noexcept {
        return Handle(raw);
    }

    [[nodiscard]] constexpr bool valid() const noexcept {
        return raw_ != kInvalidRaw;
    }
    [[nodiscard]] constexpr std::uint32_t index() const noexcept {
        return raw_ & kIndexMask;
    }
    [[nodiscard]] constexpr std::uint32_t generation() const noexcept {
        return raw_ >> kIndexBits;
    }
    [[nodiscard]] constexpr std::uint32_t raw() const noexcept {
        return raw_;
    }
    friend constexpr bool operator==(Handle a, Handle b) noexcept = default;

private:
    explicit constexpr Handle(std::uint32_t raw) noexcept
        : raw_(raw) {}
    std::uint32_t raw_ = kInvalidRaw;
};

enum class Kind : std::uint8_t { group, mesh, light };
enum class GeometryKind : std::uint8_t { none, box, sphere, plane };
enum class MaterialKind : std::uint8_t { basic, lambert, standard };
enum class LightKind : std::uint8_t { ambient, hemisphere, directional, point };

// One bit per dirty domain (design section 2.2). The scene summary answers "did anything change"
// with one comparison.
enum class Domain : std::uint8_t {
    structure = 1,
    transform = 2,
    material = 4,
    geometry = 8,
    light = 16,
    camera = 32,
};

// The typed fields of the command API: set(handle, field, value).
enum class Field : std::uint8_t {
    position,      // vec3
    rotation,      // vec3, Euler XYZ radians
    quaternion,    // vec4 (x, y, z, w)
    scale,         // vec3
    visible,       // integer 0 or 1
    geometry_kind, // integer (GeometryKind), mesh only
    geometry_size, // vec3: box size, sphere radius in x, plane width and height in x and y
    material_kind, // integer (MaterialKind), mesh only
    color,         // vec4 linear RGBA (mesh) or rgb (light)
    light_kind,    // integer (LightKind), light only
    intensity,     // scalar in x, light only
    ground_color,  // vec3, hemisphere light only
    metalness,     // scalar in x, mesh only
    roughness,     // scalar in x, mesh only
};

struct FieldValue {
    std::array<float, 4> f{};
    std::uint32_t u = 0;
    [[nodiscard]] static FieldValue vec3(float x, float y, float z) noexcept {
        return {{x, y, z, 0}, 0};
    }
    [[nodiscard]] static FieldValue vec4(float x, float y, float z, float w) noexcept {
        return {{x, y, z, w}, 0};
    }
    [[nodiscard]] static FieldValue scalar(float x) noexcept {
        return {{x, 0, 0, 0}, 0};
    }
    [[nodiscard]] static FieldValue integer(std::uint32_t v) noexcept {
        return {{}, v};
    }
};

struct MeshData {
    GeometryKind geometry = GeometryKind::none;
    MaterialKind material = MaterialKind::standard;
    Vec3 size{1.0F, 1.0F, 1.0F};
    std::array<float, 4> color{1.0F, 1.0F, 1.0F, 1.0F};
    float metalness = 0.0F;
    float roughness = 1.0F;
};

struct LightData {
    LightKind kind = LightKind::directional;
    std::array<float, 3> color{1.0F, 1.0F, 1.0F};
    std::array<float, 3> ground{0.0F, 0.0F, 0.0F};
    float intensity = 1.0F;
};

struct Camera {
    Vec3 position{0.0F, 0.0F, 5.0F};
    Vec3 target{};
    Vec3 up{0.0F, 1.0F, 0.0F};
    float fov_y_degrees = 50.0F;
    float near_plane = 0.1F;
    float far_plane = 100.0F;

    [[nodiscard]] Mat4 view() const noexcept {
        return look_at(position, target, up);
    }
    [[nodiscard]] Mat4 projection(float aspect) const noexcept;
    [[nodiscard]] Mat4 view_projection(float aspect) const noexcept {
        return multiply(projection(aspect), view());
    }
};

// Six planes (inside is dot(n, p) + d >= 0), extracted from a view-projection matrix.
struct Frustum {
    std::array<std::array<float, 4>, 6> planes{};
    [[nodiscard]] static Frustum from_view_projection(const Mat4& vp) noexcept;
    // Conservative: false only when the box is fully outside one plane.
    [[nodiscard]] bool intersects(const Aabb& box) const noexcept;
};

struct RayHit {
    Handle handle{};
    float distance = 0.0F; // in units of the ray direction length
    Vec3 point{};
    Vec3 normal{};
};

struct UpdateStats {
    std::uint32_t transforms = 0; // world matrices recomputed
    std::uint32_t bounds = 0;     // world boxes recomputed
};

class StageScene {
public:
    static constexpr std::size_t kAppend = static_cast<std::size_t>(-1);
    static constexpr std::size_t kMaxObjects = (1U << Handle::kIndexBits) - 1U;

    StageScene();

    // The implicit root every top-level object hangs from. It cannot be removed or moved.
    [[nodiscard]] Handle root() const noexcept {
        return Handle::from_parts(0, generation_[0]);
    }

    // An invalid or stale parent means "under the root". Returns an invalid handle when the parent
    // is stale-but-valid-looking (generation mismatch) or the object cap is reached.
    [[nodiscard]] Handle create(Kind kind, Handle parent = {}, std::size_t index = kAppend);
    bool remove(Handle handle);
    bool reparent(Handle handle, Handle new_parent, std::size_t index = kAppend);
    bool set(Handle handle, Field field, const FieldValue& value);
    bool set_name(Handle handle, std::string_view name);

    void set_camera(const Camera& camera) noexcept;
    void set_background(const std::array<float, 4>& rgba) noexcept;
    [[nodiscard]] const Camera& camera() const noexcept {
        return camera_;
    }
    [[nodiscard]] const std::array<float, 4>& background() const noexcept {
        return background_;
    }

    [[nodiscard]] bool alive(Handle handle) const noexcept;
    [[nodiscard]] std::size_t object_count() const noexcept {
        return live_count_;
    }
    [[nodiscard]] Kind kind(Handle handle) const noexcept;
    [[nodiscard]] Handle parent(Handle handle) const noexcept;
    [[nodiscard]] std::string_view name(Handle handle) const noexcept;
    void children(Handle handle, std::vector<Handle>& out) const;
    // Live objects of one kind in hierarchy (parent first) order.
    void collect(Kind kind, std::vector<Handle>& out) const;
    [[nodiscard]] const MeshData* mesh_data(Handle handle) const noexcept;
    [[nodiscard]] const LightData* light_data(Handle handle) const noexcept;

    // Values valid after update(). visible() is the effective visibility (own flag and ancestors).
    [[nodiscard]] bool world_transform(Handle handle, Mat34& out) const noexcept;
    [[nodiscard]] bool world_bounds(Handle handle, Aabb& out) const noexcept;
    [[nodiscard]] bool visible(Handle handle) const noexcept;
    [[nodiscard]] bool local_position(Handle handle, Vec3& out) const noexcept;

    // Recomputes the dirty part of the scene: one linear sweep over the parent-first order in which
    // a subtree is recomputed only when its own transform or an ancestor's changed.
    UpdateStats update();
    // Borrowed tracer for the `stage.update` CPU zone; null (default) costs nothing.
    void set_trace_recorder(diagnostics::TraceRecorder* trace) noexcept {
        trace_ = trace;
    }
    // Domains raised since the last take_dirty(); an unchanged scene returns 0 without work.
    [[nodiscard]] std::uint8_t dirty_summary() const noexcept {
        return dirty_;
    }
    std::uint8_t take_dirty() noexcept;

    // Handles of visible meshes whose world box meets the frustum, in slot order (so the result is
    // the same on every machine). `out` is cleared; its capacity is reused.
    void cull(const Frustum& frustum, std::vector<Handle>& out) const;

    // Nearest hit over visible meshes: a linear scan (the reference) and a BVH over world boxes
    // (rebuilt lazily after a transform, structure or geometry change). Both break distance ties by
    // the lower slot index and return the same result. Call update() first.
    [[nodiscard]] bool raycast_linear(const Ray& ray, RayHit& hit) const;
    [[nodiscard]] bool raycast(const Ray& ray, RayHit& hit);

    // Canonical text of every object and field: the parity artifact of the differential test.
    [[nodiscard]] std::string dump() const;

private:
    diagnostics::TraceRecorder* trace_ = nullptr;
    static constexpr std::uint32_t kNone = 0xFFFFFFFFU;
    static constexpr std::uint8_t kAlive = 1;
    static constexpr std::uint8_t kVisible = 2;
    static constexpr std::uint8_t kEffVisible = 4;
    static constexpr std::uint8_t kTransformDirty = 8;
    static constexpr std::uint8_t kGeometryDirty = 16;
    static constexpr std::uint8_t kChanged = 32;

    struct Hierarchy {
        std::uint32_t parent = kNone;
        std::uint32_t first_child = kNone;
        std::uint32_t next_sibling = kNone;
        std::uint32_t depth = 0;
    };
    struct Local {
        Vec3 position{};
        Quat rotation{};
        Vec3 scale{1.0F, 1.0F, 1.0F};
        std::array<float, 2> pad{}; // pads the record to 48 bytes
    };
    struct BvhNode {
        Aabb box{};
        std::uint32_t left_or_first = 0; // inner: left child (right is left + 1); leaf: first item
        std::uint32_t count = 0;         // 0 for an inner node
    };

    [[nodiscard]] bool live(Handle handle) const noexcept;
    void mark(std::uint8_t domains) noexcept {
        dirty_ = static_cast<std::uint8_t>(dirty_ | domains);
    }
    void link(std::uint32_t slot, std::uint32_t parent, std::size_t index);
    void unlink(std::uint32_t slot);
    void release_slot(std::uint32_t slot);
    void rebuild_order();
    void rebuild_bvh();
    [[nodiscard]] Aabb local_bounds(std::uint32_t slot) const noexcept;
    [[nodiscard]] bool hit_slot(std::uint32_t slot, const Ray& ray, float limit, RayHit& hit) const;
    void raycast_node(std::uint32_t node, const Ray& ray, RayHit& best, bool& found) const;

    std::vector<Hierarchy> hierarchy_;
    std::vector<Local> local_;
    std::vector<Mat34> world_;
    std::vector<Aabb> bounds_;
    std::vector<std::uint8_t> flags_;
    std::vector<std::uint8_t> kind_;
    std::vector<std::uint16_t> generation_;
    std::vector<std::uint32_t> side_; // slot to index in mesh_ or light_
    std::vector<std::string> names_;
    std::vector<MeshData> mesh_;
    std::vector<LightData> light_;
    std::vector<std::uint32_t> free_slots_;
    std::vector<std::uint32_t> free_mesh_;
    std::vector<std::uint32_t> free_light_;
    std::vector<std::uint32_t> order_; // parent-first slot order, rebuilt after a structure change
    std::vector<std::uint32_t> touched_; // slots recomputed by the current sweep
    std::vector<BvhNode> bvh_;
    std::vector<std::uint32_t> bvh_items_;
    bool order_valid_ = false;
    bool bvh_valid_ = false;
    std::size_t live_count_ = 1; // the root
    std::uint8_t dirty_ = 0;
    Camera camera_{};
    std::array<float, 4> background_{0.0F, 0.0F, 0.0F, 1.0F};
};

static_assert(sizeof(Handle) == 4);

} // namespace tessera::stage
