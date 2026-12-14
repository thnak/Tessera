// SPDX-License-Identifier: MIT

// The generated C++ of the static context form (ADR-066 item 5, issue #802): the consumer's
// environment field starts at the `createContext` default, its setter moves it (ungated for a
// record: ADR-051 generates no equality in this slice), and the providing component's
// `apply_props()` pushes its provider value into the consuming instance. The rules/lowering half
// is `lowering_context_tests`.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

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

ir::SourceSpan span(std::uint32_t offset, std::uint32_t length) {
    ir::SourceSpan value;
    value.file = "ui/Themed.tsx";
    value.offset = offset;
    value.length = length;
    return value;
}

ir::Node node_of(ir::NodeKind kind, std::string id, std::string ui_id, std::uint32_t offset) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = span(offset, 4);
    return node;
}

// The corpus fixture's IR, hand-built: `ThemeContext` with a record default, a consumer whose
// environment entry names it, and a provider node whose value reads the provider's prop.
ir::IrModule make_module() {
    ir::IrModule module;
    module.name = "themed";

    ir::RecordType theme;
    theme.id = "type::Theme";
    theme.name = "Theme";
    theme.source = span(20, 14);
    theme.members.push_back(ir::RecordMember{"accent", "string", false});
    module.types.push_back(std::move(theme));

    ir::Component consumer;
    consumer.id = "comp::AccentLabel";
    consumer.component_id = "81";
    consumer.name = "AccentLabel";
    consumer.source = span(0, 1);
    ir::Environment env;
    env.id = "env::theme";
    env.name = "theme";
    env.provider = "context:ThemeContext";
    env.type = "Theme";
    env.source = span(30, 20);
    // The `createContext` default as the IR record value the lowering produces. Moved, because an
    // Expr holds unique_ptr members and cannot be copied.
    std::vector<ir::RecordField> default_fields;
    default_fields.push_back(ir::RecordField{"accent", ir::make_literal(std::string("blue"))});
    env.argument = std::move(*ir::make_record("Theme", std::move(default_fields)));
    consumer.environment.push_back(std::move(env));
    consumer.root = node_of(ir::NodeKind::View, "node::1", "801", 40);
    module.components.push_back(std::move(consumer));

    ir::Component provider;
    provider.id = "comp::ThemedPanel";
    provider.component_id = "82";
    provider.name = "ThemedPanel";
    provider.source = span(0, 1);
    ir::Prop accent_prop;
    accent_prop.name = "accent";
    accent_prop.type = "string";
    provider.props.push_back(std::move(accent_prop));
    provider.root = node_of(ir::NodeKind::View, "node::2", "802", 50);
    ir::Node provider_node = node_of(ir::NodeKind::View, "node::3", "803", 60);
    provider_node.provider = "ThemeContext";
    std::vector<ir::RecordField> provider_fields;
    provider_fields.push_back(ir::RecordField{"accent", ir::make_ref("prop::accent")});
    provider_node.provider_value = ir::make_record("Theme", std::move(provider_fields));
    ir::Node instance = node_of(ir::NodeKind::Component, "node::4", "804", 70);
    instance.component = "comp::AccentLabel";
    provider_node.children.push_back(std::move(instance));
    provider.root.children.push_back(std::move(provider_node));
    module.components.push_back(std::move(provider));
    return module;
}

void test_consumer_surface_and_default() {
    ir::IrModule module = make_module();
    const std::vector<ir::IrDiagnostic> problems = ir::validate(module);
    const bool valid_ir = problems.empty();
    check(valid_ir, "the module validates");
    if (!valid_ir) {
        tessera::testing::err() << "  " << problems.front().code << ": " << problems.front().message
                                << "\n";
    }
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), result ? std::string() : result.error().front());
    if (!result) {
        return;
    }
    std::string all;
    for (const codegen::GeneratedFile& file : *result) {
        all += file.text;
    }
    // The default: the consumer's field starts at the createContext value.
    check(all.find("Theme env_theme_ = Theme{.accent = \"blue\"};") != std::string::npos,
          "the consumer's field starts at the createContext default");
    // The setter: a record has no generated equality, so the assignment is ungated.
    check(all.find("void AccentLabelBase<Self>::set_environment_theme(Theme value)") !=
              std::string::npos,
          "the consumer has a typed setter");
    // The push: the provider's apply_props pushes its record value into the consuming instance.
    check(all.find("set_environment_theme(Theme{.accent = prop_accent_})") != std::string::npos,
          "the provider's apply_props pushes its value into the consumer instance");
}

