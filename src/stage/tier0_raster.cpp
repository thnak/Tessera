// SPDX-License-Identifier: MIT

#include "tessera/diagnostics/trace.hpp"
#include "tessera/stage/tier0.hpp"
#include "tier0_mesh.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tessera::stage {

std::uint64_t Image::hash() const noexcept {
    std::uint64_t h = 14695981039346656037ULL;
    for (const std::uint8_t b : rgba) {
        h = (h ^ b) * 1099511628211ULL;
    }
    return h;
}

namespace {

struct Shaded {
    std::array<std::int64_t, 3> x{};
    std::array<std::int64_t, 3> y{};
    float depth = 0.0F;
    std::array<std::uint8_t, 4> color{};
};

std::uint8_t encode(float linear) noexcept {
    const float c = std::clamp(linear, 0.0F, 1.0F);
    // Gamma 2.0: sqrt is exact in IEEE arithmetic, unlike a pow-based sRGB curve.
    return static_cast<std::uint8_t>(std::floor(std::sqrt(c) * 255.0F + 0.5F));
}

struct Lights {
    bool any = false;
    std::array<float, 3> ambient{};
    std::vector<const LightData*> hemispheres;
    std::vector<std::pair<Vec3, const LightData*>> directional; // direction towards the light
    std::vector<std::pair<Vec3, const LightData*>> point;       // world position
};

Lights gather_lights(const StageScene& scene) {
    Lights lights;
    std::vector<Handle> handles;
    scene.collect(Kind::light, handles);
    for (const Handle h : handles) {
        if (!scene.visible(h)) {
            continue;
        }
        const LightData* l = scene.light_data(h);
        Mat34 w;
        if (l == nullptr || !scene.world_transform(h, w)) {
            continue;
        }
        const Vec3 pos{w.m[3], w.m[7], w.m[11]};
        lights.any = true;
        switch (l->kind) {
        case LightKind::ambient:
            for (int i = 0; i < 3; ++i) {
                lights.ambient[i] += l->color[i] * l->intensity;
            }
            break;
        case LightKind::hemisphere:
            lights.hemispheres.push_back(l);
            break;
        case LightKind::directional:
            lights.directional.emplace_back(normalized(pos), l);
            break;
        case LightKind::point:
            lights.point.emplace_back(pos, l);
            break;
        }
    }
    return lights;
}

std::array<float, 3> shade(const Lights& lights, const MeshData& mesh, Vec3 normal, Vec3 centroid,
                           Vec3 to_eye) {
    const std::array<float, 3> albedo{mesh.color[0], mesh.color[1], mesh.color[2]};
    if (mesh.material == MaterialKind::basic) {
        return albedo;
    }
    std::array<float, 3> lit{};
    if (!lights.any) {
        // No lights: a headlight keeps the faces of a solid apart.
        const float k = 0.35F + 0.65F * std::max(0.0F, dot(normal, to_eye));
        lit = {k, k, k};
    } else {
        lit = lights.ambient;
        for (const LightData* h : lights.hemispheres) {
            const float t = 0.5F + 0.5F * normal.y;
            for (int i = 0; i < 3; ++i) {
                lit[i] += (h->ground[i] + (h->color[i] - h->ground[i]) * t) * h->intensity;
            }
        }
        for (const auto& [dir, l] : lights.directional) {
            const float k = std::max(0.0F, dot(normal, dir)) * l->intensity;
            for (int i = 0; i < 3; ++i) {
                lit[i] += l->color[i] * k;
            }
        }
        for (const auto& [pos, l] : lights.point) {
            const float k = std::max(0.0F, dot(normal, normalized(pos - centroid))) * l->intensity;
            for (int i = 0; i < 3; ++i) {
                lit[i] += l->color[i] * k;
            }
        }
    }
    return {albedo[0] * lit[0], albedo[1] * lit[1], albedo[2] * lit[2]};
}

// Edge function in 1/16 pixel units; positive when p is on the inner side of a to b.
std::int64_t edge(std::int64_t ax, std::int64_t ay, std::int64_t bx, std::int64_t by,
                  std::int64_t px, std::int64_t py) noexcept {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

// A pixel exactly on an edge belongs to exactly one of the two triangles that share it: the edge
// directions are opposite in the two (both are oriented the same way), so a direction rule decides.
bool owns_edge(std::int64_t ax, std::int64_t ay, std::int64_t bx, std::int64_t by) noexcept {
    return by > ay || (by == ay && bx > ax);
}

void fill(const Shaded& t, Image& img) {
    const std::int64_t min_x = std::max<std::int64_t>(0, (std::min({t.x[0], t.x[1], t.x[2]}) >> 4));
    const std::int64_t max_x =
        std::min<std::int64_t>(img.width - 1, (std::max({t.x[0], t.x[1], t.x[2]}) >> 4) + 1);
    const std::int64_t min_y = std::max<std::int64_t>(0, (std::min({t.y[0], t.y[1], t.y[2]}) >> 4));
    const std::int64_t max_y =
        std::min<std::int64_t>(img.height - 1, (std::max({t.y[0], t.y[1], t.y[2]}) >> 4) + 1);
    const bool own0 = owns_edge(t.x[1], t.y[1], t.x[2], t.y[2]);
    const bool own1 = owns_edge(t.x[2], t.y[2], t.x[0], t.y[0]);
    const bool own2 = owns_edge(t.x[0], t.y[0], t.x[1], t.y[1]);
    for (std::int64_t y = min_y; y <= max_y; ++y) {
        for (std::int64_t x = min_x; x <= max_x; ++x) {
            const std::int64_t px = x * 16 + 8;
            const std::int64_t py = y * 16 + 8;
            const std::int64_t w0 = edge(t.x[1], t.y[1], t.x[2], t.y[2], px, py);
            const std::int64_t w1 = edge(t.x[2], t.y[2], t.x[0], t.y[0], px, py);
            const std::int64_t w2 = edge(t.x[0], t.y[0], t.x[1], t.y[1], px, py);
            if ((w0 > 0 || (w0 == 0 && own0)) && (w1 > 0 || (w1 == 0 && own1)) &&
                (w2 > 0 || (w2 == 0 && own2))) {
                const std::size_t i =
                    (static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width) +
                     static_cast<std::size_t>(x)) *
                    4;
                img.rgba[i] = t.color[0];
                img.rgba[i + 1] = t.color[1];
                img.rgba[i + 2] = t.color[2];
                img.rgba[i + 3] = 255;
            }
        }
    }
}

} // namespace

