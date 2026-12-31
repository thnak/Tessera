// SPDX-License-Identifier: MIT
//
// A forward taint over value-preserving copies, with two backward steps: into the expression a
// secure field edits, and from a callee prop that feeds such a field to what the caller passes
// (decisions/ADR-164).

#include "tessera/compiler/ir/secret_state.hpp"

#include <algorithm>
#include <utility>

namespace tessera::compiler::ir {
namespace {

using Names = std::set<std::string, std::less<>>;

// `state::user.name` is `state::user`; a parameter `e.target.value` is `e`.
std::string_view base_of(std::string_view id) {
    const std::size_t scope = id.find("::");
    const std::size_t dot = id.find('.', scope == std::string_view::npos ? 0 : scope + 2);
    return id.substr(0, dot);
}

// Calls whose result says something about a secret without carrying it.
bool derives_only(std::string_view callee) {
    return callee == "length" || callee == "includes" || callee == "startsWith" ||
           callee == "endsWith" || callee == "indexOf";
}

struct Facts {
    Names cells;                                      // state, prop, env and loop item names
    std::map<std::string, Names, std::less<>> locals; // by handler id
    Names sink_props;                                 // `prop::x` that feeds a secure field
};

struct Instance {
    const Component* caller = nullptr;
    const Node* node = nullptr;
};

class Analysis {
public:
    explicit Analysis(const IrModule& module)
        : module_(module) {
        for (const Component& component : module_.components) {
            visit(component.root, [&](const Node& node) {
                node.secret_text = false;
                if (const Component* callee = callee_of(node)) {
                    instances_[callee].push_back({&component, &node});
                }
            });
        }
    }

    SecretReport run() {
        do {
            changed_ = false;
            for (const Component& component : module_.components) {
                pass(component);
            }
        } while (changed_);
        for (const Component& component : module_.components) {
            publish(component);
        }
        return std::move(report_);
    }

private:
    // A node names its component `comp::Name`; hand-built IR may name it bare.
    const Component* callee_of(const Node& node) const {
        if (node.kind != NodeKind::Component) {
            return nullptr;
        }
        const auto found = std::ranges::find_if(module_.components, [&](const Component& entry) {
            return node.component == entry.id || node.component == entry.name;
        });
        return found == module_.components.end() ? nullptr : &*found;
    }

    template<class Visit> static void visit(const Node& node, const Visit& fn) {
        fn(node);
        for (const Node& child : node.children) {
            visit(child, fn);
        }
        if (node.fallback) {
            visit(*node.fallback, fn);
        }
        if (node.item_template) {
            visit(*node.item_template, fn);
        }
    }

    void add(Names& names, std::string_view name) {
        if (!name.empty() && !names.contains(name)) {
            names.emplace(name);
            changed_ = true;
        }
    }

    // Whether `expr` carries a secret of `facts`, or of the handler's `locals`.
    bool carries(const Expr* expr, const Facts& facts, const Names* locals) const {
        if (expr == nullptr) {
            return false;
        }
        const auto any = [&](std::size_t from) {
            for (std::size_t i = from; i < expr->operands.size(); ++i) {
                if (carries(expr->operands[i].get(), facts, locals)) {
                    return true;
                }
            }
            return std::ranges::any_of(expr->parts,
                                       [&](const TemplatePart& part) {
                                           return carries(part.expr.get(), facts, locals);
                                       }) ||
                   std::ranges::any_of(expr->fields, [&](const RecordField& field) {
                       return carries(field.value.get(), facts, locals);
                   });
        };
        const auto named = [&](std::string_view id) {
            const std::string_view base = base_of(id);
            return facts.cells.contains(base) || (locals != nullptr && locals->contains(base));
        };
        switch (expr->kind) {
        case ExprKind::Ref:
            return named(expr->id);
        case ExprKind::RecordUpdate:
            return named(expr->id) || any(0);
        case ExprKind::Binary:
            return (expr->op == "+" || expr->op == "||" || expr->op == "&&") && any(0);
        case ExprKind::Unary:
            return expr->op != "!" && any(0);
        case ExprKind::Conditional:
            return any(1); // the test decides, it is not copied
        case ExprKind::Call:
            return !derives_only(expr->id) && any(0);
        case ExprKind::ListFilter:
        case ExprKind::ListSlice:
        case ExprKind::ListSort:
            return !expr->operands.empty() && carries(expr->operands[0].get(), facts, locals);
        case ExprKind::ListFindIndex:
        case ExprKind::TypeGuard:
            return false;
        default:
            return any(0);
        }
    }

