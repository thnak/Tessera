// SPDX-License-Identifier: MIT

#include "tessera/stage/builder.hpp"
#include "tessera/stage/frame.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cmath>
#include <limits>

// Frame expressions (ADR-126 slice 1, design section 4): the stack machine is total and bounded,
// a builder turns clock driven props into bindings, and the runtime writes only changed values.

namespace {

using namespace tessera::stage;

int g_failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        tessera::testing::err() << "stage_frame: FAIL " << what << "\n";
    }
}

FrameOp k(double v) {
    return {FrameOpCode::constant, v};
}
FrameOp op(FrameOpCode c) {
    return {c, 0.0};
}
FrameProgram prog(std::vector<FrameOp> ops) {
    return {std::move(ops)};
}
double eval(const FrameProgram& p, double elapsed = 0.0, double delta = 0.0,
            std::uint64_t frame = 0) {
    return evaluate_program(p, StageClock{elapsed, delta, frame});
}

void test_arithmetic_and_clock() {
    // elapsed * 0.4
    const FrameProgram turn = prog({op(FrameOpCode::clock_elapsed), k(0.4), op(FrameOpCode::mul)});
    expect(validate_program(turn).empty(), "turn program is valid");
    expect(reads_clock(turn), "turn reads the clock");
    expect(std::fabs(eval(turn, 2.5) - 1.0) < 1e-12, "elapsed * 0.4 at 2.5 s");
    expect(eval(prog({op(FrameOpCode::clock_frame)}), 0, 0, 7) == 7.0, "frame counter");
    expect(eval(prog({op(FrameOpCode::clock_delta)}), 0, 1.0 / 60.0) == 1.0 / 60.0, "delta");
    expect(!reads_clock(prog({k(1.0)})), "a constant does not read the clock");
}

void test_total_operations() {
    expect(eval(prog({k(1), k(0), op(FrameOpCode::div)})) == 0.0, "x / 0 is 0");
    expect(eval(prog({k(1), k(0), op(FrameOpCode::rem)})) == 0.0, "x % 0 is 0");
    expect(eval(prog({k(-4), op(FrameOpCode::sqrt)})) == 0.0, "sqrt of a negative is 0");
    expect(eval(prog({k(-1), k(0.5), op(FrameOpCode::pow)})) == 0.0, "pow producing NaN is 0");
    expect(eval(prog({k(1e308), k(10), op(FrameOpCode::mul)})) == 0.0, "overflow to infinity is 0");
    expect(eval(prog({k(-7), k(3), op(FrameOpCode::rem)})) == -1.0, "% keeps the dividend sign");
    expect(eval(prog({k(-7), k(3), op(FrameOpCode::mod)})) == 2.0, "mod keeps the divisor sign");
}

void test_functions() {
    expect(eval(prog({k(0), op(FrameOpCode::sin)})) == 0.0, "sin 0");
    expect(eval(prog({k(0), op(FrameOpCode::cos)})) == 1.0, "cos 0");
    expect(eval(prog({k(-3), op(FrameOpCode::abs)})) == 3.0, "abs");
    expect(eval(prog({k(2), k(5), op(FrameOpCode::min)})) == 2.0, "min");
    expect(eval(prog({k(2), k(5), op(FrameOpCode::max)})) == 5.0, "max");
    expect(eval(prog({k(9), k(0), k(1), op(FrameOpCode::clamp)})) == 1.0, "clamp");
    expect(eval(prog({k(1.5), op(FrameOpCode::floor)})) == 1.0, "floor");
    expect(eval(prog({k(1.5), op(FrameOpCode::ceil)})) == 2.0, "ceil");
    expect(eval(prog({k(0), k(10), k(0.25), op(FrameOpCode::mix)})) == 2.5, "mix");
    expect(eval(prog({k(0), k(1), k(0.5), op(FrameOpCode::smoothstep)})) == 0.5, "smoothstep mid");
    expect(eval(prog({k(0), k(1), k(-1), op(FrameOpCode::smoothstep)})) == 0.0, "smoothstep low");
    // test ? 3 : 4
    expect(eval(prog({k(1), k(3), k(4), op(FrameOpCode::select)})) == 3.0, "select then");
    expect(eval(prog({k(0), k(3), k(4), op(FrameOpCode::select)})) == 4.0, "select else");
    expect(eval(prog({k(1), k(2), op(FrameOpCode::less)})) == 1.0, "less");
    expect(eval(prog({k(1), k(0), op(FrameOpCode::logical_and)})) == 0.0, "and");
    expect(eval(prog({k(0), op(FrameOpCode::logical_not)})) == 1.0, "not");
}

void test_validation() {
    expect(!validate_program(prog({})).empty(), "an empty program is refused");
    expect(!validate_program(prog({op(FrameOpCode::add)})).empty(), "underflow is refused");
    expect(!validate_program(prog({k(1), k(2)})).empty(), "two values left is refused");
    FrameProgram big;
    big.ops.push_back(k(1));
    for (int i = 0; i < 31; ++i) {
        big.ops.push_back(k(1));
        big.ops.push_back(op(FrameOpCode::add));
    }
    big.ops.push_back(op(FrameOpCode::neg));
    expect(big.ops.size() == kMaxFrameOps, "built a program at the limit");
    expect(validate_program(big).empty(), "a program at the limit is valid");
    big.ops.push_back(op(FrameOpCode::neg));
    expect(validate_program(big).find("limit is 64") != std::string::npos,
           "65 operations is refused");
}

