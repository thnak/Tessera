// SPDX-License-Identifier: MIT

#include "emit_stage.hpp"
#include "expr/emit_expr.hpp"
#include "tessera/compiler/ir/frame_compile.hpp"
#include "tessera/compiler/ir/frame_expr.hpp"
#include "tessera/compiler/ir/stage_props.hpp"

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

enum class ValueKind : std::uint8_t { number, text };

std::string number_text(double v) {
    char buffer[64];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof buffer, v);
    std::string out(buffer, result.ptr);
    if (out.find_first_of(".eEn") == std::string::npos) {
        out += ".0";
    }
    return out;
}

std::string_view op_name(stage::FrameOpCode code) {
    using stage::FrameOpCode;
    switch (code) {
    case FrameOpCode::constant:
        return "constant";
    case FrameOpCode::clock_elapsed:
        return "clock_elapsed";
    case FrameOpCode::clock_delta:
        return "clock_delta";
    case FrameOpCode::clock_frame:
        return "clock_frame";
    case FrameOpCode::add:
        return "add";
    case FrameOpCode::sub:
        return "sub";
    case FrameOpCode::mul:
        return "mul";
    case FrameOpCode::div:
        return "div";
    case FrameOpCode::rem:
        return "rem";
    case FrameOpCode::neg:
        return "neg";
    case FrameOpCode::logical_not:
        return "logical_not";
    case FrameOpCode::less:
        return "less";
    case FrameOpCode::less_equal:
        return "less_equal";
    case FrameOpCode::greater:
        return "greater";
    case FrameOpCode::greater_equal:
        return "greater_equal";
    case FrameOpCode::equal:
        return "equal";
    case FrameOpCode::not_equal:
        return "not_equal";
    case FrameOpCode::logical_and:
        return "logical_and";
    case FrameOpCode::logical_or:
        return "logical_or";
    case FrameOpCode::select:
        return "select";
    case FrameOpCode::sin:
        return "sin";
    case FrameOpCode::cos:
        return "cos";
    case FrameOpCode::tan:
        return "tan";
    case FrameOpCode::abs:
        return "abs";
    case FrameOpCode::min:
        return "min";
    case FrameOpCode::max:
        return "max";
    case FrameOpCode::clamp:
        return "clamp";
    case FrameOpCode::floor:
        return "floor";
    case FrameOpCode::ceil:
        return "ceil";
    case FrameOpCode::sqrt:
        return "sqrt";
    case FrameOpCode::pow:
        return "pow";
    case FrameOpCode::mix:
        return "mix";
    case FrameOpCode::smoothstep:
        return "smoothstep";
    case FrameOpCode::mod:
        return "mod";
    }
    return "constant";
}

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

// The declared IR type of a reference, or empty.
std::string ref_type(const ir::Component& component, std::string_view id) {
    const std::string base(id.substr(0, id.find('.')));
    for (const ir::State& state : component.state) {
        if (state.id == base) {
            return state.type;
        }
    }
    for (const ir::Prop& prop : component.props) {
        if ("prop::" + prop.name == base) {
            return prop.type;
        }
    }
    for (const ir::AnimatedValue& anim : component.animated_values) {
        if (anim.id == base) {
            return anim.type;
        }
    }
    return {};
}

// Whether an expression yields text (a string) or a number; booleans are the numbers 0 and 1, which
// is how stage::PropValue holds them. The catalog is not linked here (codegen sees the IR only), so
// the kind comes from the expression and the declared types of what it reads.
ValueKind kind_of(const ir::Expr& e, const ir::Component& component) {
    switch (e.kind) {
    case ir::ExprKind::Literal:
        return std::holds_alternative<std::string>(e.literal) ? ValueKind::text : ValueKind::number;
    case ir::ExprKind::Template:
        return ValueKind::text;
    case ir::ExprKind::Ref:
        return ref_type(component, e.id) == "string" ? ValueKind::text : ValueKind::number;
    case ir::ExprKind::Conditional:
        return e.operands.size() == 3 && e.operands[1] ? kind_of(*e.operands[1], component)
                                                       : ValueKind::number;
    case ir::ExprKind::Call: {
        constexpr std::string_view texts[] = {"trim",    "toUpperCase",  "toLowerCase",
                                              "toFixed", "formatNumber", "slice"};
        for (const std::string_view name : texts) {
            if (e.id == name) {
                return ValueKind::text;
            }
        }
        return ValueKind::number;
    }
    case ir::ExprKind::Binary:
        if (e.op == "+" && e.operands.size() == 2 && e.operands[0] && e.operands[1] &&
            (kind_of(*e.operands[0], component) == ValueKind::text ||
             kind_of(*e.operands[1], component) == ValueKind::text)) {
            return ValueKind::text;
        }
        return ValueKind::number;
    default:
        return ValueKind::number;
    }
}

struct Emitter {
    CppWriter& writer;
    const ir::Component& component;
    const ir::IrModule& module;
    std::string& error;
    unsigned next_var = 0;

