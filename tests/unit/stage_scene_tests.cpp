// SPDX-License-Identifier: MIT

#include "tessera/stage/scene.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

// Stage scene core (ADR-126 slice 0): handles, storage, transform sweep, dirty scoping, culling,
// picking and the dump, checked against brute-force references on seeded random scenes.

namespace {

using namespace tessera::stage;

int g_failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        tessera::testing::err() << "stage_scene: FAIL " << what << "\n";
    }
}

struct Rng {
    std::uint32_t s = 12345U;
    std::uint32_t next() {
        s = s * 1664525U + 1013904223U;
        return s >> 8;
    }
    float f(float lo, float hi) {
        return lo + (hi - lo) * (static_cast<float>(next() & 0xFFFF) / 65535.0F);
    }
    std::uint32_t below(std::uint32_t n) {
        return next() % n;
    }
};

struct Shadow {
    Vec3 pos{};
    Quat rot{};
    Vec3 scale{1, 1, 1};
    Handle parent{};
};

bool same(const Mat34& a, const Mat34& b) {
    return a.m == b.m;
}

void randomize(StageScene& scene, Rng& rng, Handle h, Shadow& sh) {
    sh.pos = {rng.f(-5, 5), rng.f(-5, 5), rng.f(-5, 5)};
    sh.rot = normalized(Quat{rng.f(-1, 1), rng.f(-1, 1), rng.f(-1, 1), rng.f(0.1F, 1)});
    sh.scale = {rng.f(0.5F, 2), rng.f(0.5F, 2), rng.f(0.5F, 2)};
    scene.set(h, Field::position, FieldValue::vec3(sh.pos.x, sh.pos.y, sh.pos.z));
    scene.set(h, Field::quaternion, FieldValue::vec4(sh.rot.x, sh.rot.y, sh.rot.z, sh.rot.w));
    scene.set(h, Field::scale, FieldValue::vec3(sh.scale.x, sh.scale.y, sh.scale.z));
}

// Brute force: multiply the local matrices from the root down, in the same association as the
// sweep.
Mat34 brute_world(const std::map<std::uint32_t, Shadow>& shadow, Handle h) {
    std::vector<Handle> chain;
    for (Handle c = h; c.valid() && shadow.count(c.raw()) != 0; c = shadow.at(c.raw()).parent) {
        chain.push_back(c);
    }
    Mat34 m;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        const Shadow& s = shadow.at(it->raw());
        m = multiply(m, compose(s.pos, normalized(s.rot), s.scale));
    }
    return m;
}

void test_handles() {
    StageScene scene;
    const Handle a = scene.create(Kind::group);
    const Handle b = scene.create(Kind::mesh);
    const Handle c = scene.create(Kind::light);
    expect(scene.object_count() == 4, "root plus three");
    expect(scene.remove(b), "remove b");
    expect(!scene.alive(b), "b is dead");
    expect(!scene.set(b, Field::position, FieldValue::vec3(1, 2, 3)), "stale set rejected");
    expect(!scene.remove(b), "stale remove rejected");
    const Handle d = scene.create(Kind::mesh);
    expect(d.index() == b.index(), "free list reuses the slot");
    expect(d.generation() != b.generation(), "generation bumped");
    expect(!scene.alive(b) && scene.alive(d), "old handle stays dead after reuse");
    expect(scene.create(Kind::group, b) == Handle{}, "stale parent rejected");
    expect(!scene.set(a, Field::geometry_kind, FieldValue::integer(1)),
           "mesh field on a group rejected");
    expect(!scene.set(c, Field::geometry_kind, FieldValue::integer(1)),
           "mesh field on a light rejected");
    expect(!scene.remove(scene.root()), "root cannot be removed");
    expect(!scene.set(scene.root(), Field::position, FieldValue::vec3(1, 0, 0)),
           "root cannot be moved");
    const Handle child = scene.create(Kind::group, a);
    expect(!scene.reparent(a, child), "cycle rejected");
    expect(scene.reparent(child, scene.root()), "reparent to root");
    expect(scene.remove(a) && scene.alive(child), "removing a parent keeps a moved child");
    const Handle g2 = scene.create(Kind::group);
    const Handle g3 = scene.create(Kind::group, g2);
    expect(scene.remove(g2) && !scene.alive(g3), "removal takes the subtree");
}

