// SPDX-License-Identifier: MIT

// Issue #1559 item 4: the `dead-hooks` optimize pass. It removes write-only state, effects with no
// observable work, mutations never called with `mutate`, and handler records nothing reaches, and
// reports each removed state, effect and mutation as `TESSERA_HOOK_NO_EFFECT`.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ir/optimize/pipeline.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace lowering_module_test;
namespace opt = tessera::compiler::ir::optimize;

ir::SourceSpan test_span() {
    return ir::SourceSpan{"ui/App.tsx", 0, 1, 5, 1, 5, 2};
}

ir::Node make_node(ir::NodeKind kind, std::string id, std::string ui_id) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = test_span();
    return node;
}

ir::Component make_component(std::string name, ir::Node root) {
    ir::Component component;
    component.id = "comp::" + name;
    component.component_id = std::to_string(1 + name.size());
    component.name = std::move(name);
    component.source = test_span();
    component.root = std::move(root);
    return component;
}

ir::IrModule module_of(ir::Component component) {
    ir::IrModule module;
    module.name = "m";
    module.components.push_back(std::move(component));
    return module;
}

ir::Node root_with_text(const std::string& state_id) {
    ir::Node root = make_node(ir::NodeKind::View, "node::1", "1");
    ir::Node text = make_node(ir::NodeKind::Text, "node::2", "2");
    std::vector<ir::TemplatePart> parts;
    parts.push_back(ir::text_part("v: "));
    parts.push_back(ir::expr_part(ir::make_ref(state_id)));
    text.text = ir::make_template(std::move(parts));
    root.children.push_back(std::move(text));
    return root;
}

ir::Node root_with_button(const std::string& handler_id) {
    ir::Node root = make_node(ir::NodeKind::View, "node::1", "1");
    ir::Node button = make_node(ir::NodeKind::Button, "node::2", "2");
    button.props.emplace("label", ir::make_literal(std::string("go")));
    button.events.emplace("onClick", handler_id);
    root.children.push_back(std::move(button));
    return root;
}

ir::Handler set_handler(std::string id, std::string target, ir::ExprPtr value) {
    ir::Handler handler;
    handler.id = std::move(id);
    handler.source = test_span();
    ir::Action action;
    action.kind = ir::ActionKind::Set;
    action.target = std::move(target);
    action.value = std::move(value);
    handler.actions.push_back(std::move(action));
    return handler;
}

ir::State state_of(std::string id, std::string name, std::string type, ir::ExprPtr initial) {
    return ir::State{std::move(id), std::move(name), std::move(type), std::move(initial)};
}

ir::Service api_service() {
    return ir::Service{"svc::api", "api", "demo::Api", "demo/api.hpp", test_span(), {}};
}

void add_mutation_states(ir::Component& component) {
    component.state.push_back(
        state_of("state::mut_save_pending", "mut_save_pending", "bool", ir::make_literal(false)));
    component.state.push_back(
        state_of("state::mut_save_failed", "mut_save_failed", "bool", ir::make_literal(false)));
    component.state.push_back(state_of("state::mut_save_error", "mut_save_error", "string",
                                       ir::make_literal(std::string())));
}

ir::Mutation save_mutation() {
    ir::Mutation mutation;
    mutation.id = "mut::save";
    mutation.service = "svc::api";
    mutation.method = "save";
    mutation.params = {"id"};
    mutation.pending_state = "state::mut_save_pending";
    mutation.failed_state = "state::mut_save_failed";
    mutation.error_state = "state::mut_save_error";
    mutation.source = test_span();
    return mutation;
}

ir::Action mutate_action() {
    ir::Action mutate;
    mutate.kind = ir::ActionKind::Mutate;
    mutate.target = "mut::save";
    mutate.args.push_back(ir::make_literal(std::string("7")));
    return mutate;
}

opt::PipelineReport run_pipeline(ir::IrModule& module, opt::PipelineConfig config = {}) {
    config.validate_after_each_pass = true;
    return opt::PassPipeline::standard().run(module, {}, config);
}

