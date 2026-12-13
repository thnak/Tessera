// SPDX-License-Identifier: MIT
//
// The component-host default (issue #1237, ADR-136): a generated host relies on the cascade's
// `display: contents` default and carries no display declaration of its own — including when the
// callee's root observes its own size, because the observer reads the root node's own box and
// Yoga lays that root out through the contents host. JSX -> IR -> generated code, mirroring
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
    check(page.find("->set_component_name(\"Card\");") != std::string::npos,
          "the instance host is typed with its component name");
    check(page.find("set_inline_style(\"display\"") == std::string::npos,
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
    check(page.find("set_inline_style(\"display\"") == std::string::npos,
          "a size-observing root's host carries no display exemption (ADR-136)");
}

} // namespace

int main() {
    test_plain_host_carries_no_display();
    test_size_observing_root_needs_no_exemption();
    return finish("component_host_codegen");
}
