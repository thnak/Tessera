// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/codegen/codegen.hpp"

#include <span>

// The custom-element manifest schema of the generate() call active on this thread (issue #1432):
// the codegen library never links the manifest parser, so the CLI passes the parsed entries in
// CodegenOptions and the node emitter reads the prop types through this thread-local scope, the
// pattern of inline_style_scope.hpp and image_target_scope.hpp.
namespace tessera::compiler::codegen::internal {

inline thread_local std::span<const CustomElementSchema> g_custom_element_schema;

[[nodiscard]] inline const CustomElementSchema*
active_custom_element_schema(const std::string& id) noexcept {
    for (const CustomElementSchema& schema : g_custom_element_schema) {
        if (schema.id == id) {
            return &schema;
        }
    }
    return nullptr;
}

class CustomElementSchemaScope {
public:
    explicit CustomElementSchemaScope(std::span<const CustomElementSchema> schema) noexcept
        : previous_(g_custom_element_schema) {
        g_custom_element_schema = schema;
    }
    ~CustomElementSchemaScope() {
        g_custom_element_schema = previous_;
    }
    CustomElementSchemaScope(const CustomElementSchemaScope&) = delete;
    CustomElementSchemaScope& operator=(const CustomElementSchemaScope&) = delete;

private:
    std::span<const CustomElementSchema> previous_;
};

} // namespace tessera::compiler::codegen::internal
