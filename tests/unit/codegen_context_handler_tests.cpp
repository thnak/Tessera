// SPDX-License-Identifier: MIT

// Issue #1612: generated C++ for static contexts carrying a declared handler. The consumer stores
// a carrier with the provider's `void*` and a static thunk into the provider's generated base;
// calling it emits a guarded thunk call. No `std::function` is created for the handler itself.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <algorithm>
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

ir::SourceSpan span(std::uint32_t offset, std::uint32_t length) {
    ir::SourceSpan value;
    value.file = "ui/Nav.tsx";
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

ir::Component make_component(std::string id, std::string numeric, std::string name) {
    ir::Component component;
    component.id = std::move(id);
    component.component_id = std::move(numeric);
    component.name = std::move(name);
    component.source = span(0, 1);
    return component;
}

ir::Prop href_prop() {
    ir::Prop prop;
    prop.name = "href";
    prop.type = "string";
    prop.optional = true;
    return prop;
}

ir::Handler context_call_handler(std::string target, std::uint32_t offset) {
    ir::Handler handler;
    handler.id = "handler::1";
    handler.source = span(offset, 4);
    ir::Action call;
    call.kind = ir::ActionKind::CallContext;
    call.target = std::move(target);
    call.args.push_back(ir::make_ref("prop::href"));
    handler.actions.push_back(std::move(call));
    return handler;
}

ir::Component make_consumer(std::string id, std::string numeric, std::string name,
                            std::string context, std::string type, bool record_context,
                            std::uint32_t offset) {
    ir::Component component = make_component(std::move(id), std::move(numeric), std::move(name));
    component.props.push_back(href_prop());
    ir::Environment env;
    env.id = "env::nav";
    env.name = "nav";
    env.provider = "context:" + context;
    env.type = std::move(type);
    env.source = span(offset, 4);
    if (record_context) {
        std::vector<ir::RecordField> fields;
        fields.push_back(ir::RecordField{"label", ir::make_literal(std::string("go"))});
        env.argument = std::move(*ir::make_record("Nav", std::move(fields)));
    } else {
        env.argument = std::move(*ir::make_literal(ir::Null{}));
    }
    component.environment.push_back(std::move(env));
    component.handlers.push_back(
        context_call_handler(record_context ? "env::nav.navigate" : "env::nav", offset + 10));
    component.root = node_of(ir::NodeKind::View, "node::a" + std::to_string(offset),
                             "9" + std::to_string(offset), offset);
    return component;
}

ir::Component make_provider(std::string id, std::string numeric, std::string name,
                            std::string context, std::string target_component, bool record_context,
                            std::uint32_t offset) {
    ir::Component component = make_component(std::move(id), std::move(numeric), std::move(name));
    component.props.push_back(href_prop());
    ir::Handler handler;
    handler.id = "handler::1";
    handler.params.push_back(ir::Param{"path", "string"});
    handler.source = span(10, 4);
    component.handlers.push_back(std::move(handler));
    component.root = node_of(ir::NodeKind::View, "node::b" + std::to_string(offset),
                             "8" + std::to_string(offset), offset);
    ir::Node provider = node_of(ir::NodeKind::View, "node::c" + std::to_string(offset),
                                "7" + std::to_string(offset), offset + 1);
    provider.provider = std::move(context);
    if (record_context) {
        std::vector<ir::RecordField> fields;
        fields.push_back(ir::RecordField{"label", ir::make_literal(std::string("route"))});
        fields.push_back(
            ir::RecordField{"navigate", ir::make_handler_ref("handler::1", "handler<string>")});
        provider.provider_value = ir::make_record("Nav", std::move(fields));
    } else {
        provider.provider_value = ir::make_handler_ref("handler::1", "handler<string>");
    }
    ir::Node instance = node_of(ir::NodeKind::Component, "node::d" + std::to_string(offset),
                                "6" + std::to_string(offset), offset + 2);
    instance.component = std::move(target_component);
    instance.props.emplace("href", ir::make_literal(std::string("/home")));
    provider.children.push_back(std::move(instance));
    component.root.children.push_back(std::move(provider));
    return component;
}

ir::IrModule make_module() {
    ir::IrModule module;
    module.name = "nav";

    ir::RecordType nav;
    nav.id = "type::Nav";
    nav.name = "Nav";
    nav.source = span(20, 10);
    nav.members.push_back(ir::RecordMember{"label", "string", false});
    nav.members.push_back(ir::RecordMember{"navigate", "handler<string>", false});
    module.types.push_back(std::move(nav));

    module.components.push_back(make_consumer("comp::DirectLink", "81", "DirectLink", "NavContext",
                                              "handler<string>", false, 30));
    module.components.push_back(make_provider("comp::DirectHost", "82", "DirectHost", "NavContext",
                                              "comp::DirectLink", false, 50));
    module.components.push_back(
        make_consumer("comp::RecordLink", "83", "RecordLink", "NavRecordContext", "Nav", true, 70));
    module.components.push_back(make_provider("comp::RecordHost", "84", "RecordHost",
                                              "NavRecordContext", "comp::RecordLink", true, 90));
    std::sort(module.components.begin(), module.components.end(),
              [](const ir::Component& left, const ir::Component& right) {
                  return left.name < right.name;
              });
    return module;
}

std::string generated_text() {
    ir::IrModule module = make_module();
    const std::vector<ir::IrDiagnostic> problems = ir::validate(module);
    check(problems.empty(), "the handler-context module validates");
    if (!problems.empty()) {
        tessera::testing::err() << "  " << problems.front().code << ": " << problems.front().message
                                << "\n";
    }
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), result ? std::string() : result.error().front());
    if (!result) {
        return {};
    }
    std::string all;
    for (const codegen::GeneratedFile& file : *result) {
        all += "// FILE " + file.path + "\n" + file.text;
    }
    return all;
}

void test_direct_handler_carrier() {
    const std::string all = generated_text();
    check(all.find("struct Context_NavContext") != std::string::npos,
          "a direct handler context emits a carrier struct");
    check(all.find("void (*context_handler_thunk_)(void*, const std::string&) = nullptr;") !=
              std::string::npos,
          "the carrier stores the void* and the generated base thunk signature");
    check(all.find("Context_NavContext env_nav_ = {};") != std::string::npos,
          "the consumer starts with an empty carrier (the null default is a no-op)");
    check(
        all.find("env_nav_.context_handler_thunk_(env_nav_.context_handler_owner_, prop_href_)") !=
            std::string::npos,
        "the consumer call guards and calls through the generated thunk");
    check(all.find("context_handler_node__c50_value") != std::string::npos,
          "the provider emits a thunk naming the provider node");
    check(all.find("component->handler_1(arg0);") != std::string::npos,
          "the thunk calls the provider's generated handler method through the base");
}

void test_record_handler_carrier() {
    const std::string all = generated_text();
    check(all.find("Context_NavRecordContext") != std::string::npos,
          "a record handler context emits a carrier struct");
    check(all.find("void (*context_handler_navigate_thunk_)(void*, const std::string&) = "
                   "nullptr;") != std::string::npos,
          "the carrier has one thunk member per handler record field");
    check(all.find("env_nav_.context_handler_navigate_thunk_("
                   "env_nav_.context_handler_navigate_owner_, prop_href_)") != std::string::npos,
          "a record handler field call goes through its thunk member");
    check(all.find("Context_NavRecordContext{.label = \"go\"}") != std::string::npos,
          "the carrier carries the context's data field from the default");
}

} // namespace

int main() {
    test_direct_handler_carrier();
    test_record_handler_carrier();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen context handler tests passed\n";
    return 0;
}
