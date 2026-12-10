// SPDX-License-Identifier: MIT

#include "tessera/stage/scene.hpp"

#include <cstdio>
#include <initializer_list>

namespace tessera::stage {

namespace {

// %g with six digits is exact enough to tell two scenes apart and prints the same on every platform
// for the values a scene holds.
void num(std::string& out, double v) {
    std::array<char, 40> buf{};
    const int n = std::snprintf(buf.data(), buf.size(), "%g", v);
    if (n > 0) {
        out.append(buf.data(), static_cast<std::size_t>(n) < buf.size()
                                   ? static_cast<std::size_t>(n)
                                   : buf.size() - 1);
    }
}

void field(std::string& out, const char* label, std::initializer_list<double> values) {
    out += label;
    out += '(';
    bool first = true;
    for (const double v : values) {
        if (!first) {
            out += ',';
        }
        first = false;
        num(out, v);
    }
    out += ')';
}

const char* kind_name(Kind k) {
    switch (k) {
    case Kind::group:
        return "group";
    case Kind::mesh:
        return "mesh";
    case Kind::light:
        return "light";
    }
    return "?";
}

const char* geometry_name(GeometryKind k) {
    switch (k) {
    case GeometryKind::none:
        return "none";
    case GeometryKind::box:
        return "box";
    case GeometryKind::sphere:
        return "sphere";
    case GeometryKind::plane:
        return "plane";
    }
    return "?";
}

const char* material_name(MaterialKind k) {
    switch (k) {
    case MaterialKind::basic:
        return "basic";
    case MaterialKind::lambert:
        return "lambert";
    case MaterialKind::standard:
        return "standard";
    }
    return "?";
}

const char* light_name(LightKind k) {
    switch (k) {
    case LightKind::ambient:
        return "ambient";
    case LightKind::hemisphere:
        return "hemisphere";
    case LightKind::directional:
        return "directional";
    case LightKind::point:
        return "point";
    }
    return "?";
}

} // namespace

std::string StageScene::dump() const {
    std::string out;
    out += "stage objects=";
    num(out, static_cast<double>(live_count_ - 1));
    field(out, "\ncamera pos=", {camera_.position.x, camera_.position.y, camera_.position.z});
    field(out, " target=", {camera_.target.x, camera_.target.y, camera_.target.z});
    out += " fov=";
    num(out, camera_.fov_y_degrees);
    out += " near=";
    num(out, camera_.near_plane);
    out += " far=";
    num(out, camera_.far_plane);
    field(out, "\nbackground=", {background_[0], background_[1], background_[2], background_[3]});
    out += '\n';
    // Depth-first from the root through the sibling lists, so the dump does not depend on the
    // cached order and children print in their declared order.
    struct Frame {
        std::uint32_t slot;
        std::uint32_t depth;
    };
    std::vector<Frame> stack;
    std::vector<std::uint32_t> kids;
    const auto push_children = [&](std::uint32_t slot, std::uint32_t depth) {
        kids.clear();
        for (std::uint32_t c = hierarchy_[slot].first_child; c != kNone;
             c = hierarchy_[c].next_sibling) {
            kids.push_back(c);
        }
        for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
            stack.push_back({*it, depth});
        }
    };
    push_children(0, 0);
    while (!stack.empty()) {
        const Frame f = stack.back();
        stack.pop_back();
        const std::uint32_t s = f.slot;
        out.append(static_cast<std::size_t>(f.depth) * 2, ' ');
        std::array<char, 48> head{};
        const int hn = std::snprintf(head.data(), head.size(), "h=%08x ",
                                     Handle::from_parts(s, generation_[s]).raw());
        out.append(head.data(), static_cast<std::size_t>(hn));
        out += kind_name(static_cast<Kind>(kind_[s]));
        out += " name=\"";
        out += names_[s];
        out += "\"";
        const Local& l = local_[s];
        field(out, " pos=", {l.position.x, l.position.y, l.position.z});
        field(out, " quat=", {l.rotation.x, l.rotation.y, l.rotation.z, l.rotation.w});
        field(out, " scale=", {l.scale.x, l.scale.y, l.scale.z});
        out += (flags_[s] & kVisible) != 0 ? " visible=1" : " visible=0";
        if (kind_[s] == static_cast<std::uint8_t>(Kind::mesh)) {
            const MeshData& m = mesh_[side_[s]];
            out += " geometry=";
            out += geometry_name(m.geometry);
            field(out, " size=", {m.size.x, m.size.y, m.size.z});
            out += " material=";
            out += material_name(m.material);
            field(out, " color=", {m.color[0], m.color[1], m.color[2], m.color[3]});
            field(out, " pbr=", {m.metalness, m.roughness});
        } else if (kind_[s] == static_cast<std::uint8_t>(Kind::light)) {
            const LightData& m = light_[side_[s]];
            out += " light=";
            out += light_name(m.kind);
            field(out, " color=", {m.color[0], m.color[1], m.color[2]});
            field(out, " ground=", {m.ground[0], m.ground[1], m.ground[2]});
            out += " intensity=";
            num(out, m.intensity);
        }
        out += '\n';
        push_children(s, f.depth + 1);
    }
    return out;
}

} // namespace tessera::stage
