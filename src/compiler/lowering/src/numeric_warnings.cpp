// SPDX-License-Identifier: MIT

#include "numeric_warnings_internal.hpp"
#include "tessera/compiler/ir/numeric_expr_type.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"
#include "tessera/compiler/lowering/numeric_warnings.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {

namespace {

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

std::string_view strip(std::string_view type, std::string_view open) {
    if (type.size() > open.size() + 1 && starts_with(type, open) && type.back() == '>') {
        return type.substr(open.size(), type.size() - open.size() - 1);
    }
    return {};
}

bool is_equality(std::string_view op) {
    return op == "==" || op == "!=" || op == "===" || op == "!==";
}

bool is_relational(std::string_view op) {
    return op == "<" || op == "<=" || op == ">" || op == ">=";
}

bool is_arithmetic(std::string_view op) {
    return op == "+" || op == "-" || op == "*" || op == "/" || op == "%";
}

bool is_literal_int(const ir::Expr& expr, bool non_negative_only) {
    const auto* value = std::get_if<std::int64_t>(&expr.literal);
    return expr.kind == ir::ExprKind::Literal && value != nullptr &&
           (!non_negative_only || *value >= 0);
}

} // namespace

std::string NumericWalker::member_type(std::string type, std::string_view path) const {
    while (!path.empty() && !type.empty()) {
        const std::size_t dot = path.find('.');
        const std::string_view name = dot == std::string_view::npos ? path : path.substr(0, dot);
        if (const std::string_view inner = strip(type, "optional<"); !inner.empty()) {
            type = std::string(inner);
        }
        std::string next;
        for (const ir::RecordType& record : module_.types) {
            if (record.name != type) {
                continue;
            }
            for (const ir::RecordMember& member : record.members) {
                if (member.name == name) {
                    next = member.type;
                }
            }
        }
        type = std::move(next);
        path = dot == std::string_view::npos ? std::string_view{} : path.substr(dot + 1);
    }
    return type;
}

std::string NumericWalker::declared_type(std::string_view id) const {
    const std::size_t dot = id.find('.');
    const std::string_view base = id.substr(0, dot);
    const std::string_view rest = dot == std::string_view::npos ? "" : id.substr(dot + 1);
    std::string type;
    if (starts_with(base, "prop::")) {
        for (const ir::Prop& prop : component_->props) {
            if (prop.name == base.substr(6)) {
                type = prop.type;
            }
        }
    } else if (starts_with(base, "state::")) {
        for (const ir::State& state : component_->state) {
            if (state.id == base) {
                type = state.type;
            }
        }
    } else if (base.find("::") == std::string_view::npos) {
        const auto found = std::find_if(locals_.rbegin(), locals_.rend(),
                                        [&](const auto& local) { return local.first == base; });
        if (found != locals_.rend()) {
            type = found->second;
        }
    }
    return member_type(std::move(type), rest);
}

std::string NumericWalker::type_of(const ir::Expr& expr, bool lenient) const {
    const auto resolver = [this](const ir::Expr& ref) -> std::string {
        if (ref.kind == ir::ExprKind::Ref) {
            return declared_type(ref.id);
        }
        if (ref.kind == ir::ExprKind::ListIndex && !ref.operands.empty() && ref.operands[0] &&
            ref.operands[0]->kind == ir::ExprKind::Ref) {
            const std::string list = declared_type(ref.operands[0]->id);
            const std::string_view element = strip(list, "list<");
            return element.empty() ? std::string{} : member_type(std::string(element), ref.id);
        }
        return {};
    };
    return lenient ? ir::numeric_expr_type_lenient(expr, resolver)
                   : ir::numeric_expr_type(expr, resolver);
}

void NumericWalker::warn(const char* code, std::string message, std::string suggestion,
                         const ir::SourceSpan& at) {
    const std::string key = std::string(code) + "|" + std::to_string(at.offset) + "|" + message;
    if (!seen_.insert(key).second) {
        return;
    }
    warnings_.push_back(LoweringWarning{
        at.file, jsx::Diagnostic{code, jsx::Severity::Warning, std::move(message),
                                 jsx::ResolvedSpan{jsx::Span{at.offset, at.length},
                                                   jsx::Location{at.line, at.column},
                                                   jsx::Location{at.end_line, at.end_column}},
                                 std::move(suggestion), std::nullopt, at.file}});
}