    // Everything `expr` copies from is secret: the backward step of a secure field's value.
    void source(const Expr* expr, Facts& facts) {
        if (expr == nullptr) {
            return;
        }
        if (expr->kind == ExprKind::Ref) {
            const std::string_view base = base_of(expr->id);
            add(facts.cells, base);
            if (base.starts_with("prop::")) {
                add(facts.sink_props, base);
            }
            return;
        }
        if (expr->kind == ExprKind::Binary && expr->op != "+" && expr->op != "||" &&
            expr->op != "&&") {
            return;
        }
        if (expr->kind == ExprKind::Call && derives_only(expr->id)) {
            return;
        }
        for (std::size_t i = expr->kind == ExprKind::Conditional ? 1 : 0; i < expr->operands.size();
             ++i) {
            source(expr->operands[i].get(), facts);
        }
        for (const TemplatePart& part : expr->parts) {
            source(part.expr.get(), facts);
        }
    }

    // Whether `secure={expr}` can ever be on. A toggle counts as on; a prop is off only when
    // every instance leaves it literally false.
    bool may_be_secure(const Component& component, const Expr* expr, int depth) const {
        if (expr == nullptr) {
            return false;
        }
        if (expr->kind == ExprKind::Literal) {
            const bool* on = std::get_if<bool>(&expr->literal);
            return on == nullptr || *on;
        }
        if (expr->kind != ExprKind::Ref || !expr->id.starts_with("prop::") || depth > 16) {
            return true;
        }
        const std::string_view name = std::string_view(expr->id).substr(6);
        const auto found = instances_.find(&component);
        if (found == instances_.end()) {
            return true; // a host sets the props of a root
        }
        const auto prop = std::ranges::find(component.props, name, &Prop::name);
        return std::ranges::any_of(found->second, [&](const Instance& instance) {
            const auto passed = instance.node->props.find(std::string(name));
            if (passed != instance.node->props.end()) {
                return may_be_secure(*instance.caller, passed->second.get(), depth + 1);
            }
            return prop != component.props.end() && prop->default_value != nullptr &&
                   may_be_secure(component, prop->default_value.get(), depth + 1);
        });
    }

    bool secure_input(const Component& component, const Node& node) const {
        if (node.kind != NodeKind::TextInput && node.kind != NodeKind::TextArea) {
            return false;
        }
        const auto secure = node.props.find("secure");
        return secure != node.props.end() && may_be_secure(component, secure->second.get(), 0);
    }

    static const Handler* handler_of(const Component& component, const Node& node,
                                     std::string_view event) {
        const auto bound = node.events.find(std::string(event));
        if (bound == node.events.end()) {
            return nullptr;
        }
        const auto found = std::ranges::find(component.handlers, bound->second, &Handler::id);
        return found == component.handlers.end() ? nullptr : &*found;
    }

    void taint_param(Facts& facts, const Handler* handler, std::size_t index) {
        if (handler != nullptr && index < handler->params.size()) {
            add(facts.locals[handler->id], handler->params[index].name);
        }
    }

    void node_pass(const Component& component, const Node& node) {
        Facts& facts = facts_[&component];
        if (secure_input(component, node)) {
            for (const std::string_view prop : {"value", "defaultValue"}) {
                if (const auto found = node.props.find(std::string(prop));
                    found != node.props.end()) {
                    source(found->second.get(), facts);
                }
            }
            for (const std::string_view event : {"onChange", "onSubmit"}) {
                taint_param(facts, handler_of(component, node, event), 0);
            }
        }
        // A form-bound secure widget reports its value through the Field's `onValidate`.
        // What `formValue` writes into one is as secret as a `value`.
        const Component* const callee = callee_of(node);
        if (callee != nullptr && callee->name == "Field" &&
            std::ranges::any_of(
                node.children, [&](const Node& child) { return secure_input(component, child); })) {
            taint_param(facts, handler_of(component, node, "onValidate"), 0);
            if (const auto bound = node.props.find("formValue"); bound != node.props.end()) {
                source(bound->second.get(), facts);
            }
        }
        if (node.loop && carries(node.loop->source.get(), facts, nullptr)) {
            add(facts.cells, node.loop->item);
        }
        if (!node.provider.empty() && carries(node.provider_value.get(), facts, nullptr)) {
            add(contexts_, node.provider);
        }
        if (callee == nullptr) {
            return;
        }
        Facts& inner = facts_[callee];
        for (const auto& [name, value] : node.props) {
            const std::string prop = "prop::" + name;
            if (carries(value.get(), facts, nullptr)) {
                add(inner.cells, prop);
            }
            if (inner.sink_props.contains(prop)) {
                source(value.get(), facts);
            }
        }
    }

    void call(const Component& component, std::string_view id, std::string_view method,
              const std::vector<ExprPtr>& args, const Facts& facts, const Names* locals) {
        const auto service = std::ranges::find(component.services, id, &Service::id);
        if (service == component.services.end()) {
            return;
        }
        for (std::size_t i = 0; i < args.size() && i < 64; ++i) {
            if (!carries(args[i].get(), facts, locals)) {
                continue;
            }
            std::uint64_t& mask = report_.arguments[service->type + "." + std::string(method)];
            mask |= std::uint64_t{1} << i;
        }
    }

