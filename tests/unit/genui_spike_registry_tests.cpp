// SPDX-License-Identifier: MIT
//
// The compiled-component registry (ADR-140 section 4, issue #1800). A unit under the untrusted
// profile instantiates `tessera-ui` components from the build-generated registry: no package source
// is parsed or lowered, the props cross the boundary once per update as value structs, and a
// callback re-enters the evaluator as a handler call. A component that is not registered is a named
// error, never a fallback to its source.

#include "genui_spike_support.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace genui_test;

namespace ir = tessera::compiler::ir;

// A generated dashboard over the registry's linked components. It is deliberately model-shaped:
// a title, stat tiles, a divider, progress, a primary action and a controlled toggle, with every
// prop either literal or derived from state.
constexpr std::string_view kDashboard = R"tsx(import { useState } from "tessera";
import { Card } from "tessera-ui/Card";
import { Stack } from "tessera-ui/Stack";
import { Heading } from "tessera-ui/Heading";
import { Stat } from "tessera-ui/Stat";
import { Badge } from "tessera-ui/Badge";
import { Button } from "tessera-ui/Button";
import { Chip } from "tessera-ui/Chip";
import { Divider } from "tessera-ui/Divider";
import { ProgressBar } from "tessera-ui/ProgressBar";

export function Dashboard() {
  const [level, setLevel] = useState<int>(0);
  return (
    <Card title="Operations">
      <Stack direction="column" gap="md">
        <Heading level={2}>Overview</Heading>
        <Stat label="Revenue" value="$48,200" delta="+4.2%" trend="up" tone="success" />
        <Badge label={level === 0 ? "All regions" : "Europe"} tone="success" />
        <ProgressBar value={40 + level * 25} />
        <Divider />
        <Button label="Refresh" onPress={() => setLevel(level + 1)}>
          <Text>Refresh</Text>
        </Button>
        <Chip label="Filter" selected={level > 0} onToggle={() => setLevel(level + 1)}>
          <Text>Filter</Text>
        </Chip>
      </Stack>
    </Card>
  );
}
)tsx";

const gs::CompiledProps* find_props(const gs::Instance& instance, std::string_view component) {
    for (const gs::CompiledProps& props : instance.compiled_props()) {
        if (props.component == component) {
            return &props;
        }
    }
    return nullptr;
}

const gs::CompiledPropValue* find_prop(const gs::CompiledProps& props, std::string_view name) {
    for (const gs::CompiledPropValue& prop : props.props) {
        if (prop.name == name) {
            return &prop;
        }
    }
    return nullptr;
}

const ir::Component* find_component(const gs::CompiledUnit& unit, std::string_view name) {
    for (const ir::Component& component : unit.module.components) {
        if (component.name == name) {
            return &component;
        }
    }
    return nullptr;
}

// The generated dashboard instantiates compiled components, and not one package source is read:
// the registry's declarations come from the binary.
void test_a_generated_dashboard_uses_compiled_components() {
    auto unit = gs::compile(kDashboard, gs::repository_package(), {});
    check(unit.has_value(), "the dashboard compiles against the registry");
    if (!unit) {
        tessera::testing::err() << "  " << unit.error().code << ": " << unit.error().detail << '\n';
        return;
    }
    check((*unit)->profile == gs::TrustProfile::Untrusted, "the unit is untrusted");
    check((*unit)->times.package_files == 0, "no package source file is parsed or lowered");
    check((*unit)->times.package_bytes == 0, "no package source byte is read");
    check((*unit)->times.package_parse_ns == 0, "no package parse stage runs");
    check((*unit)->times.package_analyze_ns == 0, "no package analyze stage runs");

    // The declarations in the module are the registry's compiled ones, identified by their package
    // source span (the build-time lowered data names the TSX it came from).
    for (const char* name : {"Card", "Stack", "Heading", "Stat", "Badge", "Button", "Chip",
                             "Divider", "ProgressBar"}) {
        const ir::Component* component = find_component(**unit, name);
        check(component != nullptr, std::string(name) + " is a compiled component of the module");
        if (component != nullptr) {
            check(component->source.file.starts_with("packages/tessera-ui/"),
                  std::string(name) + " carries its package source span");
        }
    }

    auto instance = std::make_unique<gs::Instance>(*unit, style(), gs::Instance::Options{});
    const auto built = instance->build();
    if (built) {
        tessera::testing::err() << "  build: " << built->code << ": " << built->detail << '\n';
    }
    check(!built.has_value(), "the dashboard builds");
    check(instance->node_count() > 10, "the dashboard produces a scene");
    check(!instance->compiled_props().empty(), "the boundary produced value structs");
    check(instance->compiled_updates() == 1, "props convert once for the first update");
    for (const gs::CompiledProps& props : instance->compiled_props()) {
        check(gs::ComponentRegistry::contains(props.component),
              props.component + " is a registered component");
        check(props.package == "tessera-ui", props.component + " names its package");
        check(props.version == "0.1.0", props.component + " names its package version");
    }
}

