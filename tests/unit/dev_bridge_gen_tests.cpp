// SPDX-License-Identifier: MIT

// The text `tessera_dev_bridge` writes: one registration per manifest member and store member,
// converters by field name, and a member it cannot convert is listed instead of emitted. That
// the text compiles is what building `notes_dev` checks (scripts/ci/notes_app_lane.py).

#include "bridge_gen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>

namespace {

namespace ir = tessera::compiler::ir;
namespace services = tessera::compiler::services;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "dev_bridge_gen: " << message << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    ir::IrModule module;
    ir::RecordType row;
    row.name = "Row";
    row.members = {{"id", "int", false}, {"note", "string", true}, {"tags", "list<string>", false}};
    module.types.push_back(std::move(row));
    ir::Store store;
    store.name = "CartStore";
    store.state_type = "Row";
    module.stores.push_back(std::move(store));

    services::ServicesManifest manifest;
    services::ManifestService api;
    api.name = "Api";
    api.cpp_type = "demo::Api";
    api.header = "demo/api.hpp";
    api.methods = {{"add", {{"row", "Row"}}, "void", false, false},
                   {"load", {{"key", "string"}}, "int", true, false},
                   {"odd", {{"when", "Missing"}}, "void", false, false}};
    api.observables = {{"rows", "list<Row>", false}, {"param", "string", true}};
    manifest.services.push_back(std::move(api));

    const tessera::dev::BridgeSource source = tessera::dev::generate_bridge(module, manifest);
    const auto has = [&source](std::string_view text) {
        return source.text.find(text) != std::string::npos;
    };
    expect(has("#include \"demo/api.hpp\"") && has("#include \"CartStore.store.hpp\""), "headers");
    expect(has("registry.method<demo::Api>(") && has("&demo::Api::add, nothing"), "a method");
    expect(has("registry.async_method<demo::Api>(") && has("&demo::Api::load, bridge::to_int"),
           "an async method");
    expect(has("return service.rows();") && has("return service.param(key);"), "observables");
    expect(has("if (value.note)") && has("bridge::from_optional(bridge::from_string)"),
           "an optional member");
    expect(has("tessera::store::CartStore::state") ||
               has("\"tessera::store::CartStore\", \"state\""),
           "a store's state");
    expect(source.skipped.size() == 1 && !has("demo::Api::odd"), "an unknown type is skipped");
    expect(has("tessera::dev::run_cli"), "the entry point");
    return failures == 0 ? 0 : 1;
}