    // A callback prop called with a secret hands it to each caller's handler.
    void call_prop(const Component& component, const Action& action, const Facts& facts,
                   const Names& locals) {
        std::vector<const Expr*> values;
        if (action.value) {
            values.push_back(action.value.get());
        }
        for (const ExprPtr& arg : action.args) {
            values.push_back(arg.get());
        }
        const auto found = instances_.find(&component);
        if (found == instances_.end() || !action.target.starts_with("prop::")) {
            return;
        }
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (!carries(values[i], facts, &locals)) {
                continue;
            }
            for (const Instance& instance : found->second) {
                taint_param(facts_[instance.caller],
                            handler_of(*instance.caller, *instance.node, action.target.substr(6)),
                            i);
            }
        }
    }

    void actions_pass(const Component& component, const std::vector<Action>& actions,
                      Names& locals) {
        Facts& facts = facts_[&component];
        for (const Action& action : actions) {
            switch (action.kind) {
            case ActionKind::Set:
            case ActionKind::AnimSet:
                if (carries(action.value.get(), facts, &locals)) {
                    add(facts.cells, action.target);
                }
                break;
            case ActionKind::CallProp:
                call_prop(component, action, facts, locals);
                break;
            case ActionKind::CallService:
                call(component, action.target, action.method, action.args, facts, &locals);
                break;
            case ActionKind::Await:
                if (action.method == "call") {
                    call(component, action.target, action.callee, action.args, facts, &locals);
                }
                break;
            case ActionKind::Mutate:
                if (const auto mutation =
                        std::ranges::find(component.mutations, action.target, &Mutation::id);
                    mutation != component.mutations.end()) {
                    call(component, mutation->service, mutation->method, action.args, facts,
                         &locals);
                }
                break;
            case ActionKind::ForEach:
                if (carries(action.value.get(), facts, &locals)) {
                    add(locals, action.item);
                }
                break;
            default:
                break;
            }
            for_each_child_list(action, [&](const std::vector<Action>& list) {
                actions_pass(component, list, locals);
            });
        }
    }

    void pass(const Component& component) {
        Facts& facts = facts_[&component];
        for (const Environment& env : component.environment) {
            if (contexts_.contains(env.provider)) {
                add(facts.cells, env.id);
            }
        }
        visit(component.root, [&](const Node& node) { node_pass(component, node); });
        for (const Handler& handler : component.handlers) {
            Names& locals = facts.locals[handler.id];
            for (const std::string& capture : handler.captures) {
                if (facts.cells.contains(capture)) {
                    add(locals, capture);
                }
            }
            actions_pass(component, handler.actions, locals);
        }
        // A secret cell's initializer is where the secret came from (a `defaultValue` prop).
        for (const State& state : component.state) {
            if (facts.cells.contains(state.id)) {
                source(state.initial.get(), facts);
            }
        }
    }

    void publish(const Component& component) {
        const Facts& facts = facts_[&component];
        for (const State& state : component.state) {
            state.secret = facts.cells.contains(state.id);
            if (state.secret && !state.persist_key.empty()) {
                report_.storage_keys.insert(state.persist_key);
                report_.warnings.push_back({"TESSERA_STATE_SECRET_PERSISTED",
                                            "`" + component.name + "` stores the secret cell `" +
                                                state.name + "` under the useStorage key `" +
                                                state.persist_key +
                                                "`; the write is kept, so the value is on disk"});
            }
        }
        for (const AnimatedValue& value : component.animated_values) {
            value.secret = facts.cells.contains(value.id);
        }
        for (const Resource& resource : component.resources) {
            std::vector<const Expr*> keys{&resource.key};
            if (carries(keys.front(), facts, nullptr)) {
                const auto service =
                    std::ranges::find(component.services, resource.service, &Service::id);
                if (service != component.services.end()) {
                    report_.arguments[service->type + "." + resource.method] = ~std::uint64_t{0};
                }
            }
        }
        visit(component.root, [&](const Node& node) {
            const auto value = node.props.find("value");
            node.secret_text = secure_input(component, node) ||
                               carries(node.text.get(), facts, nullptr) ||
                               (value != node.props.end() && node.kind != NodeKind::Component &&
                                carries(value->second.get(), facts, nullptr));
        });
    }

    const IrModule& module_;
    std::map<const Component*, Facts> facts_;
    std::map<const Component*, std::vector<Instance>> instances_;
    Names contexts_;
    SecretReport report_;
    bool changed_ = false;
};

} // namespace

std::uint64_t SecretReport::secret_arguments(std::string_view type, std::string_view method) const {
    if (arguments.empty()) {
        return 0;
    }
    const auto found = arguments.find(std::string(type) + "." + std::string(method));
    return found == arguments.end() ? 0 : found->second;
}

SecretReport annotate_secrets(const IrModule& module) {
    return Analysis(module).run();
}

} // namespace tessera::compiler::ir