void NumericWalker::check_binary(const ir::Expr& expr, const ir::SourceSpan& at) {
    if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
        return;
    }
    const std::string_view op = expr.op;
    const bool equality = is_equality(op);
    if (!is_arithmetic(op) && !equality && !is_relational(op)) {
        return;
    }
    const ir::Expr& left = *expr.operands[0];
    const ir::Expr& right = *expr.operands[1];
    const auto lt = ir::find_numeric_type(type_of(left));
    const auto rt = ir::find_numeric_type(type_of(right));
    if (!lt || !rt) {
        return;
    }
    const std::string tag = " in `" + std::string(op) + "`";
    if (equality && (!ir::is_integral(*lt) || !ir::is_integral(*rt))) {
        if (!ir::is_integral(*lt) && !ir::is_integral(*rt)) {
            warn("TESSERA_NUM_FLOAT_EQUALITY",
                 std::string("comparing `") + std::string(lt->name) + "` and `" +
                     std::string(rt->name) + "` with `" + std::string(op) +
                     "` tests exact bit equality, and rounding makes equal-looking values differ",
                 "compare with a tolerance: `abs(a - b) < 0.0001`", at);
        } else {
            warn("TESSERA_NUM_FLOAT_INT_COMPARE",
                 std::string("comparing a `") +
                     std::string(ir::is_integral(*lt) ? rt->name : lt->name) +
                     "` with an integer (`" +
                     std::string(ir::is_integral(*lt) ? lt->name : rt->name) + "`) using `" +
                     std::string(op) + "` converts the integer to floating point first",
                 "convert explicitly, `toInt(x)` or `double(n)`, or compare with a tolerance", at);
        }
        return;
    }
    if (!ir::is_integral(*lt) || !ir::is_integral(*rt)) {
        return;
    }
    const std::string common =
        ir::common_numeric_type(std::string(lt->name), std::string(rt->name));
    const auto result = ir::find_numeric_type(common);
    if (!result || result->kind != ir::NumericKind::Unsigned) {
        return;
    }
    const bool left_signed = lt->kind == ir::NumericKind::Signed;
    const bool right_signed = rt->kind == ir::NumericKind::Signed;
    // A non-negative integer literal converts without changing its value, so it is not a mix.
    // The result is unsigned, so a signed operand here is converted to it.
    const bool mixed = (left_signed && !is_literal_int(left, true)) ||
                       (right_signed && !is_literal_int(right, true));
    if (mixed) {
        warn("TESSERA_NUM_SIGN_MIX",
             std::string("mixing signed `") + std::string(left_signed ? lt->name : rt->name) +
                 "` and unsigned `" + std::string(left_signed ? rt->name : lt->name) + "`" + tag +
                 ": C++ converts the signed value to unsigned, so a negative value wraps",
             "cast one side so both have one signedness, for example `int32_t(x)` or `uint32_t(x)`",
             at);
    }
    if (op == "-") {
        warn("TESSERA_NUM_UNSIGNED_WRAP",
             "unsigned subtraction (`" + std::string(result->name) +
                 "`) wraps around instead of going below 0",
             "compare first (`a >= b ? a - b : 0`) or compute in a signed type, for example "
             "`int64_t(a) - int64_t(b)`",
             at);
    }
}

void NumericWalker::visit(const ir::Expr& expr, const ir::SourceSpan& at) {
    switch (expr.kind) {
    case ir::ExprKind::Binary:
        check_binary(expr, at);
        break;
    case ir::ExprKind::ListIndex:
        if (expr.operands.size() > 1 && expr.operands[1]) {
            const auto index = ir::find_numeric_type(type_of(*expr.operands[1]));
            if (index && !ir::is_integral(*index)) {
                warn("TESSERA_NUM_FLOAT_INDEX",
                     std::string("a `") + std::string(index->name) +
                         "` is used as a list index; the fraction is dropped and large values lose "
                         "precision",
                     "convert it first: `toInt(x)` or `floor(x)`", at);
            }
        }
        break;
    default:
        break;
    }
    const std::size_t scope = locals_.size();
    if (expr.kind == ir::ExprKind::ListFilter || expr.kind == ir::ExprKind::ListMap ||
        expr.kind == ir::ExprKind::ListSort || expr.kind == ir::ExprKind::ListReduce) {
        // The bindings shadow outer names; their types are not tracked.
        for (const std::string* name : {&expr.id, &expr.id2}) {
            if (!name->empty()) {
                locals_.emplace_back(*name, std::string{});
            }
        }
    }
    for (const ir::ExprPtr& operand : expr.operands) {
        if (operand) {
            visit(*operand, at);
        }
    }
    for (const ir::TemplatePart& part : expr.parts) {
        if (part.expr) {
            visit(*part.expr, at);
        }
    }
    for (const ir::RecordField& field : expr.fields) {
        if (field.value) {
            visit(*field.value, at);
        }
    }
    locals_.resize(scope);
}

