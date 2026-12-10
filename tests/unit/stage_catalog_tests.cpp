// SPDX-License-Identifier: MIT

#include "tessera/stage/builder.hpp"
#include "tessera/stage/catalog.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

// Stage catalog and element builder (ADR-126 slice 1): the checked-in catalog equals the table,
// every front-end diagnostic fires, and the builder produces the same scene as the command API.

namespace {

using namespace tessera::stage;

int g_failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        tessera::testing::err() << "stage_catalog: FAIL " << what << "\n";
    }
}

ElementProp prop(const char* name, PropValue v) {
    return {name, std::move(v)};
}
ElementNode node(const char* element, std::vector<ElementProp> props = {},
                 std::vector<ElementNode> children = {}) {
    return {element, std::move(props), std::move(children)};
}
ElementNode stage(std::vector<ElementNode> children, std::vector<ElementProp> extra = {}) {
    extra.insert(extra.begin(), prop("alt", PropValue::str("A red box on a plane")));
    return node("Stage", std::move(extra), std::move(children));
}
ElementNode box_mesh(const char* name) {
    return node("Mesh", {prop("name", PropValue::str(name))},
                {node("BoxGeometry", {prop("size", PropValue::vec({1, 2, 3}))}),
                 node("LambertMaterial", {prop("color", PropValue::str("#ff0000"))})});
}

bool has(const BuildResult& r, const char* code) {
    for (const Diagnostic& d : r.diagnostics) {
        if (d.code == code) {
            return true;
        }
    }
    return false;
}

BuildResult build(const ElementNode& root, const BuildOptions& o = {}) {
    StageScene scene;
    return build_stage(root, scene, o);
}