void expect_valid(const ir::IrModule& module, std::string_view what) {
    const std::vector<ir::IrDiagnostic> found = ir::validate(module);
    std::string text;
    for (const ir::IrDiagnostic& diagnostic : found) {
        text += diagnostic.code + ";";
    }
    check(text.empty(), what);
    if (!text.empty()) {
        tessera::testing::err() << "invalid IR: " << text << "\n";
    }
}

std::vector<const opt::Remark*> remarks_with_code(const opt::PipelineReport& report,
                                                  std::string_view code, bool warning) {
    std::vector<const opt::Remark*> found;
    for (const opt::Remark& remark : report.remarks) {
        if (remark.code == code && remark.warning == warning) {
            found.push_back(&remark);
        }
    }
    return found;
}

void test_write_only_state_is_removed() {
    ir::Component component = make_component("A", root_with_button("handler::0"));
    component.state.push_back(
        state_of("state::count", "count", "int", ir::make_literal(std::int64_t{0})));
    component.handlers.push_back(
        set_handler("handler::0", "state::count", ir::make_literal(std::int64_t{0})));
    ir::IrModule module = module_of(std::move(component));

    const opt::PipelineReport report = run_pipeline(module);
    check(report.validation_failures.empty(), "the module validates after the pass");
    const ir::Component& result = module.components.front();
    check(result.state.empty(), "the write-only state is removed");
    check(result.handlers.size() == 1 && result.handlers.front().actions.empty(),
          "its write is removed from the handler");
    const auto warnings = remarks_with_code(report, "TESSERA_HOOK_NO_EFFECT", true);
    check(warnings.size() == 1 && warnings.front()->kind == opt::RemarkKind::Applied &&
              warnings.front()->message.find("state::count") != std::string::npos,
          "one applied no-effect warning names the state");
    const auto applied = remarks_with_code(report, "TESSERA_OPT_DEAD_HOOKS", false);
    check(applied.size() == 1 && applied.front()->kind == opt::RemarkKind::Applied &&
              applied.front()->pass == "dead-hooks",
          "the pass's own applied remark records the removal");
    expect_valid(module, "the rewritten module is valid IR");
}

void test_read_state_is_kept() {
    ir::Component component = make_component("A", root_with_text("state::count"));
    component.state.push_back(
        state_of("state::count", "count", "int", ir::make_literal(std::int64_t{0})));
    component.handlers.push_back(
        set_handler("handler::0", "state::count", ir::make_literal(std::int64_t{1})));
    ir::IrModule module = module_of(std::move(component));

    const opt::PipelineReport report = run_pipeline(module);
    check(report.validation_failures.empty(), "the module validates after the pass");
    check(module.components.front().state.size() == 1, "a state cell read by the tree stays");
    check(report.remarks.empty(), "a live hook has no finding");
    expect_valid(module, "the module stays valid");
}

void test_dead_writes_in_branches_are_pruned() {
    ir::Component component = make_component("A", root_with_button("handler::0"));
    component.state.push_back(
        state_of("state::dead", "dead", "int", ir::make_literal(std::int64_t{0})));
    ir::Handler handler = set_handler("handler::0", "state::live", ir::make_literal(true));
    handler.actions.clear();
    ir::Action branch;
    branch.kind = ir::ActionKind::If;
    branch.guard = ir::make_literal(true);
    ir::Action dead_write;
    dead_write.kind = ir::ActionKind::Set;
    dead_write.target = "state::dead";
    dead_write.value = ir::make_literal(std::int64_t{1});
    branch.then_actions.push_back(std::move(dead_write));
    handler.actions.push_back(std::move(branch));
    component.handlers.push_back(std::move(handler));
    ir::IrModule module = module_of(std::move(component));

    const opt::PipelineReport report = run_pipeline(module);
    check(report.validation_failures.empty(), "the module validates after the pass");
    check(module.components.front().state.empty(), "the branch's write-only state is removed");
    check(module.components.front().handlers.front().actions.empty(),
          "the now-empty branch action is pruned");
    check(remarks_with_code(report, "TESSERA_HOOK_NO_EFFECT", true).size() == 1,
          "one warning for the state");
    expect_valid(module, "the rewritten module is valid IR");
}