// Issue #1170: a provider around the component's own `{children}` slot. The consumer lives in the
// caller's slot content, so the provider exposes a sink registry and the caller registers one sink
// that moves its consumer.
ir::IrModule make_slot_module() {
    ir::IrModule module = make_module();
    ir::Component layout;
    layout.id = "comp::Layout";
    layout.component_id = "83";
    layout.name = "Layout";
    layout.source = span(0, 1);
    ir::Prop accent_prop;
    accent_prop.name = "accent";
    accent_prop.type = "string";
    layout.props.push_back(std::move(accent_prop));
    ir::Prop children_prop;
    children_prop.name = "children";
    children_prop.type = "children";
    layout.props.push_back(std::move(children_prop));
    layout.root = node_of(ir::NodeKind::View, "node::5", "805", 80);
    ir::Node provider_node = node_of(ir::NodeKind::View, "node::6", "806", 90);
    provider_node.provider = "ThemeContext";
    std::vector<ir::RecordField> provider_fields;
    provider_fields.push_back(ir::RecordField{"accent", ir::make_ref("prop::accent")});
    provider_node.provider_value = ir::make_record("Theme", std::move(provider_fields));
    provider_node.children.push_back(node_of(ir::NodeKind::Slot, "node::7", "807", 100));
    layout.root.children.push_back(std::move(provider_node));
    module.components.push_back(std::move(layout));

    ir::Component app;
    app.id = "comp::App";
    app.component_id = "84";
    app.name = "App";
    app.source = span(0, 1);
    app.root = node_of(ir::NodeKind::View, "node::8", "808", 110);
    ir::Node host = node_of(ir::NodeKind::Component, "node::9", "809", 120);
    host.component = "comp::Layout";
    ir::Node consumer = node_of(ir::NodeKind::Component, "node::10", "810", 130);
    consumer.component = "comp::AccentLabel";
    host.children.push_back(std::move(consumer));
    app.root.children.push_back(std::move(host));
    module.components.push_back(std::move(app));
    return module;
}

void test_provider_over_slot_content() {
    ir::IrModule module = make_slot_module();
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), result ? std::string() : result.error().front());
    if (!result) {
        return;
    }
    std::string all;
    for (const codegen::GeneratedFile& file : *result) {
        all += file.text;
    }
    check(all.find("void on_slot_context_ThemeContext(std::function<void(const Theme&)> sink);") !=
              std::string::npos,
          "the layout exposes a sink registry for the context it provides over its slot");
    check(all.find("slot_context_ThemeContext_sinks_.push_back(std::move(sink));") !=
              std::string::npos,
          "registration stores the sink");
    check(all.find("for (const auto& sink : slot_context_ThemeContext_sinks_)") !=
              std::string::npos,
          "apply_props delivers the provider value to the registered sinks");
    check(all.find(".on_slot_context_ThemeContext([this](const Theme& value) {") !=
              std::string::npos,
          "the caller registers one sink for its slot content");
    check(all.find("this->child_3_.set_environment_theme(value);") != std::string::npos,
          "the sink moves the consumer instance in the caller's slot content");
}