    void begin_scope() {
        writer.line("{");
        ++writer.indent;
    }
    void end_scope() {
        --writer.indent;
        writer.line("}");
    }

    bool expr_text(const ir::Expr& e, std::string& out) {
        const ExprEmission emission = emit_expr(e, component, {}, module.types);
        if (!emission.error.empty()) {
            return fail(error, "a Stage prop: " + emission.error);
        }
        out = emission.text;
        return true;
    }

    bool number_expr(const ir::Expr& e, std::string& out) {
        std::string text;
        if (!expr_text(e, text)) {
            return false;
        }
        out = "static_cast<double>(" + text + ")";
        return true;
    }

    bool program(const ir::Expr& part, std::string& out) {
        const ir::CompiledFrame compiled = ir::compile_frame_expr(part);
        if (!compiled.error.empty()) {
            return fail(error, "a Stage frame expression: " + compiled.error);
        }
        out = "tessera::stage::FrameProgram{{";
        for (std::size_t i = 0; i < compiled.program.ops.size(); ++i) {
            const stage::FrameOp& op = compiled.program.ops[i];
            std::string value = number_text(op.value);
            for (const ir::FrameInput& input : compiled.inputs) {
                if (input.op_index == i && !number_expr(*input.expr, value)) {
                    return false;
                }
            }
            out += std::string(i == 0 ? "" : ", ") +
                   "{tessera::stage::FrameOpCode::" + std::string(op_name(op.code)) + ", " + value +
                   "}";
        }
        out += "}}";
        return true;
    }

    bool prop(const std::string& var, const std::string& name, const ir::Expr& e) {
        const std::string quoted_name = literal_text(ir::LiteralValue{name});
        const bool array = e.kind == ir::ExprKind::Array;
        if (ir::reads_stage_clock(e)) {
            begin_scope();
            writer.line("tessera::stage::ElementProp frame_prop;");
            writer.line("frame_prop.name = " + quoted_name + ";");
            if (array) {
                for (const ir::ExprPtr& part : e.operands) {
                    std::string text;
                    if (!part || !program(*part, text)) {
                        return false;
                    }
                    writer.line("frame_prop.frame.push_back(" + text + ");");
                }
            } else {
                std::string text;
                if (!program(e, text)) {
                    return false;
                }
                writer.line("frame_prop.frame.push_back(" + text + ");");
            }
            writer.line(var + ".props.push_back(std::move(frame_prop));");
            end_scope();
            return true;
        }
        std::string value;
        if (array) {
            value = "tessera::stage::PropValue::vec({";
            for (std::size_t i = 0; i < e.operands.size(); ++i) {
                std::string text;
                if (!e.operands[i] || !number_expr(*e.operands[i], text)) {
                    return false;
                }
                value += (i == 0 ? "" : ", ") + text;
            }
            value += "})";
        } else if (e.kind == ir::ExprKind::Ref &&
                   ref_type(component, e.id).rfind("list<", 0) == 0) {
            std::string text;
            if (!expr_text(e, text)) {
                return false;
            }
            value = "tessera::stage::PropValue::vec(std::vector<double>((" + text + ").begin(), (" +
                    text + ").end()))";
        } else if (kind_of(e, component) == ValueKind::text) {
            std::string text;
            if (!expr_text(e, text)) {
                return false;
            }
            value = "tessera::stage::PropValue::str(std::string(" + text + "))";
        } else {
            std::string text;
            if (!number_expr(e, text)) {
                return false;
            }
            value = "tessera::stage::PropValue::num(" + text + ")";
        }
        writer.line(var + ".props.push_back(tessera::stage::ElementProp{" + quoted_name + ", " +
                    value + ", {}});");
        return true;
    }

    bool element(const ir::Node& node, const std::string& var, bool root) {
        writer.line(var + ".element = " +
                    literal_text(ir::LiteralValue{root ? std::string("Stage") : node.element}) +
                    ";");
        for (const auto& [name, value] : node.props) {
            if (!value || (root && !ir::is_stage_root_prop(name))) {
                continue;
            }
            if (!prop(var, name, *value)) {
                return false;
            }
        }
        for (const ir::Node& child : node.children) {
            const std::string child_var = "el_" + std::to_string(next_var++);
            begin_scope();
            writer.line("tessera::stage::ElementNode& " + child_var + " = " + var +
                        ".children.emplace_back();");
            if (!element(child, child_var, false)) {
                return false;
            }
            end_scope();
        }
        return true;
    }
};

} // namespace

std::vector<const ir::Node*> collect_stage_nodes(const ir::Node& root) {
    std::vector<const ir::Node*> out;
    const auto walk = [&](auto&& self, const ir::Node& node) -> void {
        if (node.kind == ir::NodeKind::Stage) {
            out.push_back(&node);
            return;
        }
        for (const ir::Node& child : node.children) {
            self(self, child);
        }
        if (node.fallback) {
            self(self, *node.fallback);
        }
        if (node.item_template) {
            self(self, *node.item_template);
        }
    };
    walk(walk, root);
    return out;
}