void test_sweep_and_dirty() {
    StageScene scene;
    Rng rng;
    std::map<std::uint32_t, Shadow> shadow;
    std::vector<Handle> all;
    for (int i = 0; i < 300; ++i) {
        const Handle parent = all.empty() || rng.below(4) == 0
                                  ? Handle{}
                                  : all[rng.below(static_cast<std::uint32_t>(all.size()))];
        const Handle h = scene.create(Kind::group, parent);
        Shadow sh;
        sh.parent = parent;
        randomize(scene, rng, h, sh);
        shadow[h.raw()] = sh;
        all.push_back(h);
    }
    const UpdateStats first = scene.update();
    expect(first.transforms == 300, "first update computes every object");
    bool exact = true;
    for (const Handle h : all) {
        Mat34 w;
        exact = exact && scene.world_transform(h, w) && same(w, brute_world(shadow, h));
    }
    expect(exact, "sweep equals brute-force matrix product");
    expect(scene.take_dirty() != 0, "dirty summary raised");
    expect(scene.update().transforms == 0 && scene.dirty_summary() == 0,
           "a clean scene does no work");

    // A write dirties exactly the subtree.
    const Handle victim = all[10];
    std::set<std::uint32_t> subtree{victim.raw()};
    for (const Handle h : all) {
        for (Handle p = h; p.valid() && shadow.count(p.raw()) != 0; p = shadow.at(p.raw()).parent) {
            if (p == victim) {
                subtree.insert(h.raw());
            }
        }
    }
    shadow[victim.raw()].pos = {1, 2, 3};
    scene.set(victim, Field::position, FieldValue::vec3(1, 2, 3));
    expect(scene.update().transforms == subtree.size(), "update touches the subtree only");
    expect(scene.dirty_summary() == static_cast<std::uint8_t>(Domain::transform),
           "only the transform domain");
    exact = true;
    for (const Handle h : all) {
        Mat34 w;
        exact = exact && scene.world_transform(h, w) && same(w, brute_world(shadow, h));
    }
    expect(exact, "sweep after a write equals brute force");

    // A material write touches no transform work.
    const Handle mesh = scene.create(Kind::mesh);
    scene.set(mesh, Field::geometry_kind,
              FieldValue::integer(static_cast<std::uint32_t>(GeometryKind::box)));
    scene.update();
    scene.take_dirty();
    scene.set(mesh, Field::color, FieldValue::vec4(1, 0, 0, 1));
    expect(scene.update().transforms == 0 &&
               scene.take_dirty() == static_cast<std::uint8_t>(Domain::material),
           "a material write raises only the material domain");
}