void test_catalog() {
    expect(find_element("Mesh") != nullptr && find_element("Mesh")->role == ElementRole::object,
           "Mesh");
    expect(find_element("Nope") == nullptr, "unknown id");
    expect(find_prop(*find_element("Stage"), "alt")->required, "alt is required");
    expect(child_allowed(*find_element("Group"), *find_element("PointLight")),
           "lights are objects");
    expect(!child_allowed(*find_element("Group"), *find_element("BoxGeometry")),
           "geometry only in a Mesh");
    expect(child_allowed(*find_element("Mesh"), *find_element("BoxGeometry")),
           "geometry in a Mesh");
    expect(!child_allowed(*find_element("Mesh"), *find_element("Group")), "no objects in a Mesh");
    for (const ElementSpec& e : catalog_elements()) {
        for (const PropSpec& p : e.props) {
            expect(p.name.size() > 0 && p.max >= p.min, "every prop has a name and a sane range");
        }
    }
    const std::string json = catalog_json();
    expect(json == catalog_json() && json.find("\"version\": 1") != std::string::npos,
           "canonical json");
    std::ifstream in(TESSERA_STAGE_CATALOG_FILE, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    std::string file_text = ss.str();
    file_text.erase(std::remove(file_text.begin(), file_text.end(), '\r'),
                    file_text.end()); // a CRLF checkout
    expect(file_text == json,
           "stage_elements.json is exactly the catalog (run stage_catalog_tests --write <path>)");
}

void test_diagnostics() {
    expect(has(build(node("Stage", {}, {})), "stage.missing_alt"), "missing alt");
    expect(has(build(node("Stage", {prop("alt", PropValue::str("  "))})), "stage.missing_alt"),
           "blank alt");
    expect(has(build(node("Group")), "stage.bad_root"), "bad root");
    expect(has(build(stage({node("Teapot")})), "stage.unknown_element"), "unknown element");
    expect(has(build(stage({node("Group", {prop("colour", PropValue::str("x"))})})),
               "stage.unknown_prop"),
           "unknown prop");
    expect(has(build(stage({node("Group", {prop("scale", PropValue::vec({1, 2}))})})),
               "stage.bad_range"),
           "wrong vector size");
    expect(has(build(stage({node(
                   "Mesh", {}, {node("BoxGeometry", {prop("size", PropValue::vec({0, 1, 1}))})})})),
               "stage.bad_range"),
           "size below range");
    expect(has(build(stage({node("Group", {prop("scale", PropValue::vec({1e9, 1, 1}))})})),
               "stage.bad_range"),
           "above range");
    expect(
        has(build(stage({node("Group", {prop("visible", PropValue::num(2))})})), "stage.bad_value"),
        "bad boolean");
    expect(has(build(stage(
                   {node("Mesh", {},
                         {node("BoxGeometry"),
                          node("BasicMaterial", {prop("color", PropValue::str("notacolor"))})})})),
               "stage.bad_value"),
           "bad color");
    expect(has(build(stage({node("Group", {prop("name", PropValue::num(1))})})), "stage.bad_value"),
           "text expected");
    expect(has(build(stage({node("Group", {prop("rotation", PropValue::vec({0, 0, 0})),
                                           prop("quaternion", PropValue::vec({0, 0, 0, 1}))})})),
               "stage.rotation_conflict"),
           "rotation and quaternion");
    expect(has(build(stage({node("Group", {prop("quaternion", PropValue::vec({0, 0, 0, 0}))})})),
               "stage.bad_value"),
           "zero quaternion");
    expect(has(build(stage({node("BoxGeometry")})), "stage.bad_child"), "geometry outside a mesh");
    expect(has(build(stage({node("Mesh", {}, {node("Group")})})), "stage.bad_child"),
           "group inside a mesh");
    expect(has(build(stage({node("Mesh")})), "stage.mesh_needs_geometry"), "mesh without geometry");
    expect(has(build(stage({node("Mesh", {}, {node("BoxGeometry"), node("SphereGeometry")})})),
               "stage.duplicate_child"),
           "two geometries");
    expect(has(build(stage({node("PerspectiveCamera"), node("PerspectiveCamera")})),
               "stage.duplicate_camera"),
           "two cameras");
    expect(has(build(stage({}, {prop("minTier", PropValue::str("high")),
                                prop("maxTier", PropValue::str("low"))})),
               "stage.tier_range"),
           "minTier above maxTier");
    expect(has(build(stage({}, {prop("minTier", PropValue::str("ultra"))})), "stage.bad_value"),
           "bad tier name");
    expect(has(build(stage({node(
                   "TierGate", {prop("min", PropValue::num(3)), prop("max", PropValue::num(1))})})),
               "stage.tier_range"),
           "gate range");
    expect(has(build(stage({node("Group", {prop("position", PropValue::vec({0, 0, 0})),
                                           prop("position", PropValue::vec({0, 0, 0}))})})),
               "stage.duplicate_prop"),
           "duplicate prop");
    expect(has(build(stage({node("PerspectiveCamera", {prop("near", PropValue::num(10)),
                                                       prop("far", PropValue::num(5))})})),
               "stage.bad_range"),
           "near above far");
    expect(has(build(node("Stage", {prop("alt", PropValue::str("x"))},
                          {node("Stage", {prop("alt", PropValue::str("y"))})})),
               "stage.bad_child"),
           "nested Stage");

    // A rejected tree leaves the scene untouched.
    StageScene scene;
    const BuildResult bad = build_stage(stage({box_mesh("ok"), node("Teapot")}), scene);
    expect(!bad.ok && scene.object_count() == 1, "a rejected tree builds nothing");
    const BuildResult path = build(stage({node("Group", {}, {node("Mesh")})}));
    expect(!path.diagnostics.empty() && path.diagnostics[0].path == "Stage/Group[0]/Mesh[0]",
           "diagnostic path");
}

void test_budgets_and_gates() {
    BuildOptions opt;
    opt.max_nodes = 2;
    expect(
        has(build(stage({box_mesh("a"), box_mesh("b"), box_mesh("c")}), opt), "stage.budget_nodes"),
        "node budget");
    opt = {};
    opt.max_triangles = 20;
    expect(has(build(stage({box_mesh("a"), box_mesh("b")}), opt), "stage.budget_triangles"),
           "triangle budget");
    const ElementNode gated =
        stage({box_mesh("always"), node("TierGate", {prop("min", PropValue::str("standard"))},
                                        {node("Group", {prop("name", PropValue::str("fancy"))})})});
    StageScene low;
    BuildOptions at_low;
    at_low.tier = Tier::low;
    const BuildResult r_low = build_stage(gated, low, at_low);
    StageScene high;
    const BuildResult r_high = build_stage(gated, high);
    expect(r_low.ok && r_low.gated_out == 1 && low.object_count() == 2,
           "gate hides the content below its tier");
    expect(r_high.ok && r_high.gated_out == 0 && high.object_count() == 3,
           "gate shows it at its tier");
}

void test_build_equals_commands() {
    const ElementNode tree = stage(
        {node("PerspectiveCamera",
              {prop("position", PropValue::vec({3, 2, 4})), prop("fov", PropValue::num(45))}),
         node("HemisphereLight",
              {prop("sky", PropValue::str("#ffffff")), prop("ground", PropValue::str("#445566")),
               prop("intensity", PropValue::num(0.6))}),
         node("Group",
              {prop("position", PropValue::vec({0, 0.5, 0})),
               prop("name", PropValue::str("turntable"))},
              {node("Mesh",
                    {prop("name", PropValue::str("box")), prop("label", PropValue::str("Box"))},
                    {node("BoxGeometry", {prop("size", PropValue::vec({1, 2, 3}))}),
                     node("StandardMaterial", {prop("color", PropValue::str("#cc3333")),
                                               prop("metalness", PropValue::num(0.1)),
                                               prop("roughness", PropValue::num(0.5))})})})},
        {prop("background", PropValue::str("#102030")), prop("minTier", PropValue::num(0))});
    StageScene built;
    const BuildResult r = build_stage(tree, built);
    expect(r.ok && r.nodes == 3 && r.triangles == 12 && r.labels.size() == 1 &&
               r.labels[0].second == "Box",
           "build result");
    expect(r.declaration.alt == "A red box on a plane", "alt recorded");

    // The same scene through the command API, as generated code would issue it.
    StageScene manual;
    Camera cam;
    cam.position = {3, 2, 4};
    cam.fov_y_degrees = 45;
    manual.set_camera(cam);
    const auto working = [](float c) { return srgb_to_working(c); };
    manual.set_background({working(16 / 255.0F), working(32 / 255.0F), working(48 / 255.0F), 1.0F});
    const Handle hemi = manual.create(Kind::light);
    manual.set(hemi, Field::light_kind,
               FieldValue::integer(static_cast<std::uint32_t>(LightKind::hemisphere)));
    manual.set(hemi, Field::color, FieldValue::vec3(1, 1, 1));
    manual.set(
        hemi, Field::ground_color,
        FieldValue::vec3(working(0x44 / 255.0F), working(0x55 / 255.0F), working(0x66 / 255.0F)));
    manual.set(hemi, Field::intensity, FieldValue::scalar(0.6F));
    const Handle group = manual.create(Kind::group);
    manual.set(group, Field::position, FieldValue::vec3(0, 0.5F, 0));
    manual.set_name(group, "turntable");
    const Handle mesh = manual.create(Kind::mesh, group);
    manual.set_name(mesh, "box");
    manual.set(mesh, Field::geometry_kind,
               FieldValue::integer(static_cast<std::uint32_t>(GeometryKind::box)));
    manual.set(mesh, Field::geometry_size, FieldValue::vec3(1, 2, 3));
    manual.set(mesh, Field::material_kind,
               FieldValue::integer(static_cast<std::uint32_t>(MaterialKind::standard)));
    manual.set(mesh, Field::color,
               FieldValue::vec4(working(0xcc / 255.0F), working(0x33 / 255.0F),
                                working(0x33 / 255.0F), 1.0F));
    manual.set(mesh, Field::metalness, FieldValue::scalar(0.1F));
    manual.set(mesh, Field::roughness, FieldValue::scalar(0.5F));
    expect(built.dump() == manual.dump(), "builder scene dump equals the command-API scene dump");
    // Building twice is repeatable.
    StageScene again;
    (void)build_stage(tree, again);
    expect(again.dump() == built.dump(), "builder is deterministic");
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::strcmp(argv[1], "--write") == 0) {
        std::ofstream out(argv[2], std::ios::binary);
        out << tessera::stage::catalog_json();
        return out ? 0 : 1;
    }
    test_catalog();
    test_diagnostics();
    test_budgets_and_gates();
    test_build_equals_commands();
    return g_failures == 0 ? 0 : 1;
}
