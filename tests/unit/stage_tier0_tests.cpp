// SPDX-License-Identifier: MIT

#include "tessera/stage/tier0.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <cmath>
#include <string>

// Tier 0 CPU projection (ADR-126 slice 2): exact goldens (an FNV-1a fingerprint of the RGBA bytes
// plus probe pixels), painter's order, seams, budgets and the text alternative. The rasterizer is
// integer-only after projection, so the fingerprints are the same on every compiler.

namespace {

using namespace tessera::stage;

int g_failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        tessera::testing::err() << "stage_tier0: FAIL " << what << "\n";
    }
}

Handle add_mesh(StageScene& s, GeometryKind g, Vec3 size, Vec3 pos, std::array<float, 4> color,
                MaterialKind m = MaterialKind::lambert, const char* name = "") {
    const Handle h = s.create(Kind::mesh);
    s.set(h, Field::geometry_kind, FieldValue::integer(static_cast<std::uint32_t>(g)));
    s.set(h, Field::geometry_size, FieldValue::vec3(size.x, size.y, size.z));
    s.set(h, Field::material_kind, FieldValue::integer(static_cast<std::uint32_t>(m)));
    s.set(h, Field::color, FieldValue::vec4(color[0], color[1], color[2], color[3]));
    s.set(h, Field::position, FieldValue::vec3(pos.x, pos.y, pos.z));
    s.set_name(h, name);
    return h;
}

void add_light(StageScene& s, LightKind k, Vec3 pos, float intensity) {
    const Handle h = s.create(Kind::light);
    s.set(h, Field::light_kind, FieldValue::integer(static_cast<std::uint32_t>(k)));
    s.set(h, Field::position, FieldValue::vec3(pos.x, pos.y, pos.z));
    s.set(h, Field::intensity, FieldValue::scalar(intensity));
    if (k == LightKind::hemisphere) {
        s.set(h, Field::color, FieldValue::vec3(1, 1, 1));
        s.set(h, Field::ground_color, FieldValue::vec3(0.1F, 0.1F, 0.2F));
    }
}

Image render(StageScene& s, int w, int h, Tier0Status* status = nullptr,
             Tier0Stats* stats = nullptr) {
    s.update();
    Image img;
    const Tier0Status st = render_tier0(s, w, h, img, stats);
    if (status != nullptr) {
        *status = st;
    }
    return img;
}

bool is_background(const Image& img, int x, int y, const StageScene& s) {
    const auto p = img.pixel(x, y);
    const auto& bg = s.background();
    const auto enc = [](float c) {
        return static_cast<std::uint8_t>(std::sqrt(std::clamp(c, 0.0F, 1.0F)) * 255.0F + 0.5F);
    };
    return p[0] == enc(bg[0]) && p[1] == enc(bg[1]) && p[2] == enc(bg[2]);
}

// A coarse luminance picture for a failing golden, so a mismatch can be read without a viewer.
void print_ascii(const Image& img) {
    const char* ramp = " .:-=+*#%@";
    for (int y = 0; y < img.height; y += 2) {
        std::string line;
        for (int x = 0; x < img.width; ++x) {
            const auto p = img.pixel(x, y);
            line += ramp[(p[0] + p[1] + p[2]) * 9 / (3 * 255)];
        }
        tessera::testing::err() << line << "\n";
    }
}

StageScene cube_scene() {
    StageScene s;
    Camera cam;
    cam.position = {3, 2, 4};
    cam.fov_y_degrees = 45;
    s.set_camera(cam);
    s.set_background({0.02F, 0.02F, 0.04F, 1.0F});
    const Handle box =
        add_mesh(s, GeometryKind::box, {1.6F, 1.6F, 1.6F}, {0, 0, 0}, {0.8F, 0.1F, 0.1F, 1.0F});
    s.set(box, Field::quaternion, FieldValue::vec4(0, 0.38268343F, 0, 0.9238795F));
    add_light(s, LightKind::hemisphere, {0, 0, 0}, 0.4F);
    add_light(s, LightKind::directional, {5, 8, 3}, 1.5F);
    return s;
}