void test_empty_effects_are_removed() {
    ir::Component component = make_component("A", make_node(ir::NodeKind::View, "node::1", "1"));
    component.handlers.push_back(ir::Handler{"handler::0", {}, {}, test_span(), {}, false});
    ir::Handler cleanup{"handler::1", {}, {}, test_span(), {}, false};
    component.handlers.push_back(std::move(cleanup));
    component.effects.push_back(
        ir::Effect{"effect::inline1", {}, "handler::0", "handler::1", test_span(), false});
    ir::IrModule module = module_of(std::move(component));

    const opt::PipelineReport report = run_pipeline(module);
    check(report.validation_failures.empty(), "the module validates after the pass");
    const ir::Component& result = module.components.front();
    check(result.effects.empty(), "the empty effect is removed");
    check(result.handlers.empty(), "its now-unreachable handlers are removed too");
    const auto warnings = remarks_with_code(report, "TESSERA_HOOK_NO_EFFECT", true);
    check(warnings.size() == 1 &&
              warnings.front()->message.find("effect::inline1") != std::string::npos,
          "one warning names the effect");
    expect_valid(module, "the rewritten module is valid IR");
}

void test_effect_emptied_by_dead_state_is_removed() {
    ir::Component component = make_component("A", make_node(ir::NodeKind::View, "node::1", "1"));
    component.state.push_back(
        state_of("state::count", "count", "int", ir::make_literal(std::int64_t{0})));
    component.handlers.push_back(
        set_handler("handler::0", "state::count", ir::make_literal(std::int64_t{1})));
    component.effects.push_back(
        ir::Effect{"effect::inline1", {}, "handler::0", "", test_span(), false});
    ir::IrModule module = module_of(std::move(component));

    const opt::PipelineReport report = run_pipeline(module);
    check(report.validation_failures.empty(), "the module validates after the pass");
    const ir::Component& result = module.components.front();
    check(result.state.empty() && result.effects.empty() && result.handlers.empty(),
          "state, effect and handler all go in one fixed point");
    check(remarks_with_code(report, "TESSERA_HOOK_NO_EFFECT", true).size() == 2,
          "the state and the effect each warn once");
    expect_valid(module, "the rewritten module is valid IR");
}

void test_bound_effect_is_kept() {
    ir::Component component = make_component("A", make_node(ir::NodeKind::View, "node::1", "1"));
    component.effects.push_back(
        ir::Effect{"effect::sync", {}, "bind::sync", "", test_span(), false});
    ir::IrModule module = module_of(std::move(component));
    ir::Binding binding;
    binding.id = "bind::sync";
    binding.component = "comp::A";
    binding.kind = ir::BindingKind::Effect;
    binding.source = test_span();
    binding.region = "sync";
    module.bindings.push_back(std::move(binding));

    const opt::PipelineReport report = run_pipeline(module);
    check(report.validation_failures.empty(), "the module validates after the pass");
    check(module.components.front().effects.size() == 1,
          "a developer bind:: effect is never treated as empty");
    check(report.remarks.empty(), "and has no finding");
}

void test_uncalled_mutation_is_removed() {
    ir::Component component = make_component("A", root_with_text("state::open"));
    component.state.push_back(state_of("state::open", "open", "bool", ir::make_literal(false)));
    add_mutation_states(component);
    component.handlers.push_back(set_handler("handler::0", "state::open", ir::make_literal(true)));
    component.services.push_back(api_service());
    ir::Mutation mutation = save_mutation();
    mutation.on_success = "handler::0";
    component.mutations.push_back(std::move(mutation));
    ir::IrModule module = module_of(std::move(component));

    const opt::PipelineReport report = run_pipeline(module);
    check(report.validation_failures.empty(), "the module validates after the pass");
    const ir::Component& result = module.components.front();
    check(result.mutations.empty(), "the uncalled mutation is removed");
    check(result.state.size() == 1 && result.state.front().id == "state::open",
          "its unread cells are removed; the user's read state stays");
    check(result.handlers.empty(), "the now-unreachable callback handler is removed");
    const auto warnings = remarks_with_code(report, "TESSERA_HOOK_NO_EFFECT", true);
    check(warnings.size() == 1 && warnings.front()->message.find("mut::save") != std::string::npos,
          "one warning names the mutation; its generated cells are not reported twice");
    expect_valid(module, "the rewritten module is valid IR");
}

