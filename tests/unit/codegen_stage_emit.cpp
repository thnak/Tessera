// SPDX-License-Identifier: MIT
//
// Build-time tool of the Stage differential test (ADR-126 slice 1). It compiles the shared TSX
// sample (stage_ir_sample.hpp) through the real front end, writes the generated headers (the
// compiled side) and, from the same IR, builds the scene through the evaluator hookup (the
// evaluated side) for two state values, stepping the frame expressions through a fixed set of
// clocks. The evaluated dumps go to
// `<out-dir>/evaluated.txt`; codegen_stage_runtime_tests compiles the generated header, runs it and
// compares its dumps with that file.

#include "codegen_record_prop_pipeline.hpp"
#include "stage_ir_report.hpp"
#include "stage_ir_sample.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/stage/element_tree.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

namespace {

namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;
namespace stage = tessera::stage;

const ir::Node* find_stage(const ir::Node& node) {
    if (node.kind == ir::NodeKind::Stage) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_stage(child)) {
            return found;
        }
    }
    return nullptr;
}

// One evaluated case: the scene for the given state, stepped through every clock.
bool evaluated_case(const ir::Node& stage_node, std::string_view label, const std::string& title,
                    double speed, int lift, std::string& out) {
    eval::Evaluator evaluator;
    eval::Scope scope;
    scope["prop::title"] = eval::Value::of_string(title);
    scope["state::speed"] = eval::Value::of_float(speed);
    scope["state::lift"] = eval::Value::of_int(lift);
    auto tree = tessera::compiler::stage_ir::element_tree_from_ir(stage_node, evaluator, scope);
    if (!tree) {
        tessera::testing::err() << "element tree: " << tree.error().code << ": "
                                << tree.error().message << "\n";
        return false;
    }
    stage::StageScene scene;
    stage::BuildResult result = stage::build_stage(*tree, scene);
    for (const stage::Diagnostic& d : result.diagnostics) {
        tessera::testing::err() << "build: " << d.code << ": " << d.message << " at " << d.path
                                << "\n";
    }
    if (!result.ok) {
        return false;
    }
    stage::FrameRuntime frames;
    frames.bind(std::move(result.frame_bindings));
    out += stage_ir_report::report(std::string(label) + "/built", scene, result.declaration,
                                   result.diagnostics);
    for (const stage_ir_report::ClockCase& c : stage_ir_report::kClocks) {
        (void)frames.step(scene, stage::StageClock{c.elapsed, c.delta, c.frame});
        out += stage_ir_report::report(std::string(label) + "/" + c.name, scene, result.declaration,
                                       result.diagnostics);
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    using tessera::test::record_prop_emit::SourceFile;
    return tessera::test::record_prop_emit::emit_project(
        {SourceFile{"ui/Turntable.tsx", stage_ir_sample::kTurntable}}, argc, argv,
        [&](const ir::IrModule& module) {
            const ir::Node* stage_node = find_stage(module.components.front().root);
            if (stage_node == nullptr) {
                tessera::testing::err() << "no Stage node in the lowered module\n";
                return 1;
            }
            std::string out;
            if (!evaluated_case(*stage_node, "initial", "A red box turning on a table", 0.4, 1,
                                out) ||
                !evaluated_case(*stage_node, "lift3", "A red box turning on a table", 0.4, 3,
                                out)) {
                return 1;
            }
            tessera::detail::write_if_changed(std::filesystem::path(argv[1]) / "evaluated.txt",
                                              out);
            return 0;
        });
}
