// SPDX-License-Identifier: MIT

#include "tessera/stage/scene.hpp"

#include <algorithm>

namespace tessera::stage {

namespace {

constexpr std::uint16_t kGenerationMask = (1U << Handle::kGenerationBits) - 1U;

} // namespace

StageScene::StageScene() {
    // Slot 0 is the root: always alive, identity transform, visible.
    hierarchy_.emplace_back();
    local_.emplace_back();
    world_.emplace_back();
    bounds_.emplace_back();
    flags_.push_back(static_cast<std::uint8_t>(kAlive | kVisible | kEffVisible));
    kind_.push_back(static_cast<std::uint8_t>(Kind::group));
    generation_.push_back(0);
    side_.push_back(kNone);
    names_.emplace_back();
    order_.push_back(0);
    order_valid_ = false;
}

bool StageScene::live(Handle handle) const noexcept {
    if (!handle.valid() || handle.index() >= flags_.size()) {
        return false;
    }
    return (flags_[handle.index()] & kAlive) != 0 &&
           generation_[handle.index()] == handle.generation();
}

bool StageScene::alive(Handle handle) const noexcept {
    return live(handle);
}

Kind StageScene::kind(Handle handle) const noexcept {
    return live(handle) ? static_cast<Kind>(kind_[handle.index()]) : Kind::group;
}

Handle StageScene::parent(Handle handle) const noexcept {
    if (!live(handle) || handle.index() == 0) {
        return {};
    }
    const std::uint32_t p = hierarchy_[handle.index()].parent;
    return Handle::from_parts(p, generation_[p]);
}

std::string_view StageScene::name(Handle handle) const noexcept {
    return live(handle) ? std::string_view(names_[handle.index()]) : std::string_view();
}

void StageScene::children(Handle handle, std::vector<Handle>& out) const {
    out.clear();
    if (!live(handle)) {
        return;
    }
    for (std::uint32_t c = hierarchy_[handle.index()].first_child; c != kNone;
         c = hierarchy_[c].next_sibling) {
        out.push_back(Handle::from_parts(c, generation_[c]));
    }
}

const MeshData* StageScene::mesh_data(Handle handle) const noexcept {
    if (!live(handle) || kind_[handle.index()] != static_cast<std::uint8_t>(Kind::mesh)) {
        return nullptr;
    }
    return &mesh_[side_[handle.index()]];
}

const LightData* StageScene::light_data(Handle handle) const noexcept {
    if (!live(handle) || kind_[handle.index()] != static_cast<std::uint8_t>(Kind::light)) {
        return nullptr;
    }
    return &light_[side_[handle.index()]];
}

void StageScene::link(std::uint32_t slot, std::uint32_t parent, std::size_t index) {
    Hierarchy& h = hierarchy_[slot];
    h.parent = parent;
    h.next_sibling = kNone;
    h.depth = hierarchy_[parent].depth + 1;
    std::uint32_t* link_to = &hierarchy_[parent].first_child;
    for (std::size_t i = 0; i < index && *link_to != kNone; ++i) {
        link_to = &hierarchy_[*link_to].next_sibling;
    }
    h.next_sibling = *link_to;
    *link_to = slot;
}

void StageScene::unlink(std::uint32_t slot) {
    std::uint32_t* link_to = &hierarchy_[hierarchy_[slot].parent].first_child;
    while (*link_to != slot) {
        link_to = &hierarchy_[*link_to].next_sibling;
    }
    *link_to = hierarchy_[slot].next_sibling;
    hierarchy_[slot].next_sibling = kNone;
}

Handle StageScene::create(Kind kind, Handle parent, std::size_t index) {
    std::uint32_t parent_slot = 0;
    if (parent.valid()) {
        if (!live(parent)) {
            return {};
        }
        parent_slot = parent.index();
    }
    std::uint32_t slot = 0;
    if (!free_slots_.empty()) {
        slot = free_slots_.back();
        free_slots_.pop_back();
    } else {
        if (flags_.size() > kMaxObjects) {
            return {};
        }
        slot = static_cast<std::uint32_t>(flags_.size());
        hierarchy_.emplace_back();
        local_.emplace_back();
        world_.emplace_back();
        bounds_.emplace_back();
        flags_.push_back(0);
        kind_.push_back(0);
        generation_.push_back(0);
        side_.push_back(kNone);
        names_.emplace_back();
    }
    hierarchy_[slot] = Hierarchy{};
    local_[slot] = Local{};
    world_[slot] = Mat34{};
    bounds_[slot] = Aabb{};
    names_[slot].clear();
    kind_[slot] = static_cast<std::uint8_t>(kind);
    flags_[slot] = static_cast<std::uint8_t>(kAlive | kVisible | kTransformDirty | kGeometryDirty);
    side_[slot] = kNone;
    if (kind == Kind::mesh) {
        if (!free_mesh_.empty()) {
            side_[slot] = free_mesh_.back();
            free_mesh_.pop_back();
            mesh_[side_[slot]] = MeshData{};
        } else {
            side_[slot] = static_cast<std::uint32_t>(mesh_.size());
            mesh_.emplace_back();
        }
    } else if (kind == Kind::light) {
        if (!free_light_.empty()) {
            side_[slot] = free_light_.back();
            free_light_.pop_back();
            light_[side_[slot]] = LightData{};
        } else {
            side_[slot] = static_cast<std::uint32_t>(light_.size());
            light_.emplace_back();
        }
    }
    link(slot, parent_slot, index);
    ++live_count_;
    order_valid_ = false;
    bvh_valid_ = false;
    mark(static_cast<std::uint8_t>(Domain::structure) |
         static_cast<std::uint8_t>(Domain::transform));
    return Handle::from_parts(slot, generation_[slot]);
}

void StageScene::release_slot(std::uint32_t slot) {
    if (kind_[slot] == static_cast<std::uint8_t>(Kind::mesh)) {
        free_mesh_.push_back(side_[slot]);
    } else if (kind_[slot] == static_cast<std::uint8_t>(Kind::light)) {
        free_light_.push_back(side_[slot]);
    }
    flags_[slot] = 0;
    generation_[slot] = static_cast<std::uint16_t>((generation_[slot] + 1U) & kGenerationMask);
    free_slots_.push_back(slot);
    --live_count_;
}

bool StageScene::remove(Handle handle) {
    if (!live(handle) || handle.index() == 0) {
        return false;
    }
    const std::uint32_t top = handle.index();
    unlink(top);
    // Release the subtree, children first being irrelevant: only the slots matter.
    std::vector<std::uint32_t> stack{top};
    while (!stack.empty()) {
        const std::uint32_t slot = stack.back();
        stack.pop_back();
        for (std::uint32_t c = hierarchy_[slot].first_child; c != kNone;
             c = hierarchy_[c].next_sibling) {
            stack.push_back(c);
        }
        release_slot(slot);
    }
    order_valid_ = false;
    bvh_valid_ = false;
    mark(static_cast<std::uint8_t>(Domain::structure));
    return true;
}

bool StageScene::reparent(Handle handle, Handle new_parent, std::size_t index) {
    if (!live(handle) || handle.index() == 0) {
        return false;
    }
    std::uint32_t target = 0;
    if (new_parent.valid()) {
        if (!live(new_parent)) {
            return false;
        }
        target = new_parent.index();
    }
    for (std::uint32_t up = target; up != kNone; up = hierarchy_[up].parent) {
        if (up == handle.index()) {
            return false; // would make the object its own ancestor
        }
    }
    unlink(handle.index());
    link(handle.index(), target, index);
    flags_[handle.index()] = static_cast<std::uint8_t>(flags_[handle.index()] | kTransformDirty);
    order_valid_ = false;
    bvh_valid_ = false;
    mark(static_cast<std::uint8_t>(Domain::structure) |
         static_cast<std::uint8_t>(Domain::transform));
    return true;
}

bool StageScene::set_name(Handle handle, std::string_view name) {
    if (!live(handle)) {
        return false;
    }
    names_[handle.index()].assign(name);
    return true;
}

void StageScene::set_camera(const Camera& camera) noexcept {
    camera_ = camera;
    mark(static_cast<std::uint8_t>(Domain::camera));
}

void StageScene::set_background(const std::array<float, 4>& rgba) noexcept {
    background_ = rgba;
    mark(static_cast<std::uint8_t>(Domain::camera));
}

std::uint8_t StageScene::take_dirty() noexcept {
    const std::uint8_t out = dirty_;
    dirty_ = 0;
    return out;
}

bool StageScene::set(Handle handle, Field field, const FieldValue& value) {
    if (!live(handle) || handle.index() == 0) {
        return false;
    }
    const std::uint32_t slot = handle.index();
    const Kind k = static_cast<Kind>(kind_[slot]);
    const auto transform_dirty = [&] {
        flags_[slot] = static_cast<std::uint8_t>(flags_[slot] | kTransformDirty);
        mark(static_cast<std::uint8_t>(Domain::transform));
        bvh_valid_ = false;
        return true;
    };
    const auto geometry_dirty = [&] {
        flags_[slot] = static_cast<std::uint8_t>(flags_[slot] | kGeometryDirty);
        mark(static_cast<std::uint8_t>(Domain::geometry));
        bvh_valid_ = false;
        return true;
    };
    switch (field) {
    case Field::position:
        local_[slot].position = {value.f[0], value.f[1], value.f[2]};
        return transform_dirty();
    case Field::rotation:
        local_[slot].rotation = quat_from_euler_xyz({value.f[0], value.f[1], value.f[2]});
        return transform_dirty();
    case Field::quaternion:
        local_[slot].rotation = normalized(Quat{value.f[0], value.f[1], value.f[2], value.f[3]});
        return transform_dirty();
    case Field::scale:
        local_[slot].scale = {value.f[0], value.f[1], value.f[2]};
        return transform_dirty();
    case Field::visible:
        flags_[slot] = static_cast<std::uint8_t>(value.u != 0 ? (flags_[slot] | kVisible)
                                                              : (flags_[slot] & ~kVisible));
        return transform_dirty();
    case Field::geometry_kind:
        if (k != Kind::mesh || value.u > static_cast<std::uint32_t>(GeometryKind::plane)) {
            return false;
        }
        mesh_[side_[slot]].geometry = static_cast<GeometryKind>(value.u);
        return geometry_dirty();
    case Field::geometry_size:
        if (k != Kind::mesh) {
            return false;
        }
        mesh_[side_[slot]].size = {value.f[0], value.f[1], value.f[2]};
        return geometry_dirty();
    case Field::material_kind:
        if (k != Kind::mesh || value.u > static_cast<std::uint32_t>(MaterialKind::standard)) {
            return false;
        }
        mesh_[side_[slot]].material = static_cast<MaterialKind>(value.u);
        mark(static_cast<std::uint8_t>(Domain::material));
        return true;
    case Field::color:
        if (k == Kind::mesh) {
            mesh_[side_[slot]].color = value.f;
            mark(static_cast<std::uint8_t>(Domain::material));
            return true;
        }
        if (k == Kind::light) {
            light_[side_[slot]].color = {value.f[0], value.f[1], value.f[2]};
            mark(static_cast<std::uint8_t>(Domain::light));
            return true;
        }
        return false;
    case Field::light_kind:
        if (k != Kind::light || value.u > static_cast<std::uint32_t>(LightKind::point)) {
            return false;
        }
        light_[side_[slot]].kind = static_cast<LightKind>(value.u);
        mark(static_cast<std::uint8_t>(Domain::light));
        return true;
    case Field::intensity:
        if (k != Kind::light) {
            return false;
        }
        light_[side_[slot]].intensity = value.f[0];
        mark(static_cast<std::uint8_t>(Domain::light));
        return true;
    case Field::metalness:
    case Field::roughness:
        if (k != Kind::mesh) {
            return false;
        }
        (field == Field::metalness ? mesh_[side_[slot]].metalness : mesh_[side_[slot]].roughness) =
            value.f[0];
        mark(static_cast<std::uint8_t>(Domain::material));
        return true;
    case Field::ground_color:
        if (k != Kind::light) {
            return false;
        }
        light_[side_[slot]].ground = {value.f[0], value.f[1], value.f[2]};
        mark(static_cast<std::uint8_t>(Domain::light));
        return true;
    }
    return false;
}

} // namespace tessera::stage