void test_visibility_and_bounds() {
    StageScene scene;
    const Handle group = scene.create(Kind::group);
    const Handle mesh = scene.create(Kind::mesh, group);
    scene.set(mesh, Field::geometry_kind,
              FieldValue::integer(static_cast<std::uint32_t>(GeometryKind::box)));
    scene.set(mesh, Field::geometry_size, FieldValue::vec3(2, 4, 6));
    scene.set(group, Field::position, FieldValue::vec3(10, 0, 0));
    scene.update();
    Aabb box;
    expect(scene.world_bounds(mesh, box), "bounds of a mesh");
    expect(box.min.x == 9 && box.max.x == 11 && box.min.y == -2 && box.max.y == 2 &&
               box.min.z == -3 && box.max.z == 3,
           "world box follows the parent");
    expect(scene.visible(mesh), "visible by default");
    scene.set(group, Field::visible, FieldValue::integer(0));
    scene.update();
    expect(!scene.visible(mesh), "hidden through the ancestor");
    scene.set(group, Field::visible, FieldValue::integer(1));
    scene.update();
    expect(scene.visible(mesh), "visible again");
    const Quat quarter{0, 0.70710678F, 0, 0.70710678F}; // 90 degrees about Y
    scene.set(group, Field::quaternion,
              FieldValue::vec4(quarter.x, quarter.y, quarter.z, quarter.w));
    scene.update();
    expect(scene.world_bounds(mesh, box), "bounds after the turn");
    expect(std::abs((box.max.z - box.min.z) - 2.0F) < 1e-4F &&
               std::abs((box.max.x - box.min.x) - 6.0F) < 1e-4F,
           "a quarter turn swaps the box extents");
}

void test_cull() {
    StageScene scene;
    Rng rng;
    std::vector<Handle> meshes;
    for (int i = 0; i < 400; ++i) {
        const Handle h = scene.create(Kind::mesh);
        scene.set(h, Field::geometry_kind,
                  FieldValue::integer(static_cast<std::uint32_t>(GeometryKind::box)));
        scene.set(h, Field::geometry_size,
                  FieldValue::vec3(rng.f(0.2F, 3), rng.f(0.2F, 3), rng.f(0.2F, 3)));
        scene.set(h, Field::position,
                  FieldValue::vec3(rng.f(-40, 40), rng.f(-40, 40), rng.f(-40, 40)));
        const Quat q = normalized(Quat{rng.f(-1, 1), rng.f(-1, 1), rng.f(-1, 1), rng.f(0.1F, 1)});
        scene.set(h, Field::quaternion, FieldValue::vec4(q.x, q.y, q.z, q.w));
        meshes.push_back(h);
    }
    scene.update();
    Camera cam;
    cam.position = {0, 0, 30};
    cam.far_plane = 60;
    const Frustum frustum = Frustum::from_view_projection(cam.view_projection(1.5F));
    std::vector<Handle> visible;
    scene.cull(frustum, visible);
    std::vector<Handle> brute;
    for (const Handle h : meshes) {
        Aabb b;
        expect(scene.world_bounds(h, b), "mesh bounds");
        bool outside = false;
        for (const auto& p : frustum.planes) {
            bool all_behind = true;
            for (int c = 0; c < 8; ++c) {
                const float x = (c & 1) != 0 ? b.max.x : b.min.x;
                const float y = (c & 2) != 0 ? b.max.y : b.min.y;
                const float z = (c & 4) != 0 ? b.max.z : b.min.z;
                all_behind = all_behind && (p[0] * x + p[1] * y + p[2] * z + p[3] < 0.0F);
            }
            outside = outside || all_behind;
        }
        if (!outside) {
            brute.push_back(h);
        }
    }
    expect(visible == brute, "frustum cull equals brute force");
    expect(!visible.empty() && visible.size() < meshes.size(), "the scene is partly visible");
    // Behind the camera is culled.
    const Handle behind = scene.create(Kind::mesh);
    scene.set(behind, Field::geometry_kind,
              FieldValue::integer(static_cast<std::uint32_t>(GeometryKind::box)));
    scene.set(behind, Field::position, FieldValue::vec3(0, 0, 50));
    scene.update();
    scene.cull(frustum, visible);
    expect(std::find(visible.begin(), visible.end(), behind) == visible.end(),
           "behind the camera is culled");
}