void NumericWalker::check_store(const ir::Expr& value, std::string_view target_type,
                                std::string_view what, const ir::SourceSpan& at) {
    const auto to = ir::find_numeric_type(target_type);
    const auto from = ir::find_numeric_type(type_of(value, true));
    if (!to || !from) {
        return;
    }
    const bool narrows = ir::is_integral(*to) ? (!ir::is_integral(*from) || from->bits > to->bits)
                                              : (!ir::is_integral(*from) && from->bits > to->bits);
    if (!narrows) {
        return;
    }
    warn("TESSERA_NUM_NARROWING",
         std::string("storing a `") + std::string(from->name) + "` value into " +
             std::string(what) + " of type `" + std::string(to->name) + "` narrows it silently",
         "write the conversion: `" + std::string(to->name) + "(x)`, or `toInt(x)` for an `int`",
         at);
}

void NumericWalker::walk_actions(const std::vector<ir::Action>& actions, const ir::SourceSpan& at) {
    for (const ir::Action& action : actions) {
        const std::size_t scope = locals_.size();
        if (action.kind == ir::ActionKind::Set && !action.item.empty()) {
            locals_.emplace_back(action.item, declared_type(action.target)); // the updater's param
        }
        for (const ir::ExprPtr* expr : {&action.value, &action.guard}) {
            if (*expr) {
                visit(**expr, at);
            }
        }
        for (const ir::ExprPtr& arg : action.args) {
            if (arg) {
                visit(*arg, at);
            }
        }
        if (action.kind == ir::ActionKind::Set && action.value) {
            check_store(*action.value, declared_type(action.target),
                        "state `" + action.target.substr(7) + "`", at);
        }
        if (action.kind == ir::ActionKind::ForEach) {
            std::string element;
            if (action.value && action.value->kind == ir::ExprKind::Ref) {
                element = std::string(strip(declared_type(action.value->id), "list<"));
            }
            locals_.emplace_back(action.item, std::move(element));
        }
        if (!action.result.empty()) {
            locals_.emplace_back(action.result, action.result_type);
        }
        ir::for_each_child_list(
            action, [&](const std::vector<ir::Action>& list) { walk_actions(list, at); });
        locals_.resize(scope);
    }
}

void NumericWalker::walk_node(const ir::Node& node) {
    const ir::SourceSpan& at = node.source.file.empty() ? component_->source : node.source;
    const std::size_t scope = locals_.size();
    if (node.loop) {
        if (node.loop->source) {
            visit(*node.loop->source, at);
        }
        std::string element;
        if (const ir::Expr* source =
                node.loop->source ? ir::list_source_ref(*node.loop->source) : nullptr) {
            element = std::string(strip(declared_type(source->id), "list<"));
        }
        locals_.emplace_back(node.loop->item, std::move(element));
        if (!node.loop->index.empty()) {
            locals_.emplace_back(node.loop->index, "int");
        }
    }
    const auto expr = [&](const ir::ExprPtr& value) {
        if (value) {
            visit(*value, at);
        }
    };
    expr(node.key);
    expr(node.text);
    expr(node.condition);
    expr(node.provider_value);
    expr(node.slot_index);
    for (const auto& [name, value] : node.props) {
        expr(value);
    }
    for (const auto& [name, value] : node.style) {
        expr(value);
    }
    if (node.kind == ir::NodeKind::Component) {
        for (const ir::Component& callee : module_.components) {
            if (callee.id != node.component) {
                continue;
            }
            for (const auto& [name, value] : node.props) {
                for (const ir::Prop& prop : callee.props) {
                    if (value && prop.name == name) {
                        check_store(*value, prop.type, "prop `" + name + "`", at);
                    }
                }
            }
        }
    }
    for (const ir::Node& child : node.children) {
        walk_node(child);
    }
    for (const ir::Node* extra : {node.fallback.get(), node.item_template.get()}) {
        if (extra != nullptr) {
            walk_node(*extra);
        }
    }
    locals_.resize(scope);
}

void NumericWalker::walk_component(const ir::Component& component) {
    component_ = &component;
    locals_.clear();
    for (const ir::Handler& handler : component.handlers) {
        locals_.clear();
        for (const ir::Param& param : handler.params) {
            locals_.emplace_back(param.name, param.type);
        }
        for (const std::string& capture : handler.captures) {
            locals_.emplace_back(capture, std::string{});
        }
        const ir::SourceSpan& at = handler.source.file.empty() ? component.source : handler.source;
        walk_actions(handler.actions, at);
    }
    locals_.clear();
    walk_node(component.root);
}

} // namespace tessera::compiler::lowering::internal

namespace tessera::compiler::lowering {

std::vector<LoweringWarning> numeric_warnings(const LoweredModule& module) {
    internal::NumericWalker walker(module);
    for (const ir::Component& component : module.components) {
        walker.walk_component(component);
    }
    return walker.take();
}

} // namespace tessera::compiler::lowering