// A malformed program never indexes outside the evaluator's stack: build_stage evaluates initial
// values before its walk validates, so these reach evaluate_program (a libstdc++ assertion in
// Debug, an out-of-bounds read in Release, before the guard).
void test_malformed_programs_evaluate_to_zero() {
    expect(eval(prog({op(FrameOpCode::add)})) == 0.0, "an underflowing binary op is 0");
    expect(eval(prog({k(2), op(FrameOpCode::add)})) == 0.0, "a binary op with one value is 0");
    expect(eval(prog({k(1), k(2), op(FrameOpCode::select)})) == 0.0,
           "a ternary op with two values is 0");
    expect(eval(prog({op(FrameOpCode::clock_elapsed), k(0.4), op(FrameOpCode::mul),
                      op(FrameOpCode::add)}),
                2.0) == 0.0,
           "an underflow after valid ops is 0");
    FrameProgram deep;
    for (std::size_t i = 0; i <= kMaxFrameOps; ++i) {
        deep.ops.push_back(k(1));
    }
    expect(!validate_program(deep).empty(), "65 pushes are refused by validation");
    expect(eval(deep) == 0.0, "65 pushes evaluate to 0 instead of overflowing the stack");
}

ElementNode spinning_scene() {
    ElementProp alt{"alt", PropValue::str("A box turning on its axis"), {}};
    ElementProp rot{"rotation", {}, {}};
    rot.frame = {prog({k(0)}), prog({op(FrameOpCode::clock_elapsed), k(0.4), op(FrameOpCode::mul)}),
                 prog({k(0)})};
    ElementNode mesh{"Mesh",
                     {ElementProp{"name", PropValue::str("box"), {}}, rot},
                     {ElementNode{"BoxGeometry", {}, {}}, ElementNode{"BasicMaterial", {}, {}}}};
    return ElementNode{"Stage", {alt}, {mesh}};
}

void test_builder_and_runtime() {
    StageScene scene;
    BuildResult r = build_stage(spinning_scene(), scene);
    expect(r.ok, "the spinning scene builds");
    expect(r.frame_bindings.size() == 1, "one binding for the rotation");
    FrameRuntime runtime;
    runtime.bind(std::move(r.frame_bindings));
    expect(runtime.clock_driven(), "a Stage with a program is clock driven");
    (void)scene.take_dirty();
    FrameStepStats s0 = runtime.step(scene, StageClock{0.0, 1.0 / 60.0, 0});
    expect(s0.evaluated == 1 && s0.written == 1, "the first step writes the field");
    s0 = runtime.step(scene, StageClock{0.0, 1.0 / 60.0, 1});
    expect(s0.written == 0, "an unchanged value is not written");
    (void)scene.take_dirty();
    expect(scene.dirty_summary() == 0, "no dirty domain after an unchanged step");
    FrameStepStats s1 = runtime.step(scene, StageClock{1.0, 1.0 / 60.0, 60});
    expect(s1.written == 1, "a changed value is written");
    expect((scene.dirty_summary() & static_cast<std::uint8_t>(Domain::transform)) != 0,
           "a transform change raises the transform domain");
    const std::string at_one = scene.dump();
    StageScene twin;
    BuildResult r2 = build_stage(spinning_scene(), twin);
    FrameRuntime other;
    other.bind(std::move(r2.frame_bindings));
    (void)other.step(twin, StageClock{1.0, 1.0 / 60.0, 60});
    expect(twin.dump() == at_one, "the same clock gives the same scene");
}

void test_budget() {
    ElementNode root = spinning_scene();
    // a second clock driven mesh
    root.children.push_back(root.children[0]);
    StageScene scene;
    BuildResult r = build_stage(root, scene);
    expect(r.ok && r.frame_bindings.size() == 2, "two bindings");
    FrameRuntime runtime;
    runtime.bind(std::move(r.frame_bindings));
    const FrameStepStats s = runtime.step(scene, StageClock{1.0, 1.0 / 60.0, 60}, 6);
    // a binding costs 1 + 3 + 1 = 5 ops, so a budget of 6 evaluates exactly one
    expect(s.evaluated == 1 && s.skipped == 1, "an over-budget step skips the later binding");
}

void test_diagnostics() {
    ElementNode root = spinning_scene();
    root.children[0].props[1].frame.pop_back();
    StageScene scene;
    const std::size_t before = scene.object_count();
    expect(!build_stage(root, scene).ok, "a wrong component count is refused");
    root = spinning_scene();
    root.children[0].children[1].props.push_back(ElementProp{"color", {}, {prog({k(1)})}});
    BuildResult r = build_stage(root, scene);
    bool target = false;
    for (const Diagnostic& d : r.diagnostics) {
        target = target || d.code == "stage.frame_target";
    }
    expect(target, "a color cannot be clock driven");
    root = spinning_scene();
    root.children[0].props[1].frame[1].ops.push_back(op(FrameOpCode::add));
    r = build_stage(root, scene);
    bool expr = false;
    for (const Diagnostic& d : r.diagnostics) {
        expr = expr || d.code == "stage.frame_expr";
    }
    expect(expr, "a malformed program is stage.frame_expr");
    expect(scene.object_count() == before, "a refused tree builds nothing");
}

} // namespace

int main() {
    test_arithmetic_and_clock();
    test_total_operations();
    test_functions();
    test_validation();
    test_malformed_programs_evaluate_to_zero();
    test_builder_and_runtime();
    test_budget();
    test_diagnostics();
    if (g_failures == 0) {
        tessera::testing::err() << "stage_frame: all passed\n";
    }
    return g_failures == 0 ? 0 : 1;
}