void test_called_mutation_is_kept() {
    ir::Node root = make_node(ir::NodeKind::View, "node::1", "1");
    ir::Node button = make_node(ir::NodeKind::Button, "node::2", "2");
    button.props.emplace("label", ir::make_literal(std::string("save")));
    button.events.emplace("onClick", "handler::1");
    root.children.push_back(std::move(button));
    ir::Component component = make_component("A", std::move(root));
    add_mutation_states(component);
    component.handlers.push_back(
        set_handler("handler::0", "state::mut_save_failed", ir::make_literal(false)));
    ir::Handler caller;
    caller.id = "handler::1";
    caller.source = test_span();
    caller.actions.push_back(mutate_action());
    component.handlers.push_back(std::move(caller));
    component.services.push_back(api_service());
    ir::Mutation mutation = save_mutation();
    mutation.on_error = "handler::0";
    component.mutations.push_back(std::move(mutation));
    ir::IrModule module = module_of(std::move(component));

    const opt::PipelineReport report = run_pipeline(module);
    check(report.validation_failures.empty(), "the module validates after the pass");
    const ir::Component& result = module.components.front();
    check(result.mutations.size() == 1 && result.state.size() == 3,
          "a called mutation keeps its entry and its three pinned cells");
    check(report.remarks.empty(), "and has no finding");
    expect_valid(module, "the module stays valid");
}

void test_self_only_mutation_is_uncalled() {
    ir::Component component = make_component("A", make_node(ir::NodeKind::View, "node::1", "1"));
    add_mutation_states(component);
    ir::Handler callback;
    callback.id = "handler::0";
    callback.source = test_span();
    callback.actions.push_back(mutate_action());
    component.handlers.push_back(std::move(callback));
    component.services.push_back(api_service());
    ir::Mutation mutation = save_mutation();
    mutation.on_success = "handler::0";
    component.mutations.push_back(std::move(mutation));
    ir::IrModule module = module_of(std::move(component));

    const opt::PipelineReport report = run_pipeline(module);
    check(report.validation_failures.empty(), "the module validates after the pass");
    check(module.components.front().mutations.empty(),
          "a mutation whose only call is in its own callback is uncalled");
    check(remarks_with_code(report, "TESSERA_HOOK_NO_EFFECT", true).size() == 1,
          "one warning for it");
    expect_valid(module, "the rewritten module is valid IR");
}

void test_binding_keeps_state_but_empty_effect_goes() {
    ir::Component component = make_component("A", root_with_button("bind::go"));
    component.state.push_back(
        state_of("state::count", "count", "int", ir::make_literal(std::int64_t{0})));
    component.handlers.push_back(
        set_handler("handler::0", "state::count", ir::make_literal(std::int64_t{1})));
    component.handlers.push_back(ir::Handler{"handler::1", {}, {}, test_span(), {}, false});
    component.effects.push_back(
        ir::Effect{"effect::inline1", {}, "handler::1", "", test_span(), false});
    ir::IrModule module = module_of(std::move(component));
    ir::Binding binding;
    binding.id = "bind::go";
    binding.component = "comp::A";
    binding.kind = ir::BindingKind::Event;
    binding.source = test_span();
    binding.region = "go";
    module.bindings.push_back(std::move(binding));

    const opt::PipelineReport report = run_pipeline(module);
    check(report.validation_failures.empty(), "the module validates after the pass");
    const ir::Component& result = module.components.front();
    check(result.state.size() == 1, "developer C++ may read the state accessor, so it stays");
    check(result.effects.empty(), "an empty inline effect still goes");
    const auto warnings = remarks_with_code(report, "TESSERA_HOOK_NO_EFFECT", true);
    check(warnings.size() == 1 &&
              warnings.front()->message.find("effect::inline1") != std::string::npos,
          "only the effect is reported");
}

ir::IrModule dead_hooks_fixture() {
    ir::Component component = make_component("A", make_node(ir::NodeKind::View, "node::1", "1"));
    component.state.push_back(
        state_of("state::count", "count", "int", ir::make_literal(std::int64_t{0})));
    component.handlers.push_back(
        set_handler("handler::0", "state::count", ir::make_literal(std::int64_t{1})));
    component.effects.push_back(
        ir::Effect{"effect::inline1", {}, "handler::0", "", test_span(), false});
    return module_of(std::move(component));
}