Tier0Status render_tier0(const StageScene& scene, int width, int height, Image& out,
                         Tier0Stats* stats, diagnostics::TraceRecorder* trace) {
    const diagnostics::TraceSpan trace_span(trace, "stage.render",
                                            diagnostics::TraceCategory::Stage);
    Tier0Stats local;
    Tier0Stats& st = stats != nullptr ? *stats : local;
    st = {};
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
        return Tier0Status::invalid_size;
    }
    out.width = width;
    out.height = height;
    const auto& bg = scene.background();
    const std::array<std::uint8_t, 4> clear{encode(bg[0]), encode(bg[1]), encode(bg[2]), 255};
    out.rgba.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    for (std::size_t i = 0; i < out.rgba.size(); i += 4) {
        std::copy(clear.begin(), clear.end(), out.rgba.begin() + static_cast<std::ptrdiff_t>(i));
    }

    const Camera& cam = scene.camera();
    const Mat4 vp = cam.view_projection(static_cast<float>(width) / static_cast<float>(height));
    const Frustum frustum = Frustum::from_view_projection(vp);
    std::vector<Handle> visible;
    scene.cull(frustum, visible);
    std::uint32_t total = 0;
    for (const Handle h : visible) {
        total += detail::triangle_count(scene.mesh_data(h)->geometry);
    }
    st.triangles_submitted = total;
    if (total > tier_budget(Tier::poster).triangles) {
        return Tier0Status::over_budget;
    }

    const Lights lights = gather_lights(scene);
    std::vector<detail::Triangle> tris;
    std::vector<Shaded> shaded;
    shaded.reserve(total);
    const Vec3 eye = cam.position;
    for (const Handle h : visible) {
        const MeshData& mesh = *scene.mesh_data(h);
        Mat34 world;
        if (!scene.world_transform(h, world)) {
            continue;
        }
        tris.clear();
        detail::append_triangles(mesh, world, tris);
        ++st.meshes_drawn;
        for (const detail::Triangle& tri : tris) {
            std::array<std::int64_t, 3> sx{};
            std::array<std::int64_t, 3> sy{};
            float depth = 0.0F;
            bool in_front = true;
            for (int i = 0; i < 3; ++i) {
                const Vec3 p = tri.p[static_cast<std::size_t>(i)];
                const auto& m = vp.m;
                const float cx = m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3];
                const float cy = m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7];
                const float cw = m[12] * p.x + m[13] * p.y + m[14] * p.z + m[15];
                if (cw <= cam.near_plane * 0.5F) {
                    in_front = false;
                    break;
                }
                const float ndc_x = cx / cw;
                const float ndc_y = cy / cw;
                const float px = (ndc_x * 0.5F + 0.5F) * static_cast<float>(width);
                const float py = (1.0F - (ndc_y * 0.5F + 0.5F)) * static_cast<float>(height);
                sx[static_cast<std::size_t>(i)] =
                    static_cast<std::int64_t>(std::floor(px * 16.0F + 0.5F));
                sy[static_cast<std::size_t>(i)] =
                    static_cast<std::int64_t>(std::floor(py * 16.0F + 0.5F));
                depth += cw;
            }
            if (!in_front) {
                continue;
            }
            // Screen y points down, so a counter-clockwise (front) face has a negative signed area.
            const std::int64_t area = edge(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2]);
            if (area == 0) {
                continue;
            }
            Shaded s;
            s.x = sx;
            s.y = sy;
            s.depth = depth / 3.0F;
            Vec3 normal = normalized(cross(tri.p[1] - tri.p[0], tri.p[2] - tri.p[0]));
            if (area > 0 && !tri.double_sided) {
                continue; // facing away
            }
            const Vec3 centroid = (tri.p[0] + tri.p[1] + tri.p[2]) * (1.0F / 3.0F);
            if (tri.double_sided && dot(normal, eye - centroid) < 0.0F) {
                normal = normal * -1.0F;
            }
            const auto c = shade(lights, mesh, normal, centroid, normalized(eye - centroid));
            s.color = {encode(c[0]), encode(c[1]), encode(c[2]), 255};
            // The edge functions need a positive area; a front face has a negative one.
            if (edge(s.x[0], s.y[0], s.x[1], s.y[1], s.x[2], s.y[2]) < 0) {
                std::swap(s.x[1], s.x[2]);
                std::swap(s.y[1], s.y[2]);
            }
            shaded.push_back(s);
        }
    }
    // Painter's order: far to near by mean clip depth, ties in submission order.
    std::stable_sort(shaded.begin(), shaded.end(),
                     [](const Shaded& a, const Shaded& b) { return a.depth > b.depth; });
    for (const Shaded& s : shaded) {
        fill(s, out);
    }
    st.triangles_drawn = static_cast<std::uint32_t>(shaded.size());
    return Tier0Status::projected;
}

std::string describe_scene(const StageScene& scene, std::string_view alt) {
    std::vector<Handle> meshes;
    std::vector<Handle> lights;
    scene.collect(Kind::mesh, meshes);
    scene.collect(Kind::light, lights);
    std::string out(alt);
    out += ". 3D scene with ";
    out += std::to_string(meshes.size());
    out += meshes.size() == 1 ? " object" : " objects";
    out += " and ";
    out += std::to_string(lights.size());
    out += lights.size() == 1 ? " light" : " lights";
    std::string names;
    for (const Handle h : meshes) {
        const std::string_view n = scene.name(h);
        if (!n.empty()) {
            names += names.empty() ? "" : ", ";
            names += n;
        }
    }
    if (!names.empty()) {
        out += ": ";
        out += names;
    }
    out += '.';
    return out;
}

} // namespace tessera::stage