void test_pick() {
    StageScene scene;
    Rng rng;
    for (int i = 0; i < 200; ++i) {
        const Handle h = scene.create(Kind::mesh);
        const auto kind = static_cast<GeometryKind>(1 + rng.below(3));
        scene.set(h, Field::geometry_kind, FieldValue::integer(static_cast<std::uint32_t>(kind)));
        scene.set(h, Field::geometry_size,
                  FieldValue::vec3(rng.f(0.3F, 2), rng.f(0.3F, 2), rng.f(0.3F, 2)));
        scene.set(h, Field::position,
                  FieldValue::vec3(rng.f(-12, 12), rng.f(-12, 12), rng.f(-12, 12)));
        const Quat q = normalized(Quat{rng.f(-1, 1), rng.f(-1, 1), rng.f(-1, 1), rng.f(0.1F, 1)});
        scene.set(h, Field::quaternion, FieldValue::vec4(q.x, q.y, q.z, q.w));
        if (rng.below(10) == 0) {
            scene.set(h, Field::visible, FieldValue::integer(0));
        }
    }
    scene.update();
    int hits = 0;
    bool equal = true;
    for (int i = 0; i < 2000; ++i) {
        const Ray ray{{rng.f(-20, 20), rng.f(-20, 20), rng.f(-20, 20)},
                      {rng.f(-1, 1), rng.f(-1, 1), rng.f(-1, 1)}};
        RayHit a;
        RayHit b;
        const bool la = scene.raycast_linear(ray, a);
        const bool lb = scene.raycast(ray, b);
        equal = equal && la == lb && (!la || (a.handle == b.handle && a.distance == b.distance));
        hits += la ? 1 : 0;
    }
    expect(equal, "BVH ray cast equals the linear scan");
    expect(hits > 100, "the random rays hit something often enough to mean it");

    StageScene tie;
    const Handle first = tie.create(Kind::mesh);
    const Handle second = tie.create(Kind::mesh);
    for (const Handle h : {first, second}) {
        tie.set(h, Field::geometry_kind,
                FieldValue::integer(static_cast<std::uint32_t>(GeometryKind::box)));
    }
    tie.update();
    RayHit hit;
    expect(tie.raycast({{0, 0, 5}, {0, 0, -1}}, hit) && hit.handle == first,
           "ties go to the lower slot (BVH)");
    expect(tie.raycast_linear({{0, 0, 5}, {0, 0, -1}}, hit) && hit.handle == first,
           "ties go to the lower slot (linear)");
    expect(hit.distance == 4.5F && hit.point.z == 0.5F && hit.normal.z == 1.0F,
           "box face hit, point and normal");
    tie.remove(first);
    tie.update();
    expect(tie.raycast({{0, 0, 5}, {0, 0, -1}}, hit) && hit.handle == second,
           "a removed object is not picked");
    tie.set(second, Field::visible, FieldValue::integer(0));
    tie.update();
    expect(!tie.raycast({{0, 0, 5}, {0, 0, -1}}, hit), "a hidden object is not picked");

    StageScene shapes;
    const Handle sphere = shapes.create(Kind::mesh);
    shapes.set(sphere, Field::geometry_kind,
               FieldValue::integer(static_cast<std::uint32_t>(GeometryKind::sphere)));
    shapes.set(sphere, Field::geometry_size, FieldValue::vec3(2, 0, 0));
    shapes.update();
    expect(shapes.raycast({{0, 0, 10}, {0, 0, -1}}, hit) && hit.distance == 8.0F &&
               hit.normal.z == 1.0F,
           "sphere hit");
    expect(!shapes.raycast({{3, 0, 10}, {0, 0, -1}}, hit), "sphere miss");
}

