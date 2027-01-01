// SPDX-License-Identifier: MIT

// Entry point and deterministic writer of the first C++ codegen slice.

#include "check_identifiers.hpp"
#include "component/emit_component.hpp"
#include "core/custom_element_scope.hpp"
#include "core/data_driven_scope.hpp"
#include "core/image_target_scope.hpp"
#include "emit_stylesheet_embed.hpp"
#include "emit_theme_embed.hpp"
#include "emit_types_header.hpp"
#include "emit_vector_assets.hpp"
#include "hooks/context_handlers.hpp"
#include "hooks/emit_store.hpp"
#include "nodes/emit_composition.hpp"
#include "plan/emit_static_names.hpp"
#include "tessera/compiler/ir/secret_state.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <deque>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen {
namespace {

bool valid_namespace(std::string_view name) {
    if (name.empty() || (std::isdigit(static_cast<unsigned char>(name.front())) != 0)) {
        return false;
    }
    for (const char c : name) {
        const auto ch = static_cast<unsigned char>(c);
        if (std::isalnum(ch) == 0 && c != '_') {
            return false;
        }
    }
    return true;
}

CodegenErrors single(std::string message) {
    CodegenErrors errors;
    errors.push_back(std::move(message));
    return errors;
}

// The first unknown embed path in sorted order: the caller's embed order is not part of the
// contract, so the diagnostic must not depend on it.
std::optional<std::string> first_unknown_embed(const ir::IrModule& module,
                                               std::span<const StylesheetEmbed> embeds) {
    std::vector<std::string_view> unknown;
    for (const StylesheetEmbed& embed : embeds) {
        if (embed.attached) {
            continue;
        }
        const bool known =
            std::any_of(module.stylesheets.begin(), module.stylesheets.end(),
                        [&](const ir::StylesheetRef& sheet) { return sheet.path == embed.path; });
        if (!known) {
            unknown.push_back(embed.path);
        }
    }
    if (unknown.empty()) {
        return std::nullopt;
    }
    return std::string(*std::min_element(unknown.begin(), unknown.end()));
}

// The first embed naming `path`, or nullptr. A duplicate path keeps the caller's first blob, so the
// result stays deterministic for a given embed list.
const StylesheetEmbed* find_embed(std::span<const StylesheetEmbed> embeds, std::string_view path) {
    for (const StylesheetEmbed& embed : embeds) {
        if (embed.path == path) {
            return &embed;
        }
    }
    return nullptr;
}

} // namespace

namespace internal {} // namespace internal

std::vector<std::string> codegen_warnings(const ir::IrModule& module,
                                          std::span<const StylesheetEmbed> embeds) {
    std::vector<std::string> warnings;
    for (const ir::StylesheetRef& sheet : module.stylesheets) {
        if (find_embed(embeds, sheet.path) != nullptr) {
            continue;
        }
        warnings.push_back("TESSERA_CG_STYLESHEET_NOT_EMBEDDED: stylesheet `" + sheet.path +
                           "` is not embedded in the generated code; apply it at startup with "
                           "compile_stylesheet() or the tessera.json `ui.styles` list");
    }
    for (const ir::SecretWarning& secret : ir::annotate_secrets(module).warnings) {
        warnings.push_back(secret.code + ": " + secret.message);
    }
    return warnings;
}