unsigned descendant_count(const ir::Node& node) {
    unsigned total = 0;
    for (const ir::Node& child : node.children) {
        total += 1 + descendant_count(child);
    }
    return total;
}

void emit_stage_fields(CppWriter& writer, const DynamicPlan& plan) {
    for (const StageSite& site : plan.stages) {
        const std::string k = std::to_string(site.index);
        writer.line("// ADR-126: `<Stage>` " + site.node->id +
                    ". The scene is built by stage::build_stage from the element tree below.");
        writer.line("tessera::stage::StageScene stage_" + k + "_scene_;");
        writer.line("tessera::stage::FrameRuntime stage_" + k + "_frames_;");
        writer.line("tessera::stage::ElementNode stage_" + k + "_tree_;");
        writer.line("tessera::stage::StageDeclaration stage_" + k + "_declaration_;");
        writer.line("std::vector<tessera::stage::Diagnostic> stage_" + k + "_diagnostics_;");
        writer.line("bool stage_" + k + "_built_ = false;");
    }
}

void emit_stage_declarations(CppWriter& writer, const DynamicPlan& plan) {
    for (const StageSite& site : plan.stages) {
        const std::string k = std::to_string(site.index);
        writer.line("tessera::stage::ElementNode stage_tree_" + k + "() const;");
        writer.line("void update_stage_" + k + "();");
    }
}

void emit_stage_accessors(CppWriter& writer, const ir::Node& root) {
    const std::vector<const ir::Node*> stages = collect_stage_nodes(root);
    for (std::size_t i = 0; i < stages.size(); ++i) {
        const std::string k = std::to_string(i);
        writer.line("// ADR-126: the scene of `<Stage>` " + stages[i]->id +
                    ". Step its frame expressions with stage_frames_" + k + "().step(...).");
        writer.line("[[nodiscard]] const tessera::stage::StageScene& stage_scene_" + k +
                    "() const { return stage_" + k + "_scene_; }");
        writer.line("[[nodiscard]] tessera::stage::StageScene& stage_scene_mut_" + k +
                    "() { return stage_" + k + "_scene_; }");
        writer.line("[[nodiscard]] tessera::stage::FrameRuntime& stage_frames_" + k +
                    "() { return stage_" + k + "_frames_; }");
        writer.line("[[nodiscard]] const tessera::stage::StageDeclaration& stage_declaration_" + k +
                    "() const { return stage_" + k + "_declaration_; }");
        writer.line(
            "[[nodiscard]] const std::vector<tessera::stage::Diagnostic>& stage_diagnostics_" + k +
            "() const { return stage_" + k + "_diagnostics_; }");
    }
}

bool emit_stage_sources(CppWriter& writer, const ir::Component& component,
                        const ir::IrModule& module, const DynamicPlan& plan, std::string& error) {
    for (const StageSite& site : plan.stages) {
        const std::string k = std::to_string(site.index);
        writer.open("tessera::stage::ElementNode " + component.name + "::stage_tree_" + k +
                    "() const");
        writer.line("tessera::stage::ElementNode root;");
        Emitter emitter{writer, component, module, error};
        if (!emitter.element(*site.node, "root", true)) {
            return false;
        }
        writer.line("return root;");
        writer.close("");
        writer.line("");
        writer.open("void " + component.name + "::update_stage_" + k + "()");
        writer.line("tessera::stage::ElementNode next = stage_tree_" + k + "();");
        writer.line("if (stage_" + k + "_built_ && next == stage_" + k + "_tree_) {");
        ++writer.indent;
        writer.line("return;");
        --writer.indent;
        writer.line("}");
        writer.line("tessera::stage::StageScene scene;");
        writer.line(
            "tessera::stage::BuildResult result = tessera::stage::build_stage(next, scene);");
        writer.line("stage_" + k + "_diagnostics_ = std::move(result.diagnostics);");
        writer.line("stage_" + k + "_tree_ = std::move(next);");
        writer.line("stage_" + k + "_built_ = true;");
        writer.line("if (!result.ok) {");
        ++writer.indent;
        writer.line("return; // a rejected tree keeps the previous scene (ADR-126)");
        --writer.indent;
        writer.line("}");
        writer.line("stage_" + k + "_scene_ = std::move(scene);");
        writer.line("stage_" + k + "_declaration_ = std::move(result.declaration);");
        writer.line("stage_" + k + "_frames_.bind(std::move(result.frame_bindings));");
        writer.close("");
        writer.line("");
    }
    return true;
}

void emit_stage_update(CppWriter& writer, const DynamicPlan& plan) {
    for (const StageSite& site : plan.stages) {
        writer.line("update_stage_" + std::to_string(site.index) + "();");
    }
}

} // namespace tessera::compiler::codegen::internal
