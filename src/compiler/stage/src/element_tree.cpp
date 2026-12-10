// SPDX-License-Identifier: MIT

#include "tessera/compiler/stage/element_tree.hpp"

#include "tessera/compiler/ir/frame_expr.hpp"
#include "tessera/compiler/ir/frame_compile.hpp"
#include "tessera/stage/catalog.hpp"

#include <cstddef>
#include <optional>
#include <utility>

namespace tessera::compiler::stage_ir {
namespace {

using eval::Evaluator;
using eval::Scope;
using eval::Value;

std::size_t components(stage::PropType type) {
    switch (type) {
    case stage::PropType::vec2:
        return 2;
    case stage::PropType::vec3:
        return 3;
    case stage::PropType::vec4:
    case stage::PropType::quaternion:
        return 4;
    default:
        return 1;
    }
}

bool is_vector(stage::PropType type) {
    return components(type) > 1;
}

struct Converter {
    Evaluator& evaluator;
    const Scope& scope;
    std::optional<TreeError> error;

    void fail(std::string code, std::string message, const std::string& path) {
        if (!error) {
            error = TreeError{std::move(code), std::move(message), path};
        }
    }

    std::optional<Value> evaluate(const ir::Expr& expr, const std::string& path) {
        auto value = evaluator.evaluate(expr, scope);
        if (!value) {
            fail("stage.eval", value.error().code + ": " + value.error().message, path);
            return std::nullopt;
        }
        return std::move(*value);
    }

    std::optional<double> number_of(const ir::Expr& expr, const std::string& path) {
        const auto value = evaluate(expr, path);
        if (!value) {
            return std::nullopt;
        }
        if (value->is_number()) {
            return value->number();
        }
        if (const bool* b = value->as_bool()) {
            return *b ? 1.0 : 0.0;
        }
        fail("stage.prop_type", "expected a number, got " + std::string(eval::type_name(*value)),
             path);
        return std::nullopt;
    }

    // One numeric component: a program when the expression reads the clock, else a constant. The
    // constants of the program's clock free subtrees are computed here.
    std::optional<stage::FrameProgram> program_of(const ir::Expr& expr, const std::string& path) {
        ir::CompiledFrame compiled = ir::compile_frame_expr(expr);
        if (!compiled.error.empty()) {
            fail("stage.frame_expr", compiled.error, path);
            return std::nullopt;
        }
        for (const ir::FrameInput& input : compiled.inputs) {
            const auto v = number_of(*input.expr, path);
            if (!v) {
                return std::nullopt;
            }
            compiled.program.ops[input.op_index].value = *v;
        }
        return std::move(compiled.program);
    }

    void convert_prop(const stage::PropSpec& spec, const std::string& name, const ir::Expr& expr,
                      stage::ElementNode& out, const std::string& path) {
        stage::ElementProp prop;
        prop.name = name;
        const std::size_t n = components(spec.type);
        const bool numeric = spec.type == stage::PropType::number ||
                             spec.type == stage::PropType::boolean || is_vector(spec.type);
        const bool array = expr.kind == ir::ExprKind::Array;
        bool clock = ir::reads_stage_clock(expr);
        if (clock && !numeric) {
            fail("stage.frame_expr", "prop '" + name + "' is not numeric and cannot read the clock",
                 path);
            return;
        }
        if (is_vector(spec.type) && array && expr.operands.size() != n) {
            fail("stage.prop_type", "prop '" + name + "' expects " + std::to_string(n) + " numbers",
                 path);
            return;
        }
        if (clock) {
            const std::size_t count = is_vector(spec.type) ? n : 1;
            for (std::size_t i = 0; i < count; ++i) {
                const ir::Expr& part = is_vector(spec.type) && array ? *expr.operands[i] : expr;
                auto program = program_of(part, path);
                if (!program) {
                    return;
                }
                prop.frame.push_back(std::move(*program));
            }
            out.props.push_back(std::move(prop));
            return;
        }
        if (numeric) {
            if (is_vector(spec.type) && array) {
                for (std::size_t i = 0; i < n; ++i) {
                    const auto v = number_of(*expr.operands[i], path);
                    if (!v) {
                        return;
                    }
                    prop.value.numbers.push_back(*v);
                }
            } else if (is_vector(spec.type)) {
                const auto v = evaluate(expr, path);
                if (!v) {
                    return;
                }
                const eval::List* list = v->as_list();
                if (list == nullptr) {
                    fail("stage.prop_type", "prop '" + name + "' expects a list of numbers", path);
                    return;
                }
                for (const Value& item : *list) {
                    if (!item.is_number()) {
                        fail("stage.prop_type", "prop '" + name + "' expects numbers", path);
                        return;
                    }
                    prop.value.numbers.push_back(item.number());
                }
            } else {
                const auto v = number_of(expr, path);
                if (!v) {
                    return;
                }
                prop.value.numbers.push_back(*v);
            }
            out.props.push_back(std::move(prop));
            return;
        }
        const auto v = evaluate(expr, path);
        if (!v) {
            return;
        }
        if (spec.type == stage::PropType::tier && v->is_number()) {
            prop.value = stage::PropValue::num(v->number());
        } else if (const std::string* s = v->as_string()) {
            prop.value = stage::PropValue::str(*s);
        } else {
            fail("stage.prop_type", "prop '" + name + "' expects text", path);
            return;
        }
        out.props.push_back(std::move(prop));
    }

    stage::ElementNode convert(const ir::Node& node, const std::string& path, bool root) {
        stage::ElementNode out;
        out.element = root ? "Stage" : node.element;
        const stage::ElementSpec* spec = stage::find_element(out.element);
        for (const auto& [name, value] : node.props) {
            if (!value) {
                continue;
            }
            const stage::PropSpec* prop = spec != nullptr ? stage::find_prop(*spec, name) : nullptr;
            if (prop == nullptr) {
                if (root) {
                    continue; // a 2D box prop of the Stage element
                }
                // Keep the name so the builder reports the unknown prop with its path.
                stage::ElementProp unknown;
                unknown.name = name;
                out.props.push_back(std::move(unknown));
                continue;
            }
            convert_prop(*prop, name, *value, out, path);
        }
        std::vector<std::pair<std::string, std::size_t>> seen;
        for (const ir::Node& child : node.children) {
            if (child.kind != ir::NodeKind::Stage3D) {
                fail("stage.node", "a Stage holds Stage3D nodes only", path);
                continue;
            }
            std::size_t index = 0;
            bool found = false;
            for (auto& s : seen) {
                if (s.first == child.element) {
                    index = s.second++;
                    found = true;
                }
            }
            if (!found) {
                seen.emplace_back(child.element, 1);
            }
            out.children.push_back(convert(
                child, path + "/" + child.element + "[" + std::to_string(index) + "]", false));
        }
        return out;
    }
};

} // namespace

std::expected<stage::ElementNode, TreeError> element_tree_from_ir(const ir::Node& stage,
                                                                  eval::Evaluator& evaluator,
                                                                  const eval::Scope& scope) {
    if (stage.kind != ir::NodeKind::Stage) {
        return std::unexpected(TreeError{"stage.node", "the root is not a Stage node", "Stage"});
    }
    Converter converter{evaluator, scope, std::nullopt};
    stage::ElementNode root = converter.convert(stage, "Stage", true);
    if (converter.error) {
        return std::unexpected(std::move(*converter.error));
    }
    return root;
}

} // namespace tessera::compiler::stage_ir
