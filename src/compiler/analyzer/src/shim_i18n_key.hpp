// SPDX-License-Identifier: MIT

// Key helpers of the i18n shim (docs/specs/store-i18n-shims-v1.md section 4.3, ADR-106): the flat
// catalog id of a namespaced key, the literal-union keys of a typed prop, the default-value text
// and the nearest-key hint. Kept apart from shim_i18n.cpp so each file stays one responsibility.
#pragma once

#include "tessera/compiler/jsx/module_ast.hpp"

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::jsx::shim {

// The most alternatives one typed key expands into. The expansion is a conditional chain, whose
// height is bounded by Limits::max_nesting_depth, so the cap keeps it well under that.
inline constexpr std::size_t kMaxKeyUnion = 64;

// `key` as written (`save` or `common:save`) in a component whose default namespace is
// `default_ns` (empty: none), with `ns_option` the `{ ns }` option of the call (empty: none). The
// result is the flat catalog id: `common.save`, or `save` with no namespace. Nullopt, with `error`
// set, for an empty key or namespace or a second `:`.
[[nodiscard]] std::optional<std::string> catalog_id(std::string_view key,
                                                    std::string_view default_ns,
                                                    std::string_view ns_option, std::string& error);

// The string literals a key expression ranges over when it names a prop of `component` whose type
// is a union of string literals (an alias of one, a single literal): `labelKey` of a destructured
// parameter or `props.labelKey`. Nullopt when the expression is not such a prop.
[[nodiscard]] std::optional<std::vector<std::string>>
union_keys(const Module& module, const ModuleItem& component, const Expr& key);

// What a non-literal key ranges over: `keys[i]` is the key when `subject` equals `selectors[i]`.
// For a typed prop `subject` is the key expression itself; for a template key it is the one hole
// and `keys` are the template with each literal spliced in. A `const` name or local of a string
// literal is one key with no selector (`typed` false).
struct KeyChoice {
    std::vector<std::string> keys;
    std::vector<std::string> selectors;
    const Expr* subject = nullptr;
    bool typed = false;
};

// Literal-union props (`union_keys`), template literals with one such hole
// (`t(\`status.${status}\`)`), and `const` names or locals holding a string literal.
[[nodiscard]] std::optional<KeyChoice> key_choice(const Module& module, const ModuleItem& component,
                                                  const Expr& key);

// `text` with its `{{name}}` placeholders as the string literal itself (no placeholder) or a
// template literal over the matching properties of `values` (null: none). Null, with `error` set,
// when a placeholder names no value.
[[nodiscard]] ExprPtr default_text(std::string_view text, const Expr* values, const Span& span,
                                   std::string& error);

// The (up to three) catalog keys closest to `key`, nearest first, ties in key order.
[[nodiscard]] std::string nearest_keys(const std::set<std::string>& catalog, std::string_view key);

} // namespace tessera::compiler::jsx::shim