// Issue #1187 item 2: the consumer is reached only through an intermediate component's own
// children (`App` -> `Layout` slot -> `Wrapper` -> its own `AccentLabel`). The caller owns
// `Wrapper`, not the label, so the slot sink must chain: `App` sets `Wrapper`'s forwarder, whose
// sink re-delivers into `Wrapper`'s own sink list, which `Wrapper` registered on its label.
ir::IrModule make_nested_module() {
    ir::IrModule module = make_slot_module();
    ir::Component wrapper;
    wrapper.id = "comp::Wrapper";
    wrapper.component_id = "85";
    wrapper.name = "Wrapper";
    wrapper.source = span(0, 1);
    wrapper.root = node_of(ir::NodeKind::View, "node::11", "811", 140);
    ir::Node label = node_of(ir::NodeKind::Component, "node::12", "812", 150);
    label.component = "comp::AccentLabel";
    wrapper.root.children.push_back(std::move(label));
    module.components.push_back(std::move(wrapper));

    // The slot content becomes the wrapper around the consumer, not the consumer itself.
    for (ir::Component& candidate : module.components) {
        if (candidate.name == "App") {
            candidate.root.children.front().children.clear();
            ir::Node wrap = node_of(ir::NodeKind::Component, "node::13", "813", 160);
            wrap.component = "comp::Wrapper";
            candidate.root.children.front().children.push_back(std::move(wrap));
        }
    }
    return module;
}

void test_nested_consumer_through_intermediate() {
    ir::IrModule module = make_nested_module();
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), result ? std::string() : result.error().front());
    if (!result) {
        return;
    }
    std::string all;
    for (const codegen::GeneratedFile& file : *result) {
        all += file.text;
    }
    // The label is no longer the caller's instance: the caller must not set it directly.
    check(all.find("void on_slot_context_ThemeContext(std::function<void(const Theme&)> sink);") !=
              std::string::npos,
          "the layout still exposes its sink registry");
    check(all.find(".on_slot_context_ThemeContext([this](const Theme& value) {") !=
              std::string::npos,
          "the caller registers its sink on the layout for the wrapper's slot");
    check(all.find(".set_forwarded_ThemeContext(value);") != std::string::npos,
          "the caller's sink sets the intermediate's forwarded setter, not a consumer it does not "
          "own");
    check(all.find("forwarded_value_ThemeContext_ = value;") != std::string::npos,
          "the setter stores the forwarded value");
    check(all.find("void set_forwarded_ThemeContext(const Theme& value);") != std::string::npos,
          "the intermediate exposes the forwarded setter");
    check(all.find("WrapperBase<Self>::apply_props()") != std::string::npos,
          "the intermediate has an apply_props pass (the forwarded push lives there)");
    std::size_t at = 0;
    int hits = 0;
    while ((at = all.find("set_environment_theme(forwarded_value_ThemeContext_)", at)) !=
           std::string::npos) {
        ++hits;
        ++at;
    }
    check(hits >= 1, "the intermediate's sink reaches its consumer through the forwarded value");
    check(all.find("sink(forwarded_value_ThemeContext_);") != std::string::npos,
          "the intermediate's registry delivers the stored forwarded value to sinks below");
}

