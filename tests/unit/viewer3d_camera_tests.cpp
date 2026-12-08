// SPDX-License-Identifier: MIT
//
// Orbit camera math of the 3D viewer (ADR-099, slice 0): matrices, orbit/zoom/pan/frame limits and
// picking rays.

#include "tessera/ui/viewer3d/camera.hpp"

#include <cmath>
#include <cstdio>

namespace {

int g_failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

using namespace tessera::ui::viewer3d;

bool near(float a, float b, float tol = 1e-4F) {
    return std::fabs(a - b) <= tol;
}
bool near(Vec3 a, Vec3 b, float tol = 1e-4F) {
    return near(a.x, b.x, tol) && near(a.y, b.y, tol) && near(a.z, b.z, tol);
}

void matrix_cases() {
    const Mat4 id = Mat4::identity();
    const Mat4 vp = OrbitCamera{}.view_projection(1.5F);
    expect((id * vp).m == vp.m && (vp * id).m == vp.m, "identity is neutral");

    const Mat4 view = look_at({0, 0, 5}, {0, 0, 0}, {0, 1, 0});
    expect(near(transform_point(view, {0, 0, 0}), {0, 0, -5}), "target sits 5 down -Z");
    expect(near(transform_point(view, {1, 2, 0}), {1, 2, -5}), "x/y preserved looking down -Z");
}

void projection_cases() {
    const Mat4 p = perspective(1.0F, 2.0F, 0.5F, 50.0F);
    expect(near(transform_point(p, {0, 0, -0.5F}).z, 0.0F), "near plane maps to depth 0");
    expect(near(transform_point(p, {0, 0, -50.0F}).z, 1.0F, 1e-3F), "far plane maps to depth 1");
    const float half = std::tan(0.5F);
    const Vec3 top = transform_point(p, {0, half * 3.0F, -3.0F});
    expect(near(top.y, 1.0F), "top of the fov maps to NDC y = +1 (Y up)");
    const Vec3 side = transform_point(p, {half * 2.0F * 3.0F, 0, -3.0F});
    expect(near(side.x, 1.0F), "aspect widens x");
    const Vec3 flipped = transform_point(y_down(p), {0, half * 3.0F, -3.0F});
    expect(near(flipped.y, -1.0F) && near(flipped.z, top.z), "y_down flips y only");
}

void orbit_cases() {
    OrbitCamera cam;
    cam.target = {1, 2, 3};
    cam.distance = 4.0F;
    expect(near(cam.eye(), {1, 2, 7}), "yaw 0 pitch 0 puts the eye on +Z");
    cam.orbit(kPi * 0.5F, 0.0F);
    expect(near(cam.eye(), {5, 2, 3}), "positive yaw moves the eye toward +X");
    cam.orbit(0.0F, 10.0F);
    expect(near(cam.pitch, OrbitCamera::kMaxPitch), "pitch clamps below the pole");
    expect(cam.eye().y > 2.0F + 3.9F && std::isfinite(cam.view().m[0]), "pole view stays finite");
    cam.orbit(100.0F, 0.0F);
    expect(std::fabs(cam.yaw) <= kPi + 1e-4F, "yaw wraps");

    OrbitCamera zoom;
    zoom.distance = 10.0F;
    zoom.zoom(0.5F);
    expect(near(zoom.distance, 5.0F), "zoom is multiplicative");
    zoom.zoom(1e-9F);
    expect(near(zoom.distance, zoom.min_distance), "zoom clamps at the minimum");
    zoom.zoom(1e12F);
    expect(near(zoom.distance, zoom.max_distance), "zoom clamps at the maximum");
}

void pan_cases() {
    OrbitCamera cam;
    cam.distance = 10.0F;
    cam.pan(0.0F, 0.0F, 600.0F);
    expect(near(cam.target, {0, 0, 0}), "zero pan does not move");
    cam.pan(100.0F, 0.0F, 600.0F);
    const float per_pixel = 2.0F * 10.0F * std::tan(cam.fov_y * 0.5F) / 600.0F;
    expect(near(cam.target, {-100.0F * per_pixel, 0, 0}), "dragging right moves the target left");
    cam.pan(0.0F, 100.0F, 600.0F);
    expect(near(cam.target.y, 100.0F * per_pixel), "dragging down moves the target up");
    OrbitCamera same = cam;
    same.pan(5.0F, 5.0F, 0.0F);
    expect(near(same.target, cam.target), "zero height viewport is ignored");
}

void frame_cases() {
    OrbitCamera cam;
    cam.frame_sphere({0, 1, 0}, 2.0F);
    expect(near(cam.target, {0, 1, 0}), "frame centers the sphere");
    const float seen = cam.distance * std::sin(cam.fov_y * 0.5F);
    expect(seen > 2.0F, "the sphere fits the vertical fov");
    expect(cam.near_z > 0.0F && cam.near_z < cam.distance && cam.far_z > cam.distance + 2.0F,
           "clip planes bracket the model");
    cam.frame_sphere({0, 0, 0}, 0.0F);
    expect(std::isfinite(cam.distance) && cam.distance > 0.0F, "zero radius stays finite");
}

void pick_cases() {
    OrbitCamera cam;
    cam.distance = 10.0F;
    const Ray center = cam.pick_ray(400.0F, 300.0F, 800.0F, 600.0F);
    expect(near(center.origin, {0, 0, 10}) && near(center.direction, {0, 0, -1}),
           "center pixel looks at the target");
    const Ray up_left = cam.pick_ray(0.0F, 0.0F, 800.0F, 600.0F);
    expect(up_left.direction.x < 0.0F && up_left.direction.y > 0.0F, "pixel (0,0) is top-left");
    expect(near(length(up_left.direction), 1.0F), "ray is unit length");
    const Ray degenerate = cam.pick_ray(1.0F, 1.0F, 0.0F, 0.0F);
    expect(near(degenerate.direction, {0, 0, -1}), "degenerate viewport yields the central ray");

    // Round trip: a world point projects to a pixel whose ray passes through that point.
    const Vec3 world{1.5F, -0.75F, 2.0F};
    const Vec3 ndc = transform_point(y_down(cam.view_projection(800.0F / 600.0F)), world);
    const float px = (ndc.x * 0.5F + 0.5F) * 800.0F;
    const float py = (ndc.y * 0.5F + 0.5F) * 600.0F;
    const Ray ray = cam.pick_ray(px, py, 800.0F, 600.0F);
    const float along = dot(world - ray.origin, ray.direction);
    expect(near(ray.origin + ray.direction * along, world, 1e-3F), "projection and pick agree");

    const auto hit = intersect_aabb(center, {-1, -1, -1}, {1, 1, 1});
    expect(hit.has_value() && near(*hit, 9.0F), "ray hits the box front face");
    expect(!intersect_aabb(cam.pick_ray(0.0F, 0.0F, 800.0F, 600.0F), {-1, -1, -1}, {1, 1, 1}),
           "corner ray misses the box");
    expect(intersect_aabb({{0, 0, 0}, {0, 0, -1}}, {-1, -1, -1}, {1, 1, 1}).value_or(1.0F) == 0.0F,
           "origin inside hits at 0");
    const auto tri = intersect_triangle(center, {-1, -1, 0}, {1, -1, 0}, {0, 1, 0});
    expect(tri.has_value() && near(*tri, 10.0F), "ray hits the triangle");
    expect(!intersect_triangle(center, {2, 2, 0}, {3, 2, 0}, {2, 3, 0}), "ray misses the triangle");
    expect(!intersect_triangle({{0, 0, 20}, {0, 0, 1}}, {-1, -1, 0}, {1, -1, 0}, {0, 1, 0}),
           "a triangle behind the ray is not hit");
}

} // namespace

int main() {
    matrix_cases();
    projection_cases();
    orbit_cases();
    pan_cases();
    frame_cases();
    pick_cases();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("viewer3d_camera: ok\n");
    return 0;
}
