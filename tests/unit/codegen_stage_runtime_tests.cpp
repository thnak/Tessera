// SPDX-License-Identifier: MIT

// The compiled side of the Stage differential test (ADR-126 slice 1): the header codegen_stage_emit
// generated from the shared TSX sample compiles against the real component runtime, its `<Stage>`
// builds a scene through stage::build_stage, and that scene, stepped through the same clocks,
// prints exactly what the evaluator hookup printed for the same IR (evaluated.txt). It also pins
// what only the compiled side can show: the 2D box of the Stage, the scene rebuilt when state
// changes, and a rejected tree keeping the previous scene.

#include "Turntable.hpp"
#include "stage_ir_report.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

#ifndef TESSERA_STAGE_EVALUATED_FILE
#error "TESSERA_STAGE_EVALUATED_FILE must be defined by the build"
#endif

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

struct Fixture {
    demo::Turntable page;
    ui::Node root{1000};
    ui::UpdateScheduler scheduler;

    Fixture() {
        page.prop_title_ = "A red box turning on a table";
        page.build(root);
        page.mount();
        page.attach_scheduler(scheduler);
        scheduler.flush();
    }
    ~Fixture() {
        page.detach_scheduler(scheduler);
        page.unmount();
    }

    // The compiled side of one case: built, then stepped through every clock.
    std::string run(std::string_view label) {
        std::string out =
            stage_ir_report::report(std::string(label) + "/built", page.stage_scene_0(),
                                    page.stage_declaration_0(), page.stage_diagnostics_0());
        for (const stage_ir_report::ClockCase& c : stage_ir_report::kClocks) {
            (void)page.stage_frames_0().step(
                page.stage_scene_mut_0(), tessera::stage::StageClock{c.elapsed, c.delta, c.frame});
            out += stage_ir_report::report(std::string(label) + "/" + c.name, page.stage_scene_0(),
                                           page.stage_declaration_0(), page.stage_diagnostics_0());
        }
        return out;
    }
};

std::string read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

void test_compiled_equals_evaluated() {
    const std::string evaluated = read_file(TESSERA_STAGE_EVALUATED_FILE);
    check(!evaluated.empty(), "the evaluated dumps exist");
    std::string compiled;
    {
        Fixture f;
        compiled += f.run("initial");
        // A state change rebuilds the scene from the new value (lift feeds the group position).
        f.page.set_lift(3);
        f.scheduler.flush();
        compiled += f.run("lift3");
    }
    check(compiled == evaluated, "the compiled scene dumps equal the evaluated ones");
    if (compiled != evaluated) {
        std::ofstream(std::string(TESSERA_STAGE_EVALUATED_FILE) + ".compiled", std::ios::binary)
            << compiled;
        tessera::testing::err() << "compiled dumps written beside the evaluated file for diffing\n";
    }
}

void test_box_and_binding_counts() {
    Fixture f;
    check(f.page.stage_frames_0().clock_driven(),
          "a Stage with a frame expression is clock driven");
    check(f.page.stage_frames_0().binding_count() == 4,
          "four clock driven props (rotation, scale, roughness, visible)");
    check(f.page.stage_diagnostics_0().empty(), "a clean tree has no diagnostics");
    check(f.page.stage_declaration_0().alt == "A red box turning on a table",
          "alt reaches the scene");
    // The 2D box: a View with the literal-free alt mirrored only when it is a literal (here a prop,
    // so no aria-label) and the img role.
    ui::Node* stage_box = nullptr;
    for (const auto& child : f.root.children()) {
        for (const auto& grandchild : child->children()) {
            if (grandchild->class_name() == "scene") {
                stage_box = grandchild.get();
            }
        }
    }
    check(stage_box != nullptr, "the Stage box is an ordinary node with its class");
    if (stage_box != nullptr) {
        check(stage_box->role() == "img", "the Stage box is an image to a screen reader");
        check(stage_box->children().empty(), "the 3D elements are not scene nodes");
    }
}

void test_rejected_tree_keeps_the_scene() {
    Fixture f;
    const std::string before = f.page.stage_scene_0().dump();
    f.page.prop_title_ = ""; // an empty alt is refused by the builder
    f.page.mark_all_dirty();
    f.page.schedule_update();
    f.scheduler.flush();
    check(!f.page.stage_diagnostics_0().empty(), "an empty alt is reported");
    check(f.page.stage_scene_0().dump() == before, "the previous scene stays");
    f.page.prop_title_ = "Back again";
    f.page.mark_all_dirty();
    f.page.schedule_update();
    f.scheduler.flush();
    check(f.page.stage_diagnostics_0().empty() && f.page.stage_declaration_0().alt == "Back again",
          "a valid tree replaces it");
}

} // namespace

int main() {
    test_compiled_equals_evaluated();
    test_box_and_binding_counts();
    test_rejected_tree_keeps_the_scene();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen stage runtime tests passed\n";
    return 0;
}