// #1187 item 1 (convergence): a screen in another file reads `OutletContext_Row` while the layout
// provides it. The generated C++ is one module, so the identity is the context const name: the
// reader's env entry `provider = "context:OutletContext_Row"` and the provider node's `provider =
// "OutletContext_Row"` match by that string, and the default the reader falls back to is the
// synthesized zero of the declaring file's `Row` (`{ id: "", count: 0 }`). The nested lowering
// pin (shim_router_nested) proves the IR side; this pins that the provider push and the consumer
// field the codegen emits for the two names meet.
void test_cross_file_outlet_context_reaches_reader() {
    ir::IrModule module;
    module.name = "crossfile";

    ir::RecordType row;
    row.id = "type::Row";
    row.name = "Row";
    row.source = span(20, 14);
    row.members.push_back(ir::RecordMember{"id", "string", false});
    row.members.push_back(ir::RecordMember{"count", "int", false});
    module.types.push_back(std::move(row));

    // The layout: `<Outlet context={ctx}/>` over its children slot, with the provider value the
    // record literal `{ id: "a", count: 2 }`. Its slot content is the screen instance (another
    // file), so the caller (the app) registers the sink that moves the screen's setter — the same
    // registry shape `test_provider_over_slot_content` pins for a same-file fixture.
    ir::Component layout;
    layout.id = "comp::Layout";
    layout.component_id = "90";
    layout.name = "Layout";
    layout.source = span(0, 1);
    ir::Prop children_prop;
    children_prop.name = "children";
    children_prop.type = "children";
    layout.props.push_back(std::move(children_prop));
    layout.root = node_of(ir::NodeKind::View, "node::910", "910", 80);
    ir::Node provider_node = node_of(ir::NodeKind::View, "node::911", "911", 90);
    provider_node.provider = "OutletContext_Row";
    std::vector<ir::RecordField> provided;
    provided.push_back(ir::RecordField{"id", ir::make_literal(std::string("a"))});
    provided.push_back(ir::RecordField{"count", ir::make_literal(std::int32_t(2))});
    provider_node.provider_value = ir::make_record("Row", std::move(provided));
    provider_node.children.push_back(node_of(ir::NodeKind::Slot, "node::912", "912", 100));
    layout.root.children.push_back(std::move(provider_node));
    module.components.push_back(std::move(layout));

    // The screen (another file): one environment entry over the same context name, starting at the
    // zero default the reader synthesized from the declaring file's record shape.
    ir::Component screen;
    screen.id = "comp::Screen";
    screen.component_id = "91";
    screen.name = "Screen";
    screen.source = span(0, 1);
    ir::Environment env;
    env.id = "env::row";
    env.name = "row";
    env.provider = "context:OutletContext_Row";
    env.type = "Row";
    env.source = span(30, 20);
    std::vector<ir::RecordField> zero;
    zero.push_back(ir::RecordField{"id", ir::make_literal(std::string())});
    zero.push_back(ir::RecordField{"count", ir::make_literal(std::int32_t(0))});
    env.argument = std::move(*ir::make_record("Row", std::move(zero)));
    screen.environment.push_back(std::move(env));
    screen.root = node_of(ir::NodeKind::Text, "node::913", "913", 50);
    module.components.push_back(std::move(screen));

    ir::Component app;
    app.id = "comp::App";
    app.component_id = "92";
    app.name = "App";
    app.source = span(0, 1);
    app.root = node_of(ir::NodeKind::View, "node::914", "914", 110);
    ir::Node host = node_of(ir::NodeKind::Component, "node::915", "915", 120);
    host.component = "comp::Layout";
    ir::Node consumer = node_of(ir::NodeKind::Component, "node::916", "916", 130);
    consumer.component = "comp::Screen";
    host.children.push_back(std::move(consumer));
    app.root.children.push_back(std::move(host));
    module.components.push_back(std::move(app));

    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), result ? std::string() : result.error().front());
    if (!result) {
        return;
    }
    std::string all;
    for (const codegen::GeneratedFile& file : *result) {
        all += file.text;
    }
    check(all.find("Row env_row_ = Row{.id = \"\", .count = 0};") != std::string::npos,
          "the cross-file reader starts at the declaring record's zero value");
    check(all.find("void ScreenBase<Self>::set_environment_row(Row value)") != std::string::npos,
          "the cross-file reader has the context setter");
    check(
        all.find("void on_slot_context_OutletContext_Row(std::function<void(const Row&)> sink);") !=
            std::string::npos,
        "the provider exposes its sink registry under the canonical context name");
    check(all.find("const Row value = Row{.id = \"a\", .count = 2};") != std::string::npos,
          "the provider materializes the layout's record literal for the registry");
    check(all.find("sink(value);") != std::string::npos,
          "the provider pushes the layout's record literal through the registry");
    check(all.find(".on_slot_context_OutletContext_Row([this](const Row& value) {") !=
              std::string::npos,
          "the caller registers the sink that reaches the reader in the slot content");
    check(all.find("set_environment_row(value);") != std::string::npos,
          "the registry sink reaches the reader's setter (provider value, not the zero default)");
}

} // namespace

int main() {
    test_consumer_surface_and_default();
    test_provider_over_slot_content();
    test_nested_consumer_through_intermediate();
    test_cross_file_outlet_context_reaches_reader();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen context tests passed\n";
    return 0;
}
