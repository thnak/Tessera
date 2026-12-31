// SPDX-License-Identifier: MIT

#include "emit_async_stale.hpp"
#include "emit_payload_locals.hpp"
#include "emit_resources.hpp"

namespace tessera::compiler::codegen::internal {

bool emit_stale_prologue(CppWriter& writer, const ir::Component& component,
                         std::span<const std::size_t> resources, std::span<const ir::Param> scope,
                         std::string& error) {
    const auto name = [](std::size_t index) { return "tessera_key_" + std::to_string(index); };
    // One block per key, filling the `ResourceKey` local `key`.
    const auto fill = [&](std::size_t index, const std::string& declare,
                          const LocalBindings& locals) {
        writer.line("{");
        ++writer.indent;
        writer.line(declare);
        if (!emit_key_fields(writer, component, component.resources[index], locals, error)) {
            return false;
        }
        return true;
    };
    const auto close = [&] {
        --writer.indent;
        writer.line("}");
    };
    for (const std::size_t index : resources) {
        writer.line("tessera::ui::pending::ResourceKey " + name(index) + ";");
        if (!fill(index, "auto& key = " + name(index) + ";", payload_field_locals(scope))) {
            return false;
        }
        close();
    }
    writer.line("[[maybe_unused]] const auto tessera_keep_keys = [&] {");
    ++writer.indent;
    for (const std::size_t index : resources) {
        writer.line(name(index) + " = tessera::ui::pending::ResourceKey();");
        if (!fill(index, "auto& key = " + name(index) + ";", {})) {
            return false;
        }
        close();
    }
    --writer.indent;
    writer.line("};");
    writer.line("[[maybe_unused]] const auto tessera_stale = [&] {");
    ++writer.indent;
    writer.line("bool stale = false;");
    for (const std::size_t index : resources) {
        if (!fill(index, "tessera::ui::pending::ResourceKey key;", {})) {
            return false;
        }
        writer.line("stale = stale || !key.same_as(" + name(index) + ");");
        close();
    }
    writer.line("return stale;");
    --writer.indent;
    writer.line("};");
    return true;
}

} // namespace tessera::compiler::codegen::internal