// A prop derived from interpreted state crosses the boundary once per update and carries the new
// value after a handler changes the state.
void test_a_prop_update_round_trips() {
    Sandbox box = make(kDashboard);
    check(box.ok(), "the dashboard builds");
    if (!box.ok()) {
        tessera::testing::err() << "  " << box.error.code << ": " << box.error.detail << '\n';
        return;
    }
    const gs::CompiledProps* before = find_props(*box.instance, "Badge");
    check(before != nullptr, "the Badge instance is a boundary value struct");
    if (before == nullptr) {
        return;
    }
    const gs::CompiledPropValue* label = find_prop(*before, "label");
    check(label != nullptr && label->value.as_string() != nullptr &&
              *label->value.as_string() == "All regions",
          "the Badge starts at the state-derived label");

    const std::size_t updates = box.instance->compiled_updates();
    const gs::ClickResult clicked = box.instance->click("Filter");
    check(clicked.found && clicked.unrun.empty(), "the Chip's toggle ran");
    check(box.instance->compiled_updates() == updates + 1,
          "one rebuild converts the props exactly once");

    const gs::CompiledProps* after = find_props(*box.instance, "Badge");
    check(after != nullptr, "the Badge is still in the tree after the update");
    if (after == nullptr) {
        return;
    }
    const gs::CompiledPropValue* updated = find_prop(*after, "label");
    check(updated != nullptr && updated->value.as_string() != nullptr &&
              *updated->value.as_string() == "Europe",
          "the prop update crossed the boundary");

    // A flush with nothing dirty does not rebuild, so it does not convert again: there is no
    // per-frame conversion.
    const std::size_t steady = box.instance->compiled_updates();
    (void)box.instance->flush();
    (void)box.instance->flush();
    check(box.instance->compiled_updates() == steady, "a clean flush does not convert props");
}

// A callback from the compiled component re-enters the evaluator: the Chip's `onToggle` reaches
// the interpreted handler and updates the caller's state cell.
void test_a_callback_re_enters_the_evaluator() {
    Sandbox box = make(kDashboard);
    check(box.ok(), "the dashboard builds");
    if (!box.ok()) {
        return;
    }
    const gs::CompiledProps* chip = find_props(*box.instance, "Chip");
    check(chip != nullptr, "the Chip is a compiled instance");
    if (chip != nullptr) {
        check(!chip->callbacks.empty(), "the Chip's callback prop crossed the boundary");
        bool has_toggle = false;
        for (const auto& [event, handler] : chip->callbacks) {
            has_toggle = has_toggle || (event == "onToggle" && !handler.empty());
        }
        check(has_toggle, "the callback is recorded as a handler call");
    }

    const gs::eval::Value* level = cell(*box.instance, "state::level");
    check(level != nullptr && level->as_int() != nullptr && *level->as_int() == 0,
          "the caller's state starts at zero");
    const gs::ClickResult clicked = box.instance->click("Filter");
    check(clicked.found, "the compiled Chip's click target is in the scene");
    check(!clicked.ran.empty(), "the caller's handler ran through the boundary");
    check(clicked.unrun.empty(), "no handler was left unrun");
    level = cell(*box.instance, "state::level");
    check(level != nullptr && level->as_int() != nullptr && *level->as_int() == 1,
          "the callback updated the interpreted state");
}

