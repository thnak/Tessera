// SPDX-License-Identifier: MIT

// ADR-126 slice 1: the TSX front end of the Stage element catalog. `<Stage>` lowers to the additive
// IR `Stage` node and its elements to `Stage3D` nodes named by their catalog ids; `useStageClock`
// reads become `stage::clock.<field>` refs that only a Stage3D prop may hold; every front-end
// diagnostic of the ADR fires; the IR validates and matches a golden JSON.

#include "lowering_module_test_util.hpp"
#include "stage_ir_sample.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/frame_expr.hpp"
#include "tessera/compiler/ir/stage_props.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/stage/catalog.hpp"

#include <fstream>
#include <sstream>

namespace {

using namespace lowering_module_test;

ir::IrModule into_module(lowering::LoweredModule&& lowered) {
    ir::IrModule module;
    module.name = std::move(lowered.name);
    module.components = std::move(lowered.components);
    module.bindings = std::move(lowered.bindings);
    module.stylesheets = std::move(lowered.stylesheets);
    module.types = std::move(lowered.types);
    return module;
}

std::string validation_codes(ir::IrModule& module) {
    check(tessera::compiler::ids::assign_identity(module, "stage").has_value(),
          "identity assignment succeeds");
    std::string out;
    for (const auto& diagnostic : ir::validate(module)) {
        out += diagnostic.code + ";";
    }
    return out;
}

std::optional<ir::IrModule> lower_turntable() {
    Project project;
    project.add(parse_file("ui/Turntable.tsx", stage_ir_sample::kTurntable));
    auto result = project.lower("stage");
    check(result.has_value(), "the turntable lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    return into_module(std::move(*result));
}

const ir::Node* find_kind(const ir::Node& node, ir::NodeKind kind) {
    if (node.kind == kind) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_kind(child, kind)) {
            return found;
        }
    }
    return nullptr;
}

const ir::Node* find_element(const ir::Node& node, std::string_view element) {
    if (node.kind == ir::NodeKind::Stage3D && node.element == element) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_element(child, element)) {
            return found;
        }
    }
    return nullptr;
}

