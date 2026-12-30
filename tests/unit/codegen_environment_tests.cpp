// SPDX-License-Identifier: MIT
//
// `environment` hook codegen (docs/specs/jsx-subset-v1.md section 7.1, issue #692): a component
// that reads `useBreakpoint()` gets one private field, an equality-gated `set_environment_<name>()`
// the host calls, and an accessor the developer class reads. A component that reads none generates
// no environment surface at all, so every existing golden stays byte-identical.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

ir::SourceSpan span(std::uint32_t offset, std::uint32_t length) {
    ir::SourceSpan value;
    value.file = "ui/Breakpoints.tsx";
    value.offset = offset;
    value.length = length;
    value.line = 1;
    value.column = 3;
    value.end_line = 1;
    value.end_column = 3 + length;
    return value;
}

ir::Node node_of(ir::NodeKind kind, std::string id, std::string ui_id, std::uint32_t offset) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = span(offset, 3);
    return node;
}

// Breakpoints: `const bp = useBreakpoint();` and a Text whose content is `bp`. The text binding is
// what makes the value observable: it is the expression the generated `apply_state()` re-evaluates
// when the host pushes a new class.
ir::IrModule make_module() {
    ir::IrModule module;
    module.name = "breakpoints";

    ir::Component component;
    component.id = "comp::Breakpoints";
    component.component_id = "71";
    component.name = "Breakpoints";
    component.source = span(0, 1);
    ir::Environment env;
    env.id = "env::bp";
    env.name = "bp";
    env.provider = "breakpoint";
    env.type = "string";
    env.source = span(10, 20);
    component.environment.push_back(std::move(env));
    component.root = node_of(ir::NodeKind::View, "node::1", "501", 30);
    ir::Node label = node_of(ir::NodeKind::Text, "node::2", "502", 40);
    label.text = ir::make_ref("env::bp");
    component.root.children.push_back(std::move(label));
    module.components.push_back(std::move(component));
    return module;
}

// A component that reads no environment value: the control for "no surface, no golden churn".
ir::IrModule make_plain_module() {
    ir::IrModule module;
    module.name = "plain";
    ir::Component component;
    component.id = "comp::Plain";
    component.component_id = "72";
    component.name = "Plain";
    component.source = span(0, 1);
    component.root = node_of(ir::NodeKind::View, "node::1", "601", 10);
    module.components.push_back(std::move(component));
    return module;
}

std::string first_error(const codegen::CodegenResult& result) {
    if (result) {
        return {};
    }
    return result.error().empty() ? std::string("<empty>") : result.error().front();
}

std::string file_text(const std::vector<codegen::GeneratedFile>& files, std::string_view path) {
    for (const codegen::GeneratedFile& file : files) {
        if (file.path == path) {
            return file.text;
        }
    }
    return {};
}

void test_fixture_is_valid() {
    std::string codes;
    for (const ir::IrDiagnostic& diagnostic : ir::validate(make_module())) {
        codes += diagnostic.code + ":" + diagnostic.message + "; ";
    }
    check(codes.empty(), "the environment fixture is a valid IR module: " + codes);
}