void test_random_operations() {
    StageScene scene;
    Rng rng;
    rng.s = 777;
    std::map<std::uint32_t, Shadow> shadow; // live objects by raw handle
    std::vector<Handle> dead;
    const auto live_list = [&] {
        std::vector<Handle> v;
        for (const auto& [raw, s] : shadow) {
            (void)s;
            v.push_back(Handle::from_raw(raw));
        }
        return v;
    };
    const auto remove_subtree = [&](Handle top) {
        std::vector<Handle> gone;
        for (const auto& [raw, s] : shadow) {
            (void)s;
            for (Handle p = Handle::from_raw(raw); p.valid() && shadow.count(p.raw()) != 0;
                 p = shadow.at(p.raw()).parent) {
                if (p == top) {
                    gone.push_back(Handle::from_raw(raw));
                    break;
                }
            }
        }
        for (const Handle g : gone) {
            shadow.erase(g.raw());
            dead.push_back(g);
        }
    };
    bool consistent = true;
    for (int step = 0; step < 3000; ++step) {
        const std::vector<Handle> live = live_list();
        const auto pick = [&] {
            return live.empty() ? Handle{}
                                : live[rng.below(static_cast<std::uint32_t>(live.size()))];
        };
        const std::uint32_t op = rng.below(10);
        if (op < 4 || live.empty()) {
            const Handle parent = rng.below(3) == 0 ? Handle{} : pick();
            const Handle h = scene.create(Kind::group, parent);
            Shadow sh;
            sh.parent = parent;
            randomize(scene, rng, h, sh);
            shadow[h.raw()] = sh;
        } else if (op < 6) {
            const Handle h = pick();
            randomize(scene, rng, h, shadow[h.raw()]);
        } else if (op < 8) {
            const Handle h = pick();
            const Handle np = rng.below(3) == 0 ? Handle{} : pick();
            if (scene.reparent(h, np)) {
                shadow[h.raw()].parent = np;
            }
        } else if (op < 9 && live.size() > 5) {
            const Handle h = pick();
            expect(scene.remove(h), "remove a live object");
            remove_subtree(h);
        }
        if (step % 25 == 0) {
            scene.update();
            consistent = consistent && scene.object_count() == shadow.size() + 1;
            for (const auto& [raw, s] : shadow) {
                (void)s;
                Mat34 w;
                consistent = consistent && scene.world_transform(Handle::from_raw(raw), w) &&
                             same(w, brute_world(shadow, Handle::from_raw(raw)));
            }
            for (const Handle d : dead) {
                consistent = consistent && !scene.alive(d);
            }
        }
    }
    expect(consistent, "random create, set, reparent and remove keep the scene equal to the model");
}

void test_dump() {
    const auto build = [] {
        StageScene s;
        const Handle g = s.create(Kind::group);
        s.set_name(g, "root group");
        s.set(g, Field::position, FieldValue::vec3(1, 2, 3));
        const Handle m = s.create(Kind::mesh, g);
        s.set(m, Field::geometry_kind,
              FieldValue::integer(static_cast<std::uint32_t>(GeometryKind::sphere)));
        s.set(m, Field::geometry_size, FieldValue::vec3(0.5F, 0, 0));
        const Handle l = s.create(Kind::light);
        s.set(l, Field::light_kind,
              FieldValue::integer(static_cast<std::uint32_t>(LightKind::hemisphere)));
        return s.dump();
    };
    const std::string a = build();
    expect(a == build(), "dump is deterministic");
    expect(a.find("h=00000001 group name=\"root group\" pos=(1,2,3)") != std::string::npos,
           "group line");
    expect(a.find("  h=00000002 mesh") != std::string::npos &&
               a.find("geometry=sphere size=(0.5,0,0)") != std::string::npos,
           "child indented, sphere");
    expect(a.find("light=hemisphere") != std::string::npos, "light line");
    expect(a.rfind("stage objects=3", 0) == 0, "header");
}

void test_sizes() {
    static_assert(sizeof(Handle) == 4);
    static_assert(sizeof(Mat34) == 48);
    static_assert(sizeof(Aabb) == 24);
}

} // namespace

int main() {
    test_sizes();
    test_handles();
    test_sweep_and_dirty();
    test_visibility_and_bounds();
    test_cull();
    test_pick();
    test_random_operations();
    test_dump();
    return g_failures == 0 ? 0 : 1;
}