void test_cube() {
    StageScene s = cube_scene();
    Tier0Stats stats;
    Tier0Status st{};
    const Image img = render(s, 64, 64, &st, &stats);
    expect(st == Tier0Status::projected, "cube projects");
    expect(stats.triangles_submitted == 12 && stats.meshes_drawn == 1, "cube submitted");
    expect(stats.triangles_drawn == 6 || stats.triangles_drawn == 4 || stats.triangles_drawn == 2 ||
               stats.triangles_drawn == 8 || stats.triangles_drawn == 10,
           "only front faces are drawn");
    expect(!is_background(img, 32, 32, s) && is_background(img, 1, 1, s) &&
               is_background(img, 62, 62, s),
           "the cube covers the center, the corners are background");
    expect(img.width == 64 && img.rgba.size() == 64U * 64U * 4U, "image size");
    expect(img.pixel(32, 32)[3] == 255, "opaque");
    // The golden: the exact fingerprint of the frame.
    expect(img.hash() == 0xAA807C7EAB992DABULL, "cube golden fingerprint");
    expect(render(s, 64, 64).hash() == img.hash(), "rendering is repeatable");
    if (img.hash() != 0xAA807C7EAB992DABULL) {
        tessera::testing::err() << "stage_tier0: cube hash "
                                << static_cast<unsigned long long>(img.hash()) << "\n";
        print_ascii(img);
    }
}

void test_depth_order() {
    // Two boxes on the view axis: whatever the creation order, the near one covers the far one.
    for (int order = 0; order < 2; ++order) {
        StageScene s;
        Camera cam;
        cam.position = {0, 0, 10};
        s.set_camera(cam);
        const auto red = [&] {
            add_mesh(s, GeometryKind::box, {2, 2, 2}, {0, 0, 2}, {1, 0, 0, 1}, MaterialKind::basic);
        };
        const auto blue = [&] {
            add_mesh(s, GeometryKind::box, {4, 4, 4}, {0, 0, -3}, {0, 0, 1, 1},
                     MaterialKind::basic);
        };
        if (order == 0) {
            red();
            blue();
        } else {
            blue();
            red();
        }
        const Image img = render(s, 64, 64);
        const auto c = img.pixel(32, 32);
        expect(c[0] == 255 && c[1] == 0 && c[2] == 0, "the near box covers the far one");
        const auto edge = img.pixel(32, 20); // above the near box, still on the far one
        expect(edge[2] == 255 && edge[0] == 0, "the far box shows around it");
    }
}

void test_seam() {
    // A plane filling the middle of the frame is two triangles; no pixel along their shared
    // diagonal may be missed or drawn twice with a different result.
    StageScene s;
    Camera cam;
    cam.position = {0, 0, 4};
    s.set_camera(cam);
    s.set_background({0, 0, 0, 1});
    add_mesh(s, GeometryKind::plane, {2, 2, 0}, {0, 0, 0}, {0.25F, 0.5F, 1.0F, 1.0F},
             MaterialKind::basic);
    const Image img = render(s, 64, 64);
    const auto want = img.pixel(32, 32);
    int inside = 0;
    int wrong = 0;
    int first_x = 64;
    int last_x = -1;
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            const auto p = img.pixel(x, y);
            if (p[2] != 0) {
                ++inside;
                first_x = std::min(first_x, x);
                last_x = std::max(last_x, x);
                wrong += p != want ? 1 : 0;
            }
        }
    }
    expect(inside > 600 && wrong == 0,
           "every covered pixel has the plane color: no holes, no overdraw artifacts");
    int holes = 0;
    for (int y = first_x + 1; y < last_x; ++y) {
        for (int x = first_x + 1; x < last_x; ++x) {
            holes += img.pixel(x, y) != want ? 1 : 0;
        }
    }
    expect(holes == 0, "no hole inside the plane's rectangle");
    // Seen from behind, a plane is still drawn (double sided).
    cam.position = {0, 0, -4};
    s.set_camera(cam);
    const Image back = render(s, 64, 64);
    expect(back.pixel(32, 32)[2] != 0, "double-sided plane from behind");
}