CodegenResult generate(const ir::IrModule& module, std::span<const StylesheetEmbed> embeds,
                       std::optional<EmbeddedTheme> theme, CodegenOptions options) {
    if (!valid_namespace(module.name)) {
        return std::unexpected(single(
            "TESSERA_CODEGEN_UNSUPPORTED: module.name `" + module.name +
            "` is not a C++ namespace identifier; decision 14 takes it from the project config"));
    }
    if (const std::optional<std::string> unknown = first_unknown_embed(module, embeds)) {
        return std::unexpected(single("TESSERA_CODEGEN_STYLESHEET_UNKNOWN: stylesheet blob for `" +
                                      *unknown + "` is not a stylesheet of this module"));
    }
    std::vector<const ir::Component*> components;
    components.reserve(module.components.size());
    for (const ir::Component& component : module.components) {
        components.push_back(&component);
    }
    std::sort(components.begin(), components.end(),
              [](const ir::Component* left, const ir::Component* right) {
                  return left->name < right->name;
              });
    for (std::size_t i = 1; i < components.size(); ++i) {
        if (components[i - 1]->name == components[i]->name) {
            return std::unexpected(single("TESSERA_CODEGEN_UNSUPPORTED: duplicate component `" +
                                          components[i]->name + "`"));
        }
    }
    if (std::string keyword = internal::keyword_identifier(module); !keyword.empty()) {
        return std::unexpected(single(std::move(keyword)));
    }
    if (std::string collision = internal::static_name_collision(module); !collision.empty()) {
        return std::unexpected(single(std::move(collision)));
    }
    (void)ir::annotate_secrets(module); // ADR-164: the marks the emitters read
    const internal::InlineStyleResolverScope resolver_scope(options.inline_style_resolver);
    const internal::DataDrivenTemplateScope template_scope(options.data_driven_template);
    const internal::ImageTargetScope image_target_scope(options.image_target);
    const internal::CustomElementSchemaScope custom_element_scope(options.custom_elements);
    std::vector<GeneratedFile> files;
    std::string cycle_error;
    if (internal::reject_component_cycle(module, cycle_error)) {
        return std::unexpected(single(std::move(cycle_error)));
    }
    // Synthesized `Path` vector assets first: their diagnostics win over per-component emission,
    // and a rejected prop must produce no partial file set (docs/design/compiler.md section 11).
    std::vector<internal::VectorAsset> vector_assets;
    std::string vector_error;
    if (!internal::collect_vector_assets(module, vector_assets, vector_error)) {
        return std::unexpected(single(std::move(vector_error)));
    }
    for (const ir::Component* component : components) {
        std::string error;
        if (!internal::emit_component(*component, module, files, error, options)) {
            return std::unexpected(single(std::move(error)));
        }
    }
    // ADR-051 slice 4: the module's record aggregates, in one per-module header (see
    // `emit_types_header.hpp` for why this is not a component header). A module without records
    // emits nothing here, which is what keeps every existing golden byte-identical.
    if (!module.types.empty() || internal::module_has_context_handlers(module)) {
        GeneratedFile types;
        std::string types_error;
        if (!internal::emit_types_header(module, types, types_error)) {
            return std::unexpected(single(std::move(types_error)));
        }
        files.push_back(std::move(types));
    }
    // Issue #1102: the service class of each zustand-shim store, one header per store. It names the
    // record type of `<module>_types.hpp`, so it follows the types header above.
    for (const ir::Store& store : module.stores) {
        GeneratedFile header;
        std::string store_error;
        if (!internal::emit_store_header(module, store, header, store_error)) {
            return std::unexpected(single(std::move(store_error)));
        }
        files.push_back(std::move(header));
    }
    std::vector<internal::ResolvedStylesheet> resolved;
    resolved.reserve(module.stylesheets.size());
    for (const ir::StylesheetRef& sheet : module.stylesheets) {
        const StylesheetEmbed* embed = find_embed(embeds, sheet.path);
        if (embed == nullptr) {
            continue;
        }
        resolved.push_back(internal::ResolvedStylesheet{sheet.id, sheet.path,
                                                        std::span<const std::uint8_t>(embed->bytes),
                                                        std::string_view(embed->table_source)});
    }
    // The attached sheets follow in embed order. The id numbers them, so two paths that spell the
    // same C++ identifier (`../a.css` and `a.css`) do not share a namespace.
    std::deque<std::string> attached_ids;
    for (const StylesheetEmbed& embed : embeds) {
        if (!embed.attached) {
            continue;
        }
        attached_ids.push_back("attached::" + std::to_string(attached_ids.size()) +
                               "::" + embed.path);
        resolved.push_back(internal::ResolvedStylesheet{attached_ids.back(), embed.path,
                                                        std::span<const std::uint8_t>(embed.bytes),
                                                        std::string_view(embed.table_source)});
    }
    std::vector<internal::ResolvedStylesheet> blob_sheets;
    std::vector<internal::ResolvedStylesheet> table_sheets;
    for (const internal::ResolvedStylesheet& sheet : resolved) {
        if (!sheet.bytes.empty()) {
            blob_sheets.push_back(sheet);
        }
        if (!sheet.table_source.empty()) {
            table_sheets.push_back(sheet);
        }
    }
    if (!blob_sheets.empty()) {
        files.push_back(GeneratedFile{module.name + "_stylesheets.hpp",
                                      internal::emit_stylesheet_header(module.name, blob_sheets)});
    }
    if (!table_sheets.empty()) {
        files.push_back(
            GeneratedFile{module.name + "_style_tables.hpp",
                          internal::emit_style_tables_header(module.name, table_sheets)});
    }
    if (theme.has_value()) {
        files.push_back(GeneratedFile{module.name + "_theme.hpp",
                                      internal::emit_theme_header(module.name, theme->bytes)});
    }
    if (!vector_assets.empty()) {
        files.push_back(
            GeneratedFile{module.name + "_vector_assets.hpp",
                          internal::emit_vector_assets_header(module.name, vector_assets)});
    }
    return files;
}

} // namespace tessera::compiler::codegen