void test_generated_surface() {
    const auto result = codegen::generate(make_module());
    check(result.has_value(), "the environment fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string header = file_text(*result, "Breakpoints.g.hpp");
    check(!header.empty(), "the base header is generated");
    // The field, its initial value and the host-facing setter.
    check(contains(header, "std::string env_bp_ = \"compact\";"),
          "the field starts at the narrow class, the safe first frame");
    check(contains(header, "void set_environment_bp(std::string value);"),
          "the host pushes a new class through a generated setter");
    // The accessor the developer class reads.
    check(contains(header, "bp() const"),
          "the developer class reads the value through an accessor");
    // The setter body is equality-gated and schedules an update, like a state setter.
    check(contains(header, "if (env_bp_ == value)"), "the setter is equality-gated");
    check(contains(header, "schedule_update();"), "a changed class schedules an update");
    // The consumer registers the thunk of the base, not of the component: a base is a template over
    // its developer class, so `&Breakpoints::...` named no class and the header did not compile
    // (found building samples/notes, where useThemeState is the first environment hook in a real
    // app).
    check(contains(header, "&BreakpointsBase<Self>::set_environment_bp_thunk") &&
              !contains(header, "&Breakpoints::set_environment_bp_thunk"),
          "the environment consumer names the base's thunk");
    // The text binding reads the field, so the value reaches the pixels.
    check(contains(header, "env_bp_"), "the binding reads the environment field");
    // The host-facing registration, mirroring attach_scheduler.
    check(contains(header, "#include \"tessera/ui/responsive/environment_set.hpp\""),
          "the base includes the consumer set");
    check(contains(header, "void attach_environment(tessera::ui::responsive::EnvironmentSet& "
                           "values);") &&
              contains(header, "void detach_environment(tessera::ui::responsive::EnvironmentSet& "
                               "values);"),
          "attach and detach mirror attach_scheduler");
    check(contains(header, "EnvironmentConsumer{\"breakpoint\""),
          "the consumer names the provider it reads");
}

// #1236: a component that calls a writable hook's setter (`useThemeState`'s `setTheme`) forwards
// to the host. The base stores the attached set, a handler calls `request("theme", value)`, and
// detach clears the pointer -- so before attach (a bare harness) the call is a guarded no-op, never
// a write to the component's own copy.
ir::IrModule make_writable_module() {
    ir::IrModule module;
    module.name = "theme";
    ir::Component component;
    component.id = "comp::ThemeSwitch";
    component.component_id = "73";
    component.name = "ThemeSwitch";
    component.source = span(0, 1);
    ir::Environment env;
    env.id = "env::theme";
    env.name = "theme";
    env.provider = "theme";
    env.type = "string";
    env.writable = true;
    env.source = span(10, 20);
    component.environment.push_back(std::move(env));
    ir::Node root = node_of(ir::NodeKind::View, "node::1", "701", 30);
    root.events["onClick"] = "handler::1";
    ir::Handler handler;
    handler.id = "handler::1";
    handler.source = span(40, 10);
    ir::Action action;
    action.kind = ir::ActionKind::Set;
    action.target = "env::theme";
    action.value = ir::make_literal(std::string("instrument-dark"));
    handler.actions.push_back(std::move(action));
    component.handlers.push_back(std::move(handler));
    component.root = std::move(root);
    module.components.push_back(std::move(component));
    return module;
}

void test_writable_environment_forwards_to_the_host() {
    const auto result = codegen::generate(make_writable_module());
    check(result.has_value(), "the writable fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string header = file_text(*result, "ThemeSwitch.g.hpp");
    check(!header.empty(), "the writable base header is generated");
    check(contains(header, "tessera::ui::responsive::EnvironmentSet* environment_ = nullptr;"),
          "the base stores the attached set");
    check(contains(header, "environment_ = &values;"), "attach stores the set");
    check(contains(header, "environment_ = nullptr;"), "detach clears the set");
    check(contains(header, "environment_->request(\"theme\", "),
          "the handler forwards the value to the host as a request");
    // The handler must not assign the requested literal into the field: the value only changes when
    // the host pushes it back through `set_environment_theme`. The one field write is the default
    // initializer (`= "default";`), which this rules out by naming the handler's own literal.
    check(!contains(header, "env_theme_ = \"instrument-dark\""),
          "the handler never writes the component's own copy of a writable value");
}

void test_no_surface_without_a_hook() {
    const auto result = codegen::generate(make_plain_module());
    check(result.has_value(), "the plain fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string header = file_text(*result, "Plain.g.hpp");
    check(!header.empty(), "the plain base header is generated");
    check(!contains(header, "set_environment_"),
          "a component that reads no environment value gets no environment surface");
    check(!contains(header, "env_"),
          "a component that reads no environment value gets no environment field");
}

// `useMediaQuery` (issue #631): a boolean field, a matcher parsed once from the IR argument, and a
// context setter the host calls with the window's media context. The hook evaluates the query with
// the stylesheet's own evaluator, so it registers no string consumer.
ir::IrModule make_media_query_module() {
    ir::IrModule module;
    module.name = "mediaquery";

    ir::Component component;
    component.id = "comp::MediaQuery";
    component.component_id = "73";
    component.name = "MediaQuery";
    component.source = span(0, 1);
    ir::Environment env;
    env.id = "env::wide";
    env.name = "wide";
    env.provider = "media_query";
    env.type = "bool";
    ir::ExprPtr query = ir::make_literal(std::string("(min-width: 600px)"));
    env.argument = std::move(*query);
    env.source = span(10, 20);
    component.environment.push_back(std::move(env));

    component.root = node_of(ir::NodeKind::View, "node::1", "701", 30);
    ir::Node label = node_of(ir::NodeKind::Text, "node::2", "702", 40);
    label.text = ir::make_ref("env::wide");
    component.root.children.push_back(std::move(label));
    module.components.push_back(std::move(component));
    return module;
}

void test_media_query_surface() {
    const auto result = codegen::generate(make_media_query_module());
    check(result.has_value(), "the media-query fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string header = file_text(*result, "MediaQuery.g.hpp");
    check(!header.empty(), "the media-query base header is generated");
    // The developer class reads the field at its own type, not as a string (V-29).
    check(contains(header, "const bool& wide() const { return env_wide_; }"),
          "the media query accessor returns a bool");
    check(contains(header, "bool env_wide_ = false;"),
          "a media query starts unmatched, the safe first frame");
    check(contains(header, "tessera::ui::responsive::MediaQueryMatcher env_wide_matcher_;"),
          "the query is parsed once into a matcher");
    check(contains(header, "void parse_environment_wide();"),
          "the query is parsed from the IR argument");
    check(contains(header, "matcher_.parse(\"(min-width: 600px)\")"),
          "the parse call carries the IR argument");
    check(contains(header, "void set_environment_wide_context(const "
                           "tessera::ui::style::MediaContext& context);"),
          "the host hands the component the media context");
    check(contains(header, "matcher_.matches(context)"),
          "the hook evaluates with the stylesheet's own evaluator");
    check(contains(header, "#include \"tessera/ui/responsive/media_query_match.hpp\""),
          "the base includes the matcher");
    check(!contains(header, "set_environment_wide_thunk"),
          "a media query registers no string consumer");
}

// `useReducedMotion()` (#1316): a bool field that starts not-reduced, an equality-gated bool
// setter, and a string-set consumer whose thunk recovers the bool from the pushed word.
ir::IrModule make_reduced_motion_module() {
    ir::IrModule module;
    module.name = "motion";
    ir::Component component;
    component.id = "comp::Motion";
    component.component_id = "74";
    component.name = "Motion";
    component.source = span(0, 1);
    ir::Environment env;
    env.id = "env::reduced";
    env.name = "reduced";
    env.provider = "reduced_motion";
    env.type = "bool";
    env.source = span(10, 20);
    component.environment.push_back(std::move(env));
    component.root = node_of(ir::NodeKind::View, "node::1", "801", 30);
    ir::Node label = node_of(ir::NodeKind::Text, "node::2", "802", 40);
    label.text = ir::make_ref("env::reduced");
    component.root.children.push_back(std::move(label));
    module.components.push_back(std::move(component));
    return module;
}

void test_reduced_motion_surface() {
    const auto result = codegen::generate(make_reduced_motion_module());
    check(result.has_value(), "the reduced-motion fixture generates: " + first_error(result));
    if (!result) {
        return;
    }
    const std::string header = file_text(*result, "Motion.g.hpp");
    check(!header.empty(), "the reduced-motion base header is generated");
    check(contains(header, "const bool& reduced() const { return env_reduced_; }"),
          "the reduced-motion accessor returns a bool");
    check(contains(header, "bool env_reduced_ = false;"),
          "motion is not reduced on the first frame, like MediaContext's default");
    check(contains(header, "void set_environment_reduced(bool value);"),
          "the host pushes the flag through a bool setter");
    check(contains(header, "if (env_reduced_ == value)"), "the setter is equality-gated");
    check(contains(header, "set_environment_reduced(value == \"true\")"),
          "the thunk recovers the bool from the pushed word");
    check(contains(header, "EnvironmentConsumer{\"reduced_motion\""),
          "the consumer names the provider it reads");
    check(!contains(header, "MediaQueryMatcher"), "the flag needs no query matcher");
}

// Issue #1559: an environment entry whose provider the engine does not provide is refused at
// generation time (TESSERA_HOOK_PROVIDER_MISSING) instead of generating a field no host pushes.
void test_unknown_provider_is_rejected() {
    ir::IrModule module = make_module();
    module.components[0].environment[0].provider = "no_such_provider";
    const auto result = codegen::generate(module);
    check(!result.has_value(), "an unknown environment provider fails generation");
    const std::string error = first_error(result);
    check(contains(error, "TESSERA_HOOK_PROVIDER_MISSING"),
          "the unknown environment provider is named: " + error);
    check(contains(error, "no_such_provider"), "the diagnostic names the provider");
}

} // namespace

int main() {
    test_fixture_is_valid();
    test_generated_surface();
    test_writable_environment_forwards_to_the_host();
    test_no_surface_without_a_hook();
    test_media_query_surface();
    test_reduced_motion_surface();
    test_unknown_provider_is_rejected();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