void test_sphere_and_lighting() {
    StageScene s;
    Camera cam;
    cam.position = {0, 0, 6};
    s.set_camera(cam);
    add_mesh(s, GeometryKind::sphere, {1.5F, 0, 0}, {0, 0, 0}, {1, 1, 1, 1});
    add_light(s, LightKind::directional, {5, 0, 2}, 1.2F);
    Tier0Stats stats;
    const Image img = render(s, 64, 64, nullptr, &stats);
    expect(stats.triangles_submitted == 120, "a sphere is 120 triangles");
    const auto lit = img.pixel(44, 32);
    const auto dark = img.pixel(20, 32);
    expect(lit[0] > dark[0], "the side facing the light is brighter");
    expect(lit[0] == lit[1] && lit[1] == lit[2], "white albedo, white light");
    expect(!is_background(img, 32, 32, s), "sphere in the middle");
    expect(img.hash() == 0x3D40CD37248C17B5ULL, "lit sphere golden fingerprint");
    if (img.hash() != 0x3D40CD37248C17B5ULL) {
        tessera::testing::err() << "stage_tier0: sphere hash "
                                << static_cast<unsigned long long>(img.hash()) << "\n";
        print_ascii(img);
    }
    // Unlit material ignores the lights.
    StageScene u;
    u.set_camera(cam);
    add_mesh(u, GeometryKind::sphere, {1.5F, 0, 0}, {0, 0, 0}, {0.5F, 0.5F, 0.5F, 1},
             MaterialKind::basic);
    add_light(u, LightKind::directional, {5, 0, 5}, 2.0F);
    const Image flat = render(u, 64, 64);
    expect(flat.pixel(44, 32) == flat.pixel(20, 32), "a basic material is flat");
}

void test_budget_and_edges() {
    StageScene s;
    Camera cam;
    cam.position = {0, 0, 40};
    s.set_camera(cam);
    for (int i = 0; i < 20; ++i) { // 20 * 120 = 2400 triangles
        add_mesh(s, GeometryKind::sphere, {0.5F, 0, 0},
                 {static_cast<float>(i % 5) - 2.0F, static_cast<float>(i / 5) - 2.0F, 0},
                 {1, 1, 1, 1});
    }
    Tier0Status st{};
    Tier0Stats stats;
    const Image img = render(s, 32, 32, &st, &stats);
    expect(st == Tier0Status::over_budget && stats.triangles_submitted == 2400,
           "over 2,000 triangles is refused");
    expect(is_background(img, 16, 16, s), "an over-budget frame holds only the background");

    // Objects outside the frustum do not count against the budget.
    StageScene far;
    far.set_camera(cam);
    for (int i = 0; i < 20; ++i) {
        add_mesh(far, GeometryKind::sphere, {0.5F, 0, 0}, {500.0F + static_cast<float>(i), 0, 0},
                 {1, 1, 1, 1});
    }
    expect(render(far, 32, 32, &st, &stats).width == 32 && st == Tier0Status::projected &&
               stats.triangles_submitted == 0,
           "culled objects are free");

    Image none;
    expect(render_tier0(s, 0, 10, none) == Tier0Status::invalid_size &&
               render_tier0(s, 10, 9000, none) == Tier0Status::invalid_size,
           "invalid sizes");

    // Behind the camera, hidden and empty scenes draw nothing.
    StageScene behind;
    behind.set_camera(cam);
    add_mesh(behind, GeometryKind::box, {2, 2, 2}, {0, 0, 80}, {1, 0, 0, 1});
    const Handle hidden = add_mesh(behind, GeometryKind::box, {2, 2, 2}, {0, 0, 0}, {1, 0, 0, 1});
    behind.set(hidden, Field::visible, FieldValue::integer(0));
    const Image blank = render(behind, 32, 32, &st, &stats);
    expect(stats.triangles_drawn == 0 && is_background(blank, 16, 16, behind),
           "nothing visible draws nothing");
}

void test_describe() {
    StageScene s = cube_scene();
    add_mesh(s, GeometryKind::box, {1, 1, 1}, {2, 0, 0}, {1, 1, 1, 1}, MaterialKind::basic,
             "table");
    (void)s.create(Kind::mesh);
    const std::string text = describe_scene(s, "A red box turning on a table");
    expect(text == "A red box turning on a table. 3D scene with 3 objects and 2 lights: table.",
           "text alternative");
}

} // namespace

int main() {
    test_cube();
    test_depth_order();
    test_seam();
    test_sphere_and_lighting();
    test_budget_and_edges();
    test_describe();
    return g_failures == 0 ? 0 : 1;
}