// A component that is not in the registry is a named error. There is no fallback that lowers the
// package source, even though the package is staged.
void test_an_unknown_component_is_a_named_error() {
    constexpr std::string_view kUnknown =
        R"tsx(import { NotAComponent } from "tessera-ui/NotAComponent";
export function Probe() { return <NotAComponent />; }
)tsx";
    auto unit = gs::compile(kUnknown, gs::repository_package(), {});
    check(!unit.has_value(), "an unregistered component is refused");
    if (!unit) {
        check(unit.error().code == "GENUI_COMPONENT_UNREGISTERED",
              "the refusal has the registry code (got " + unit.error().code + ")");
        check(unit.error().detail.find("NotAComponent") != std::string::npos,
              "the refusal names the component");
    }

    // The registry is narrowable per host (ADR-140 section 6): a registered component outside the
    // host's allow list is still refused, with its own code.
    constexpr std::string_view kKnown =
        "import { Card } from \"tessera-ui/Card\";\n"
        "export function Probe() { return <Card title=\"t\"><Text>x</Text></Card>; }\n";
    gs::CompileOptions narrowed;
    narrowed.policy.components = {"Badge"};
    auto denied = gs::compile(kKnown, gs::repository_package(), narrowed);
    check(!denied.has_value(), "the host's allow list narrows the registry");
    if (!denied) {
        check(denied.error().code == "GENUI_COMPONENT_DENIED",
              "the host refusal has its own code (got " + denied.error().code + ")");
    }
}

// The generated table is name plus package version to a factory with a typed prop description.
void test_a_registry_entry_has_a_version_props_and_a_factory() {
    const gs::lowering::LibraryComponent* button = gs::ComponentRegistry::find("Button");
    check(button != nullptr, "Button is registered");
    if (button == nullptr) {
        return;
    }
    check(button->package == "tessera-ui", "the entry names its package");
    check(button->version == "0.1.0", "the entry names the package version it was generated from");
    check(!button->props.empty(), "the entry carries a typed prop description");
    check(button->factory != nullptr, "the entry carries a factory");
    if (button->factory == nullptr) {
        return;
    }
    const ir::Component compiled = button->factory();
    check(compiled.name == "Button", "the factory rebuilds Button");
    check(compiled.id == "comp::Button", "the factory rebuilds its IR id");
    check(!compiled.props.empty(), "the compiled declaration carries its props");
    check(!compiled.handlers.empty() || !compiled.state.empty() || !compiled.effects.empty(),
          "the compiled declaration carries the component's hooks, not a static subtree only");
    check(compiled.source.file == "packages/tessera-ui/Button.tsx",
          "the compiled declaration names its TSX source");
}

// The trusted profile keeps the interpret-everything path: the package sources are parsed and
// lowered. This is the baseline the registry path is measured against.
void test_the_trusted_profile_still_lowers_the_package() {
    gs::CompileOptions options;
    options.profile = gs::TrustProfile::Trusted;
    auto unit = gs::compile(kDashboard, gs::repository_package(), options);
    check(unit.has_value(), "the trusted profile compiles the same dashboard from sources");
    if (unit) {
        check((*unit)->times.package_files > 0, "the trusted profile lowers package sources");
    }
}

} // namespace

int main() {
    test_a_generated_dashboard_uses_compiled_components();
    test_a_prop_update_round_trips();
    test_a_callback_re_enters_the_evaluator();
    test_an_unknown_component_is_a_named_error();
    test_a_registry_entry_has_a_version_props_and_a_factory();
    test_the_trusted_profile_still_lowers_the_package();
    return finish("genui_spike_registry_tests");
}