void test_disabled_pass_keeps_module_and_same_warnings() {
    ir::IrModule enabled = dead_hooks_fixture();
    const opt::PipelineReport on = run_pipeline(enabled);
    ir::IrModule disabled = dead_hooks_fixture();
    opt::PipelineConfig config;
    config.passes = {{"dead-hooks", false}};
    const opt::PipelineReport off = run_pipeline(disabled, config);
    check(disabled.components.front().state.size() == 1 &&
              disabled.components.front().effects.size() == 1,
          "a switched-off pass leaves the module alone");
    const auto on_warnings = remarks_with_code(on, "TESSERA_HOOK_NO_EFFECT", true);
    const auto off_warnings = remarks_with_code(off, "TESSERA_HOOK_NO_EFFECT", true);
    check(on_warnings.size() == 2 && off_warnings.size() == 2,
          "the warnings do not depend on the switch");
    if (on_warnings.size() == 2 && off_warnings.size() == 2) {
        check_eq(off_warnings[0]->message, on_warnings[0]->message, "same state warning text");
        check_eq(off_warnings[1]->message, on_warnings[1]->message, "same effect warning text");
        check(off_warnings[0]->warning && off_warnings[0]->kind == opt::RemarkKind::Missed,
              "the warning remark is missed while switched off");
    }
    const auto decision = remarks_with_code(off, "TESSERA_OPT_DEAD_HOOKS", false);
    check(decision.size() == 2 && decision.front()->kind == opt::RemarkKind::Missed,
          "the pass's decision remarks record that it kept the hooks");

    ir::IrModule none = dead_hooks_fixture();
    opt::PipelineConfig all_off;
    all_off.optimize = false;
    const opt::PipelineReport off_all = run_pipeline(none, all_off);
    check(none.components.front().state.size() == 1 &&
              remarks_with_code(off_all, "TESSERA_HOOK_NO_EFFECT", true).size() == 2,
          "compiler.optimize false disables the rewrite but keeps the warnings");
}

void test_lowering_tsx_removes_dead_state_and_effect() {
    auto fixture = parse_file("ui/App.tsx",
                              "function App() {\n"
                              "  const [n, setN] = useState<int>(0);\n"
                              "  useEffect(() => { setN(1); }, []);\n"
                              "  return <Button onClick={() => setN(2)}><Text>go</Text></Button>;\n"
                              "}\n");
    const lowering::ModuleSource source = fixture->module_source();
    opt::PipelineConfig config;
    opt::PipelineReport report;
    auto lowered = lowering::lower_project(std::span<const lowering::ModuleSource>(&source, 1), "m",
                                           {}, {}, config, &report);
    check(lowered.has_value(), "the TSX lowers: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* app = find_component(*lowered, "App");
    check(app != nullptr, "App is present");
    if (app == nullptr) {
        return;
    }
    check(app->state.empty(), "the write-only state cell is gone from the lowered IR");
    check(app->effects.empty(), "the setter-only effect that became empty is gone");
    std::size_t warnings = 0;
    for (const lowering::LoweringWarning& warning : lowered->warnings) {
        if (warning.diagnostic.code == "TESSERA_HOOK_NO_EFFECT") {
            ++warnings;
            check(warning.file == "ui/App.tsx", "the warning is in the source file");
        }
    }
    check(warnings == 2, "the state and the effect each warn once");
    const auto warned = remarks_with_code(report, "TESSERA_HOOK_NO_EFFECT", true);
    check(warned.size() == 2 && warned.front()->warning, "the remarks carry the warning flag");
}

} // namespace

int main() {
    test_write_only_state_is_removed();
    test_read_state_is_kept();
    test_dead_writes_in_branches_are_pruned();
    test_empty_effects_are_removed();
    test_effect_emptied_by_dead_state_is_removed();
    test_bound_effect_is_kept();
    test_uncalled_mutation_is_removed();
    test_called_mutation_is_kept();
    test_self_only_mutation_is_uncalled();
    test_binding_keeps_state_but_empty_effect_goes();
    test_disabled_pass_keeps_module_and_same_warnings();
    test_lowering_tsx_removes_dead_state_and_effect();
    return finish("optimize dead hooks tests");
}
