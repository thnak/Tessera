// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/module.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// First C++ codegen slice (docs/design/codegen.md): one `.hpp` and one `.cpp` per IR component.
// The generated translation unit is a pure function of the IR: same IR, same bytes.
namespace tessera::compiler::codegen {

struct GeneratedFile {
    // Deterministic: `<Component>.hpp` / `<Component>.cpp`, plus `<module.name>_stylesheets.hpp`
    // when the module has embedded stylesheet blobs.
    std::string path;
    std::string text;
};

// One compiled stylesheet of the module (issue #81, ADR-048): the serializer output of
// `tessera::ui::style::serialize_stylesheet`. Codegen never compiles CSS itself; the caller (the
// CLI) owns that, so the library keeps its IR-only dependency (AGENTS.md non-negotiable 4).
struct StylesheetEmbed {
    std::string path;                // must equal an ir::StylesheetRef::path
    std::vector<std::uint8_t> bytes; // serialize_stylesheet() output
    // The constexpr table source of the same sheet (ADR-120): `write_static_stylesheet_source` with
    // the identifier `Sheet`, which `generate` wraps in a namespace of its own. Empty when the
    // caller wants the blob only. When any embed has it, `<module>_style_tables.hpp` is written.
    std::string table_source = {};
    // A sheet the app's C++ attaches (`--stylesheets`): `path` matches no `ir::StylesheetRef`, and
    // the registration tables list it after the module's sheets, in `embeds` order.
    bool attached = false;
};

// The project's theme asset as the CLI serialized it (issue #81, ADR-048;
// docs/specs/compiled-stylesheet-v1.md "Theme asset blob"). Codegen never parses the asset JSON:
// the caller owns `serialize_theme_asset()`, so the library keeps its IR-only dependency.
struct EmbeddedTheme {
    std::vector<std::uint8_t> bytes; // serialize_theme_asset() output
};

// How components are emitted: ADR-040, one header-only `<Component>.g.hpp` declaring
// `<namespace>::gen::<Component>Base<Self>`, which a developer-owned `<Component> final : public
// gen::<Component>Base<<Component>>` derives from. Every `bind::<id>` is a required member of the
// developer class, checked by a static_assert in the base's `build()`. This is the only path
// (issue #219): the legacy struct plus merged protected regions is gone.

// One `TESSERA_CODEGEN_*` error. Lowering/codegen stops at the first unsupported construct; no
// partial file set is returned.
using CodegenErrors = std::vector<std::string>;
using CodegenResult = std::expected<std::vector<GeneratedFile>, CodegenErrors>;

// One resolved static inline style declaration (ADR-085 slice 6). `property_id` is a
// `PropertyId` enumerator name (`Width`) and `value_expression` a C++ expression of type
// `tessera::ui::style::ComputedValue` built from the parsed value. The codegen library never
// includes the style engine (layering rule), so the caller supplies the resolution callbacks.
struct TypedInlineStyle {
    std::string property_id;
    // A `ComputedValue` expression, or the literal CSS text when `text_literal` is true (table-
    // backed keyword/colour/aggregate values: the dynamic setter parses them once at the call).
    std::string value_expression;
    bool text_literal = false;
};

enum class InlineStyleResolution : std::uint8_t {
    // Emit typed setter calls for the entries filled in `out`.
    Resolved,
    // Keep the text-as-input setter call (`set_inline_style_text("name", "value")`).
    Fallback,
    // Reject the declaration with `error` (without source location; codegen adds that).
    Error,
};

// Callback seam for typed inline style lowering. A caller that links the style engine resolves a
// static declaration and a dynamic declaration's property name to a `PropertyId`; a caller with no
// resolver (the codegen library goldens) keeps the pre-ADR-085 text calls byte for byte.
struct InlineStyleResolver {
    void* context = nullptr;
    // Resolves one static inline style declaration (literal text). On `Resolved`, `out` is
    // non-empty (a shorthand expands to one entry per longhand).
    InlineStyleResolution (*resolve_static)(void* context, std::string_view property,
                                            std::string_view value,
                                            std::vector<TypedInlineStyle>& out,
                                            std::string& error) = nullptr;
    // Resolves a dynamic inline style declaration's property name to a longhand `PropertyId`
    // enumerator; `Fallback` keeps the text-name setter (a custom property or shorthand).
    InlineStyleResolution (*resolve_property)(void* context, std::string_view property,
                                              std::string& property_id,
                                              std::string& error) = nullptr;
};

// The custom-element manifest data codegen needs to apply `<CustomElement>` props and adapt
// manifest event payloads (docs/specs/custom-elements-v1.md section 4). The codegen library keeps
// its IR-only dependency and never links the manifest parser, so the caller (the CLI) passes the
// parsed entries here; direct library callers may omit it (prop types are then inferred from the
// IR expression).
struct CustomElementPropSchema {
    std::string name;
    std::string type; // bool, int, float, string, color, vec2, vec3, vec4, mat4, texture, ...
};

struct CustomElementEventFieldSchema {
    std::string name;
    std::string type; // bool, int, float, string, color, vec2, vec3, vec4, optionally with `[]`
};

struct CustomElementEventSchema {
    std::string name; // manifest event name (`select`)
    std::vector<CustomElementEventFieldSchema> payload;
};

struct CustomElementSchema {
    std::string id; // manifest element id (`Gauge`, `acme.Gauge`)
    std::vector<CustomElementPropSchema> props;
    std::vector<CustomElementEventSchema> events;
    std::vector<std::string> input; // pointer, wheel, key, text, gamepad
};

// Emission switches. The default is the byte-identical output every committed golden records, so a
// new switch here must default to "off" unless the goldens are deliberately regenerated.
struct CodegenOptions {
    // Emit `#line <tsx-line> "<tsx-file>"` before every statement the IR gives a `SourceSpan`
    // (node creation and binding contracts), and restore the generated file's own numbering
    // afterwards (issue #78, #1843). Off by default: the directives change every generated byte,
    // while the generated project's build rule passes it on for Debug builds only.
    bool line_directives = false;
    // Typed inline style lowering (ADR-085 slice 6). Null keeps the text setter calls, which is
    // what golden comparisons over the IR-only library use.
    const InlineStyleResolver* inline_style_resolver = nullptr;
    // The target platform whose image decoders decide build-time format filtering of a structured
    // `Image sources` list (#1299 decision 2, #1359), one of `windows`/`linux`. A group whose
    // `type` the target cannot decode is left out; a list left with no group is an error. Empty
    // uses the baseline PNG/JPEG/WebP decoder set.
    std::string image_target;
    // The project element manifest schema (issue #1432 slice 6/7), in manifest order. Empty keeps
    // prop typing inferred from the IR expression; generated mounting/event adapters still work for
    // the manifest ids recorded in the IR.
    std::vector<CustomElementSchema> custom_elements;
    // ADR-149 (issue #1893, docs/design/data-driven-components.md): the bodies leave the header for
    // a non-template core in `<Component>.g.cpp`, reached from the developer class through a slot
    // table, and a fully static View/Text subtree is one constexpr ComponentTemplateNode table. Off
    // by default so every existing golden keeps its bytes.
    bool data_driven_template = false;
};

// Generates the C++ files of every component of `module`, sorted by component name. The module name
// becomes the C++ namespace root of the generated bases.
//
// When at least one stylesheet of `module` has a blob in `embeds`, exactly one extra file
// `<module.name>_stylesheets.hpp` is appended (see docs/specs/compiled-stylesheet-v1.md section 9):
// the blobs as `inline constexpr` byte arrays plus the `kEmbeddedStylesheets` table, in
// `module.stylesheets` order. A sheet without a blob is skipped and keeps its warning. An embed
// whose `path` is not a stylesheet of the module is a `TESSERA_CODEGEN_STYLESHEET_UNKNOWN` error.
//
// When at least one embed carries a `table_source`, exactly one more file
// `<module.name>_style_tables.hpp` is appended (ADR-120): each sheet's tables in a namespace of
// its own and the `kStaticStylesheets` registration table, in `module.stylesheets` order. A sheet
// without a blob byte array is still listed there; the blob header is written only for embeds with
// bytes.
//
// When `theme` is set, exactly one more file `<module.name>_theme.hpp` is appended: the blob as an
// `inline constexpr` byte array and a `kEmbeddedTheme` record. No theme means no extra file and no
// new warning.
[[nodiscard]] CodegenResult generate(const ir::IrModule& module,
                                     std::span<const StylesheetEmbed> embeds = {},
                                     std::optional<EmbeddedTheme> theme = std::nullopt,
                                     CodegenOptions options = {});

// One member the developer class of a component must define (ADR-040 decision item 3): the
// `bind::<id>` of the TSX, the member name, the declaration a developer writes and the TSX
// location, in component-name then IR order.
struct RequiredBinding {
    std::string component;
    std::string id;        // `bind::sync`
    std::string member;    // `sync`
    std::string signature; // `void sync()`
    std::string source;    // `ui/Counter.tsx:12:5`
};

// The members every developer class must define. Empty with `error` set when a binding names a
// payload or return type that has no C++ form.
[[nodiscard]] std::vector<RequiredBinding> required_bindings(const ir::IrModule& module,
                                                             std::string& error);

// The developer-owned stubs of every component (ADR-040 decision item 6): `<Component>.hpp`
// declares `<Component> final : public gen::<Component>Base<<Component>>` with one private member
// per binding and the friend declaration, `<Component>.cpp` defines them with a TODO body. The CLI
// writes these only when they do not exist and never rewrites them.
//
// `compile_once` adds the explicit-instantiation pair that compiles the generated base once:
// `extern template struct gen::<Component>Base<<Component>>;` after the class in the header and
// the matching `template struct ...;` in the source. The stubs then only work when
// `<Component>.cpp` is linked wherever `<Component>.hpp` is used, which is what the CLI's own
// build rules (`tessera_add_app`, `tessera_add_component_library`) guarantee; an in-process
// caller that writes only the header (an inline-only component) leaves it off.
[[nodiscard]] CodegenResult scaffold(const ir::IrModule& module, bool compile_once = false);

// Non-fatal findings for `module`, one `TESSERA_CG_*: ...` string each, in a deterministic order.
// Today: a stylesheet of the module that the caller supplied no blob for is
// `TESSERA_CG_STYLESHEET_NOT_EMBEDDED`, because generated code has no other way to deliver its CSS
// (issue #80/#81); an embedded sheet never warns.
[[nodiscard]] std::vector<std::string>
codegen_warnings(const ir::IrModule& module, std::span<const StylesheetEmbed> embeds = {});

} // namespace tessera::compiler::codegen