const ir::Expr* prop(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

void test_lowering() {
    auto module = lower_turntable();
    if (!module) {
        return;
    }
    check_eq(validation_codes(*module), "", "the lowered module validates");
    const ir::Node& root = module->components.front().root;
    const ir::Node* stage = find_kind(root, ir::NodeKind::Stage);
    check(stage != nullptr, "the Stage node is present");
    if (stage == nullptr) {
        return;
    }
    check_eq(std::string(ir::node_kind_name(stage->kind)), "Stage", "the Stage kind name");
    check(prop(*stage, "alt") != nullptr && prop(*stage, "alt")->kind == ir::ExprKind::Ref &&
              prop(*stage, "alt")->id == "prop::title",
          "alt reads a prop");
    check(prop(*stage, "className") != nullptr, "a box prop stays on the Stage node");
    check(prop(*stage, "maxTier") != nullptr, "the tier prop is kept");
    check(stage->children.size() == 4, "the Stage holds four 3D elements");
    for (const ir::Node& child : stage->children) {
        check(child.kind == ir::NodeKind::Stage3D, "a Stage child is a Stage3D");
    }
    const ir::Node* group = find_element(*stage, "Group");
    check(group != nullptr, "the Group element");
    if (group == nullptr) {
        return;
    }
    const ir::Expr* rotation = prop(*group, "rotation");
    check(rotation != nullptr && rotation->kind == ir::ExprKind::Array &&
              rotation->operands.size() == 3,
          "rotation is a three element array");
    check(rotation != nullptr && ir::reads_stage_clock(*rotation->operands[1]) &&
              !ir::reads_stage_clock(*rotation->operands[0]),
          "only the y component reads the clock");
    const ir::FrameExprCheck frame = ir::check_frame_expr(*rotation->operands[1]);
    check(frame.ok && frame.ops == 3, "elapsed * speed is three ops (clock, speed, mul)");
    const ir::Expr* scale = prop(*group, "scale");
    check(scale != nullptr && ir::check_frame_expr(*scale->operands[1]).ops == 6,
          "1 + sin(elapsed) * 0.1 is six ops");
    const ir::Expr* position = prop(*group, "position");
    check(position != nullptr && !ir::reads_stage_clock(*position->operands[1]),
          "a state read without the clock is an ordinary expression");
    const ir::Node* mesh = find_element(*stage, "Mesh");
    check(mesh != nullptr && mesh->children.size() == 2, "a Mesh holds its geometry and material");
    const ir::Node* material = find_element(*stage, "StandardMaterial");
    check(material != nullptr && prop(*material, "roughness") != nullptr &&
              ir::reads_stage_clock(*prop(*material, "roughness")),
          "a ternary over the clock frame is a frame expression");
    const ir::Node* gate = find_element(*stage, "TierGate");
    check(gate != nullptr && gate->children.size() == 1, "the TierGate keeps its content");
}

// The first diagnostic code of a component body that must not lower or validate; empty when
// accepted.
std::string first_error(const std::string& hooks, const std::string& body) {
    const std::string text =
        "export function A() {\n  const [flag, setFlag] = useState<bool>(false);\n" + hooks +
        "  return " + body + ";\n}\n";
    const auto fixture = parse_file_raw("ui/A.tsx", text);
    if (!fixture->parsed.ok()) {
        return "parse:" + (fixture->parsed.diagnostics.empty()
                               ? std::string()
                               : std::string(fixture->parsed.diagnostics.front().code));
    }
    if (fixture->analyzed.has_errors()) {
        return "analysis:" + std::string(fixture->analyzed.diagnostics.front().code);
    }
    const auto source = fixture->module_source();
    auto lowered = lowering::lower_module(source, "m");
    if (!lowered) {
        return std::string(lowered.error().front().code);
    }
    ir::IrModule module = into_module(std::move(*lowered));
    const std::string codes = validation_codes(module);
    return codes.empty() ? std::string() : codes.substr(0, codes.find(';'));
}

void expect(const std::string& hooks, const std::string& body, const std::string& code,
            const std::string& why) {
    check_eq(first_error(hooks, body), code, why);
}

void test_diagnostics() {
    const std::string clock = "  const clock = useStageClock();\n";
    const auto stage = [](const std::string& inner, const std::string& props = "alt=\"A scene\"") {
        return "<View><Stage " + props + ">" + inner + "</Stage></View>";
    };
    expect("", stage("<Group />"), "", "the plain form is accepted");
    expect("", stage("<Group />", ""), "TESSERA_STAGE_ALT", "a Stage needs alt text");
    expect("", stage("<Foo />"), "TESSERA_STAGE_UNKNOWN_ELEMENT", "an unknown element");
    expect("", stage("<Group wobble={1} />"), "TESSERA_STAGE_UNKNOWN_PROP", "an unknown prop");
    expect("", stage("<Group onClick={() => setFlag(true)} />"), "TESSERA_STAGE_UNSUPPORTED",
           "events of 3D elements arrive with the Stage host");
    expect("", stage("<Mesh><Group /></Mesh>"), "TESSERA_STAGE_BAD_CHILD",
           "a Group is not a Mesh child");
    expect("", stage("<Group><BoxGeometry /></Group>"), "TESSERA_STAGE_BAD_CHILD",
           "a geometry belongs in a Mesh");
    expect("", stage("<Stage alt=\"inner\" />"), "TESSERA_STAGE_NESTED", "a Stage inside a Stage");
    expect("", stage("<Group rotation={[0, 0, 0]} quaternion={[0, 0, 0, 1]} />"),
           "TESSERA_STAGE_ROTATION_CONFLICT", "rotation and quaternion together");
    expect("", stage("<Group position={[0, 0]} />"), "TESSERA_STAGE_PROP_TYPE",
           "a vec3 needs three numbers");
    expect("", stage("<Mesh><SphereGeometry radius={-1} /></Mesh>"), "TESSERA_STAGE_BAD_RANGE",
           "a literal radius outside its range");
    expect("", stage("<Group visible=\"yes\" />"), "TESSERA_STAGE_PROP_TYPE",
           "visible is a boolean");
    expect("", stage("<Group />", "alt=\"x\" minTier=\"ultra\""), "TESSERA_STAGE_BAD_RANGE",
           "an unknown tier name");
    expect("", stage("{flag && <Group />}"), "TESSERA_STAGE_DYNAMIC_CHILD",
           "conditional 3D elements are deferred");
    expect("", stage("text"), "TESSERA_STAGE_BAD_CHILD", "text inside a Stage");
    // The clock.
    expect(clock, stage("<Group rotation={[0, clock.elapsed, 0]} />"), "", "a frame expression");
    expect(clock, stage("<Group name={`n${clock.frame}`} />"), "TESSERA_STAGE_FRAME_EXPR",
           "a text prop cannot read the clock");
    expect(clock, stage("<Group position={[clock.elapsed % 2, Math.abs(clock.delta), 0]} />"), "",
           "% and Math.abs are in the grammar");
    expect(clock, stage("<Group position={[Math.round(clock.elapsed), 0, 0]} />"),
           "TESSERA_STAGE_FRAME_EXPR", "round is not a frame function");
    expect(clock, "<View aria-label={`${clock.elapsed}`}><Stage alt=\"x\" /></View>",
           "TESSERA_IR_STAGE_CLOCK", "the clock is only readable in Stage element props");
    expect(clock, "<View><Text>{clock.frame}</Text></View>", "TESSERA_IR_STAGE_CLOCK",
           "not in 2D text either");
    expect("  const c = useStageClock(1);\n", stage("<Group />"),
           "analysis:TESSERA_REACT_HOOK_FORM", "useStageClock takes no argument");
    expect("  const frame = useFrame();\n", stage("<Group />"), "analysis:TESSERA_REACT_TIMING_API",
           "there is no useFrame (ADR-090)");
    // The clock plus 31 additions of one is 63 operations; one more unary op makes 64, one more 65.
    std::string sum = "clock.elapsed";
    for (int i = 0; i < 31; ++i) {
        sum += " + 1";
    }
    expect(clock, stage("<Group position={[-(" + sum + "), 0, 0]} />"), "", "64 ops is the limit");
    expect(clock, stage("<Group position={[Math.abs(-(" + sum + ")), 0, 0]} />"),
           "TESSERA_STAGE_FRAME_EXPR", "65 ops is a compile error");
}

void test_validator_rules() {
    const auto mutated = [](auto&& mutate) {
        auto module = lower_turntable();
        if (!module) {
            return std::string("lowering failed");
        }
        ir::Node* stage =
            const_cast<ir::Node*>(find_kind(module->components.front().root, ir::NodeKind::Stage));
        mutate(*stage);
        return validation_codes(*module);
    };
    check_eq(
        mutated([](ir::Node& node) { node.children[0].style["color"] = ir::make_literal("red"); }),
        "TESSERA_IR_STAGE;", "a Stage3D carries no style");
    check_eq(mutated([](ir::Node& node) { node.children[0].condition = ir::make_literal(true); }),
             "TESSERA_IR_STAGE;", "a Stage3D is not conditional");
    check_eq(mutated([](ir::Node& node) { node.children[0].element.clear(); }),
             "TESSERA_IR_UNRESOLVED;", "a Stage3D needs its element id");
    check_eq(mutated([](ir::Node& node) { node.children[0].children.push_back(ir::Node{}); }),
             "TESSERA_IR_STAGE;TESSERA_IR_MISSING_ID;TESSERA_IR_SPAN;",
             "a Stage3D holds Stage3D children only (and the stray node has no id)");
    check_eq(mutated([](ir::Node& node) {
                 node.children[0].props["position"] = ir::make_ref("stage::clock.tick");
             }),
             "TESSERA_IR_STAGE_CLOCK;", "an unknown clock field");
    check_eq(mutated([](ir::Node& node) {
                 std::vector<ir::ExprPtr> args;
                 args.push_back(ir::make_ref("stage::clock.elapsed"));
                 node.children[0].props["intensity"] = ir::make_call("round", std::move(args));
             }),
             "TESSERA_IR_STAGE_FRAME;",
             "a function outside the frame set (round) in a clock expression");
}

// The IR cannot link the catalog, so it lists the Stage root props itself; this keeps the list
// equal.
void test_root_props_match_catalog() {
    const tessera::stage::ElementSpec* root = tessera::stage::find_element("Stage");
    check(root != nullptr, "the catalog has the Stage root");
    if (root == nullptr) {
        return;
    }
    check(root->props.size() == std::size(ir::kStageRootProps), "the same number of root props");
    for (const tessera::stage::PropSpec& spec : root->props) {
        check(ir::is_stage_root_prop(spec.name),
              "the IR knows the catalog root prop " + std::string(spec.name));
    }
}

void test_golden() {
    const auto module = lower_turntable();
    if (!module) {
        return;
    }
    const std::string actual = ir::to_text(ir::to_json(*module));
    check(actual.find("\"kind\": \"Stage3D\"") != std::string::npos,
          "the JSON writes the Stage3D kind");
    check(actual.find("\"stage::clock.elapsed\"") != std::string::npos,
          "the JSON writes the clock ref");
    const std::string path = std::string(TESSERA_IR_GOLDEN_DIR) + "/stage.json";
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::ofstream(path, std::ios::binary) << actual;
        check(false, "the golden was missing and has been written: review " + path);
        return;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    check_eq(actual, buffer.str(), "the stage module matches tests/golden/ir/stage.json");
}

} // namespace

int main() {
    test_lowering();
    test_diagnostics();
    test_validator_rules();
    test_root_props_match_catalog();
    test_golden();
    return finish("lowering stage tests");
}
