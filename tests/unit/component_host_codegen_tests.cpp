// SPDX-License-Identifier: MIT
//
// The component-host default (issue #1237, ADR-136): a generated host relies on the cascade's
// `display: contents` default and carries no display declaration of its own — including when the
// callee's root observes its own size, because the observer reads the root node's own box and
// Layout lays that root out through the contents host. JSX -> IR -> generated code, mirroring
// part_attribute_tests' host-name checks.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;

ir::IrModule to_module(lowering::LoweredModule& lowered) {
    ir::IrModule module;
    module.name = std::move(lowered.name);
    module.components = std::move(lowered.components);
    module.bindings = std::move(lowered.bindings);
    module.stylesheets = std::move(lowered.stylesheets);
    module.types = std::move(lowered.types);
    return module;
}

std::string generated(std::string_view path, const ir::IrModule& module) {
    const auto files = codegen::generate(module, {}, std::nullopt);
    check(files.has_value(), "codegen succeeds");
    if (!files) {
        return {};
    }
    for (const codegen::GeneratedFile& file : *files) {
        if (file.path == path) {
            return file.text;
        }
    }
    return {};
}

void test_plain_host_carries_no_display() {
    const auto fixture =
        parse_file("ui/App.tsx", "function Card(props: P) { return <View><Text>x</Text></View>; }\n"
                                 "function App() { return <Card />; }\n");
    auto lowered = lowering::lower_module(fixture->module_source(), "m");
    check(lowered.has_value(), "the composition module lowers");
    if (!lowered) {
        return;
    }
    const std::string page = generated("App.g.hpp", to_module(*lowered));
    check(page.find("->set_component_name(tessera::ui::style::kSymbol<\"Card\">);") !=
              std::string::npos,
          "the instance host is typed with its component-name symbol");
    check(page.find("set_inline_style_text(\"display\"") == std::string::npos,
          "a plain host relies on the cascade's display: contents default (ADR-136)");
}

void test_size_observing_root_needs_no_exemption() {
    const auto fixture =
        parse_file("ui/App.tsx",
                   "function Watcher() { const [wide, setWide] = useState<bool>(false); return "
                   "<View onSizeChange={(e) => setWide(e.width >= 600)}><Text>x</Text></View>; }\n"
                   "function App() { return <Watcher />; }\n");
    auto lowered = lowering::lower_module(fixture->module_source(), "m");
    check(lowered.has_value(), "the observing module lowers");
    if (!lowered) {
        return;
    }
    const std::string page = generated("App.g.hpp", to_module(*lowered));
    check(page.find("set_inline_style_text(\"display\"") == std::string::npos,
          "a size-observing root's host carries no display exemption (ADR-136)");
}

// Issue #1533: a record spread initial (`{ ...props.initial, w: 3 }`) lowers to a `recordUpdate`
// in the state initial; the generated base builds it from the prop and re-seeds the state from the
// prop the caller really passed, exactly as a written `props.initial` initial does.
void test_spread_state_initial_reseeds_from_prop() {
    const auto fixture = parse_file(
        "ui/Box.tsx", "type Size = { w: int; h: int };\n"
                      "type Props = { initial: Size };\n"
                      "function Box(props: Props) {\n"
                      "  const [size, setSize] = useState<Size>({ ...props.initial, w: 3 });\n"
                      "  return <View><Text>{size.w}</Text></View>;\n"
                      "}\n");
    auto lowered = lowering::lower_module(fixture->module_source(), "m");
    check(lowered.has_value(), "the spread-initial module lowers");
    if (!lowered) {
        return;
    }
    const std::string page = generated("Box.g.hpp", to_module(*lowered));
    check(page.find("auto updated = prop_initial_; updated.w = 3;") != std::string::npos,
          "the initial is the spread update over the prop");
    check(page.find("bool state_size_seeded_ = false;") != std::string::npos,
          "the state re-seeds from the prop (the update base is a prop read)");
    check(page.find("if (!state_size_seeded_)") != std::string::npos,
          "build() re-seeds once from the passed prop");
}

} // namespace

int main() {
    test_plain_host_carries_no_display();
    test_size_observing_root_needs_no_exemption();
    test_spread_state_initial_reseeds_from_prop();
    return finish("component_host_codegen");
}
