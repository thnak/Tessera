// SPDX-License-Identifier: MIT
//
// Manual measurement tool (not a CTest): what a Stage 3D scene costs on the only implemented tier
// today (issue #1855). ADR-126's GPU tiers (the ones that would record GPU commands and submit,
// i.e. what a render thread could move) and a windowed Stage host are design-only; Tier 0
// (`render_tier0`, `src/stage/tier0_raster.cpp`) projects and rasterizes on the CPU. This tool
// measures update() + render_tier0() for a small scene and for the 2,000-triangle budget at a
// window-sized target, so the report has an honest number instead of a guess.

#include "tessera/stage/tier0.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::stage;
using Clock = std::chrono::steady_clock;

constexpr int kWarmup = 2;
constexpr int kIterations = 9;

Handle add_mesh(StageScene& scene, GeometryKind geometry, Vec3 size, Vec3 position,
                std::array<float, 4> color, MaterialKind material = MaterialKind::lambert) {
    const Handle handle = scene.create(Kind::mesh);
    scene.set(handle, Field::geometry_kind,
              FieldValue::integer(static_cast<std::uint32_t>(geometry)));
    scene.set(handle, Field::geometry_size, FieldValue::vec3(size.x, size.y, size.z));
    scene.set(handle, Field::material_kind,
              FieldValue::integer(static_cast<std::uint32_t>(material)));
    scene.set(handle, Field::color, FieldValue::vec4(color[0], color[1], color[2], color[3]));
    scene.set(handle, Field::position, FieldValue::vec3(position.x, position.y, position.z));
    return handle;
}

void add_light(StageScene& scene, LightKind kind, Vec3 position, float intensity) {
    const Handle handle = scene.create(Kind::light);
    scene.set(handle, Field::light_kind, FieldValue::integer(static_cast<std::uint32_t>(kind)));
    scene.set(handle, Field::position, FieldValue::vec3(position.x, position.y, position.z));
    scene.set(handle, Field::intensity, FieldValue::scalar(intensity));
    if (kind == LightKind::hemisphere) {
        scene.set(handle, Field::color, FieldValue::vec3(1, 1, 1));
        scene.set(handle, Field::ground_color, FieldValue::vec3(0.1F, 0.1F, 0.2F));
    }
}

Camera default_camera() {
    Camera camera;
    camera.position = {3, 2, 4};
    camera.fov_y_degrees = 45;
    return camera;
}

StageScene sphere_scene() {
    StageScene scene;
    scene.set_camera(default_camera());
    scene.set_background({0.02F, 0.02F, 0.04F, 1.0F});
    add_mesh(scene, GeometryKind::sphere, {1.5F, 0, 0}, {0, 0, 0}, {0.8F, 0.2F, 0.2F, 1.0F});
    add_light(scene, LightKind::hemisphere, {0, 0, 0}, 0.4F);
    add_light(scene, LightKind::directional, {5, 8, 3}, 1.5F);
    return scene;
}

StageScene budget_scene() {
    StageScene scene;
    Camera camera;
    camera.position = {0, 0, 12};
    camera.fov_y_degrees = 60;
    scene.set_camera(camera);
    scene.set_background({0.02F, 0.02F, 0.04F, 1.0F});
    // 166 boxes x 12 triangles = 1,992 triangles, just under the 2,000-triangle Tier 0 budget.
    for (int row = 0; row < 10; ++row) {
        for (int column = 0; column < 16; ++column) {
            const auto index = static_cast<std::size_t>(row * 16 + column);
            if (index >= 166) {
                break;
            }
            const float x = static_cast<float>(column - 8) * 0.9F;
            const float y = static_cast<float>(row - 5) * 0.9F;
            const float c = static_cast<float>((row + column) % 5) * 0.2F;
            add_mesh(scene, GeometryKind::box, {0.4F, 0.4F, 0.4F}, {x, y, 0},
                     {0.3F + c, 0.4F, 0.8F - c, 1.0F}, MaterialKind::basic);
        }
    }
    add_light(scene, LightKind::directional, {4, 7, 9}, 1.2F);
    return scene;
}

double percentile(const std::vector<double>& sorted, double fraction) {
    if (sorted.empty()) {
        return 0.0;
    }
    const auto index = static_cast<std::size_t>(fraction * static_cast<double>(sorted.size() - 1));
    return sorted[index];
}

void measure(std::string_view name, StageScene scene, int width, int height) {
    Image image;
    Tier0Stats stats;
    const Tier0Status status = render_tier0(scene, width, height, image, &stats);
    for (int i = 0; i < kWarmup; ++i) {
        scene.update();
        (void)render_tier0(scene, width, height, image, &stats);
    }
    std::vector<double> times;
    times.reserve(kIterations);
    for (int i = 0; i < kIterations; ++i) {
        const auto begin = Clock::now();
        scene.update();
        (void)render_tier0(scene, width, height, image, &stats);
        times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
    }
    std::sort(times.begin(), times.end());
    std::printf("%-24s %4dx%-4d %s triangles=%u drawn=%u p50=%.3f p95=%.3f ms (CPU Tier 0)\n",
                std::string(name).c_str(), width, height,
                status == Tier0Status::projected ? "ok" : "over-budget", stats.triangles_submitted,
                stats.triangles_drawn, percentile(times, 0.5), percentile(times, 0.95));
}

} // namespace

int main() {
    // The Stage module today has no GPU renderer and no window host (ADR-126 slices 3+ are design
    // only); this measures the CPU projection that exists, including scene update() per frame.
    measure("single sphere", sphere_scene(), 64, 64);
    measure("single sphere", sphere_scene(), 1280, 800);
    measure("budget (166 boxes)", budget_scene(), 64, 64);
    measure("budget (166 boxes)", budget_scene(), 1280, 800);
    return 0;
}
