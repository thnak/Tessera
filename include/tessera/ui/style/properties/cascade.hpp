// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/foundation/value/typed_theme_tokens.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/foundation/value/value_fwd.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/query/length_math.hpp"
#include "tessera/ui/style/query/style_environment.hpp"
#include "tessera/ui/style/selector/selector.hpp"
#include "tessera/ui/style/syntax/parser.hpp"
#include "tessera/ui/style/var/property_registration.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace tessera::ui::style {

// A recognised declaration that cannot be honoured is never silent (stylesheet-v1 section 10).
enum class StyleDiagnosticKind : std::uint8_t {
    UnsupportedProperty,
    // A recognised property whose value uses a form V1 does not implement (box-shadow `inset`,
    // 3D transform functions, SVG-only pointer-events keywords). The
    // declaration is kept; the engine ignores the unsupported part.
    UnsupportedValue,
    InvalidShorthand,
    InvalidAtRule,
    // A custom property participates in a var() dependency cycle. Cycle members are invalid at
    // computed-value time (TESSERA_CSS_VAR_CYCLE, stylesheet-v1 section 15).
    VarCycle,
    // A var() reference names no custom property and has no usable fallback
    // (TESSERA_CSS_UNRESOLVED_VAR, stylesheet-v1 section 15).
    UnresolvedVar,
    // A `::part(name)` rule names a part that a library component does not declare
    // (TESSERA_CSS_UNDECLARED_PART, stylesheet-v1 section 6.3). App components are not diagnosed:
    // only a library component publishes its part names (ADR-047 item 3).
    UndeclaredPart,
    // An `@import` that was not inlined (ADR-141 section 1): a late or malformed rule, a missing
    // resolver, an unresolved file, a cycle. `StyleDiagnostic::property` holds the stable
    // `TESSERA_CSS_IMPORT_*` code and `message` the import chain; the build fails on it, a
    // design-time text sheet only reports it.
    ImportError,
};

struct StyleDiagnostic {
    StyleDiagnosticKind kind = StyleDiagnosticKind::UnsupportedProperty;
    std::size_t offset = 0;
    std::string property;
    std::string message;
    // The file `offset` is relative to, when it is not the sheet being prepared: set for an
    // `ImportError` raised inside an imported file (its `ImportResolver` id), empty otherwise.
    // A default member initializer, so the many four-value `StyleDiagnostic{...}` sites stay free
    // of
    // `-Wmissing-field-initializers` under `-Wextra`.
    std::string file = {};
};

enum class Origin : std::uint8_t {
    UserAgent,
    User,
    Theme,
    Author,
    Inline,
};

inline constexpr std::uint32_t kUnlayeredLayer = UINT32_MAX;

struct CascadeDeclaration {
    std::string property;
    std::string value;
    bool important = false;
    Origin origin = Origin::Author;
    Specificity specificity;
    std::uint64_t source_order = 0;
    std::uint32_t layer = kUnlayeredLayer;
    // The prepared scalar typed form (ADR-085 slice 3), with indices into the sheet's typed
    // tables; `ValueTag::None` for hand-built declarations and untyped values.
    ComputedValue typed{};
};

struct CascadeKey {
    Origin origin = Origin::Author;
    bool important = false;
    Specificity specificity;
    std::uint64_t source_order = 0;
    std::uint32_t layer = kUnlayeredLayer;
};

CascadeKey cascade_key(const CascadeDeclaration& declaration);
bool cascades_over(const CascadeKey& candidate, const CascadeKey& current);
bool cascades_over(const CascadeDeclaration& candidate, const CascadeDeclaration& current);

bool is_inherited_property(std::string_view property);

// How many times, on this thread, a declaration took `width` or `height` from its parent with the
// `inherit` keyword. A host that never saw one can restyle only the root when the window size
// changes: the size is not an inherited property, so nothing below the root can read the old value.
[[nodiscard]] std::uint64_t inherit_size_uses() noexcept;

class CascadeTable {
public:
    void add(CascadeDeclaration declaration);
    void add_declarations(const std::vector<Declaration>& declarations, Origin origin,
                          Specificity specificity, std::uint64_t& source_order,
                          std::uint32_t layer = kUnlayeredLayer, bool keep_typed = true);
    void clear();

    // The sheet-local keyword/colour tables the typed declarations index (ADR-085 slice 4).
    void set_typed_tables(std::shared_ptr<const TypedTables> tables);
    [[nodiscard]] const std::shared_ptr<const TypedTables>& typed_tables() const noexcept;
    // Typed theme tokens of the sheet (ADR-085 slice 6); null for a hand-built cascade.
    void set_typed_tokens(const TypedThemeTokens* tokens) noexcept;
    [[nodiscard]] const TypedThemeTokens* typed_tokens() const noexcept;
    [[nodiscard]] const CascadeDeclaration* winner(std::string_view property) const;
    [[nodiscard]] std::vector<CascadeDeclaration> winners() const;
    [[nodiscard]] std::size_t size() const;

private:
    std::map<std::string, CascadeDeclaration> winners_;
    std::shared_ptr<const TypedTables> typed_tables_;
    const TypedThemeTokens* typed_tokens_ = nullptr;
};

// Computed-value time `var()`/`env()` resolution (stylesheet-v1 section 9, ADR-074): custom
// properties first (cycles invalid), then other properties substitute or fall back like `unset`.
// `environment` is null for no variables. `registrations` (section 10) validates and canonically
// serializes non-universal `@property` values and supplies `initial-value` as the last fallback.
void resolve_variables(ComputedStyle& style, const ComputedStyle* parent,
                       std::vector<StyleDiagnostic>* diagnostics = nullptr,
                       const StyleEnvironment* environment = nullptr,
                       const std::vector<PropertyRegistration>* registrations = nullptr,
                       const TypedThemeTokens* theme_tokens = nullptr,
                       const std::shared_ptr<const TypedTables>* tables = nullptr);

// Computed-value time resolution of `font-size` to `<n>px`: `em`/`%` relative to the parent's
// size, `rem` to the 16px root, `pt` 4/3 px. Later `em` lengths read the resolved size (issue
// #608). A value it does not understand (a keyword) is left as written, as is one that needs a
// viewport or a container and has no `context`. With a `context`, viewport units, `cq*` units and
// math functions over them resolve too (`context->font_size` is ignored: the parent's size is
// used), and a `cq*` length with no container takes the parent's size, as `unset` does. The
// answer names the contexts the size was read from.
LengthDependencies resolve_font_size(ComputedStyle& style, const ComputedStyle* parent,
                                     const LengthContext* context = nullptr);

// `registrations` also decide inheritance: a registered `inherits: false` property is not
// inherited; universal and `inherits: true` registrations keep normal inheritance.
ComputedStyle compute_style(const ComputedStyle* parent, const CascadeTable& cascade,
                            std::vector<StyleDiagnostic>* diagnostics = nullptr,
                            const StyleEnvironment* environment = nullptr,
                            const std::vector<PropertyRegistration>* registrations = nullptr);

} // namespace tessera::ui::style
