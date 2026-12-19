// SPDX-License-Identifier: MIT

#include "color/color_functions.hpp"
#include "deferred_shorthand.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/typed_semantics.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/computed/layout_digest.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/query/style_environment.hpp"
#include "var/custom_property_typed.hpp"
#include "var/substitution.hpp"
#include "var/var_scan.hpp"
#include "var/var_theme_token.hpp"
#include "var_color.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {

namespace {

using detail::canonical_registered_value;
using detail::collect_references;
using detail::contains_var_function;
using detail::find_comma;
using detail::find_property_registration;
using detail::is_color_property_name;
using detail::is_custom_property_name;
using detail::is_env_function;
using detail::is_var_function;
using detail::kMaxVarDepth;
using detail::match_paren;
using detail::normalize_env_name;
using detail::single_var_reference;
using detail::skip_string;
using detail::trim;

struct CustomProperties {
    std::map<std::string, std::string> raw;
    // The custom block of a style whose own block is already resolved (inherited unchanged): looked
    // up by name instead of being copied into `raw`, which would copy a hundred entries per node.
    const ComputedStyle::Entries* settled = nullptr;
    std::map<std::string, std::optional<std::string>> resolved;
    std::set<std::string> invalid;
    std::vector<std::string> stack;
    std::map<std::string, std::uint8_t> visit; // 0 = unvisited, 1 = on stack, 2 = done
    const StyleEnvironment* environment = nullptr;
    // The sheet's `@property` registrations, or null: a typed value is validated and canonically
    // serialized here, and its `initial-value` is the last-resort `var()` fallback.
    const std::vector<PropertyRegistration>* registrations = nullptr;
    // Custom properties whose own value did not match their registered syntax (as opposed to a
    // value that failed because a `var()` inside it did), for the diagnostic message.
    std::set<std::string> typed_invalid;
    // How many continuous `env()` variables (`is_continuous_environment_name`) substitution has
    // referenced, so a caller can tell whether a value it just resolved depends on one. A custom
    // property that did is remembered, because the property that uses it decides where it may go.
    int continuous_references = 0;
    std::set<std::string> continuous_custom;
};

void detect_cycle(CustomProperties& state, const std::string& name, int depth = 0) {
    if (depth > kMaxVarDepth) {
        // Too deep to be a real dependency graph: mark it invalid rather than recursing further.
        state.invalid.insert(name);
        return;
    }
    std::uint8_t& mark = state.visit[name];
    if (mark == 2) {
        return;
    }
    if (mark == 1) {
        // Back edge: every custom property from `name` to the stack top depends on itself.
        const auto first = std::find(state.stack.begin(), state.stack.end(), name);
        for (auto it = first; it != state.stack.end(); ++it) {
            state.invalid.insert(*it);
        }
        return;
    }
    mark = 1;
    state.stack.push_back(name);
    std::vector<std::string> references;
    collect_references(state.raw.at(name), references);
    for (const std::string& reference : references) {
        if (state.raw.count(reference) != 0) {
            detect_cycle(state, reference, depth + 1);
        }
    }
    state.stack.pop_back();
    mark = 2;
}

std::optional<std::string> resolve_custom(CustomProperties& state, const std::string& name,
                                          int depth);

const std::string* find_raw(const CustomProperties& state, const std::string& name) {
    if (const auto own = state.raw.find(name); own != state.raw.end()) {
        return &own->second;
    }
    if (state.settled != nullptr) {
        const auto at = std::lower_bound(
            state.settled->begin(), state.settled->end(), name,
            [](const auto& entry, const std::string& key) { return entry.first < key; });
        if (at != state.settled->end() && at->first == name) {
            return &at->second;
        }
    }
    return nullptr;
}

// The registered `initial-value`, the last-resort fallback for `var(--x)` with no value and no
// inline fallback. A universal registration's initial value is a literal token stream; a typed one
// is in canonical form, exactly like a computed value, because it was validated when registered.
std::optional<std::string> registered_initial_value(const CustomProperties& state,
                                                    std::string_view name) {
    const PropertyRegistration* registration =
        find_property_registration(state.registrations, name);
    if (registration == nullptr || !registration->has_initial_value) {
        return std::nullopt;
    }
    return canonical_registered_value(*registration, registration->initial_value);
}

std::optional<std::string> substitute(CustomProperties& state, std::string_view value, int depth) {
    if (depth > kMaxVarDepth) {
        return std::nullopt;
    }
    std::string out;
    out.reserve(value.size());
    for (std::size_t i = 0; i < value.size();) {
        if (value[i] == '"' || value[i] == '\'') {
            const std::size_t end = skip_string(value, i);
            out.append(value.substr(i, end - i));
            i = end;
            continue;
        }
        const bool is_env = is_env_function(value, i);
        if (!is_var_function(value, i) && !is_env) {
            out.push_back(value[i]);
            ++i;
            continue;
        }
        const std::size_t close = match_paren(value, i + 3);
        if (close == std::string_view::npos) {
            return std::nullopt;
        }
        const std::string_view inner = value.substr(i + 4, close - i - 4);
        const std::size_t comma = find_comma(inner);
        std::optional<std::string> replacement;
        if (is_env) {
            // A variable the host does not define, or an unknown name, "does not exist": the
            // fallback applies, and without one the declaration is invalid at computed-value time.
            const std::string name = normalize_env_name(inner.substr(0, comma));
            // Counted on reference, not on presence: whether a layout property is valid must not
            // depend on whether this device has a hinge sensor.
            if (is_continuous_environment_name(name)) {
                ++state.continuous_references;
            }
            if (state.environment != nullptr && !name.empty()) {
                if (const std::string* found = state.environment->find(name)) {
                    replacement = *found;
                }
            }
            if (!replacement && comma != std::string_view::npos) {
                // The padding around a fallback is not part of it: `rotate(env(x, 5deg))`, not
                // `rotate( 5deg)`.
                replacement = substitute(state, inner.substr(comma + 1), depth + 1);
                if (replacement) {
                    replacement = trim(*replacement);
                }
            }
        } else if (const std::string name = trim(inner.substr(0, comma));
                   is_custom_property_name(name)) {
            replacement = resolve_custom(state, name, depth + 1);
            if (!replacement && comma != std::string_view::npos) {
                replacement = substitute(state, inner.substr(comma + 1), depth + 1);
            } else if (!replacement) {
                // No inline fallback: a registered property's initial value stands in for the
                // guaranteed-invalid value it computes to when unset or mismatched.
                replacement = registered_initial_value(state, name);
            }
        }
        if (!replacement) {
            return std::nullopt; // missing reference with no usable fallback
        }
        out.append(*replacement);
        i = close + 1;
    }
    return out;
}

std::optional<std::string> resolve_custom(CustomProperties& state, const std::string& name,
                                          int depth) {
    if (depth > kMaxVarDepth) {
        return std::nullopt;
    }
    if (state.invalid.count(name) != 0) {
        return std::nullopt;
    }
    const auto cached = state.resolved.find(name);
    if (cached != state.resolved.end()) {
        if (state.continuous_custom.count(name) != 0) {
            ++state.continuous_references;
        }
        return cached->second;
    }
    const std::string* raw = find_raw(state, name);
    if (raw == nullptr) {
        return std::nullopt;
    }
    // Cycle members were rejected above, so a self-insert here cannot recurse; the entry still
    // guards against a malformed stream that slips past the dependency walk.
    state.resolved[name] = std::nullopt;
    // The depth is carried through, not restarted: a long acyclic chain is bounded by the same
    // budget as a nested fallback.
    const int references_before = state.continuous_references;
    std::optional<std::string> value = substitute(state, *raw, depth);
    if (state.continuous_references != references_before) {
        state.continuous_custom.insert(name);
    }
    if (value) {
        // A substituted value is a token stream; store it in the canonical trimmed form so a
        // consumer never sees the padding around a fallback (or the whole property would be
        // stored as " 2px" instead of "2px").
        *value = trim(*value);
        // A typed registration owns the computed form: a value that does not match its syntax is
        // the guaranteed-invalid value (nullopt here), and a matching one is canonically
        // serialized. A universal registration stays an untyped stream, byte for byte.
        if (const PropertyRegistration* registration =
                find_property_registration(state.registrations, name);
            registration != nullptr && !registration->universal) {
            value = canonical_registered_value(*registration, *value);
            if (!value) {
                state.typed_invalid.insert(name);
            }
        }
    }
    state.resolved[name] = value;
    return value;
}

} // namespace

void resolve_variables(ComputedStyle& style, const ComputedStyle* parent,
                       std::vector<StyleDiagnostic>* diagnostics,
                       const StyleEnvironment* environment,
                       const std::vector<PropertyRegistration>* registrations,
                       const TypedThemeTokens* theme_tokens,
                       const std::shared_ptr<const TypedTables>* tables) {
    // The delta, not the effective style: a registry default is a literal CSS initial value, so it
    // can never hold a `var()` reference and re-resolving it would be wasted work (issue #735).
    const auto& properties = style.raw_delta();
    // A custom block that was already resolved (the parent's, inherited unchanged) holds no `var()`
    // and needs no update, so it is neither scanned nor copied: only the ordinary delta is read.
    const bool custom_settled = style.custom_properties_resolved();
    const ComputedStyle::Entries& custom = style.custom_delta();
    if (properties.empty() && style.typed_delta().empty() && (custom.empty() || custom_settled)) {
        return;
    }

    // `light-dark()` and `color-mix()` are computed-value-time functions like `var()`: they read
    // the element's own `color-scheme` (inherited, so a nested dark region resolves its own
    // colours) and may appear inside a larger value. Resolve them after `var()` below, because a
    // custom property may hold the function, and before the initial-value pass, so a malformed call
    // drops the declaration exactly as an unresolvable `var()` does.
    const ColorContext color_context = detail::color_context_for(style, parent);

    // Style resolution runs for every dirty node, and almost no value references a custom property.
    // Scan first so the common case allocates nothing.
    bool has_custom_reference = false;
    bool has_property_reference = false;
    for (const auto& [property, value] : properties) {
        if (contains_var_function(value)) {
            has_property_reference = true;
            break;
        }
    }
    if (!custom_settled) {
        for (const auto& [property, value] : custom) {
            if (contains_var_function(value)) {
                has_custom_reference = true;
                break;
            }
        }
    }
    // A registered custom property needs this pass even without a single `var()`: its value must be
    // validated against the registered syntax and stored in canonical form.
    bool has_registered_value = false;
    if (!custom_settled && !has_custom_reference && registrations != nullptr &&
        !registrations->empty()) {
        for (const auto& [property, value] : custom) {
            (void)value;
            if (find_property_registration(registrations, property) != nullptr) {
                has_registered_value = true;
                break;
            }
        }
    }
    if (!has_custom_reference && !has_property_reference && !has_registered_value) {
        // No `var()` anywhere, but a colour function may still be present: resolve it and stop.
        detail::resolve_color_functions(style, parent, color_context, diagnostics);
        style.mark_custom_properties_resolved();
        return;
    }
    CustomProperties state;
    state.environment = environment;
    state.registrations = registrations;
    if (custom_settled) {
        state.settled = &custom;
    } else {
        for (const auto& [property, value] : custom) {
            state.raw.emplace(property, value);
        }
    }

    if (!state.raw.empty()) {
        for (const auto& [name, value] : state.raw) {
            (void)value;
            detect_cycle(state, name);
        }
        for (const auto& [name, value] : state.raw) {
            (void)value;
            resolve_custom(state, name, 0);
        }
        if (diagnostics != nullptr) {
            for (const auto& [name, value] : state.raw) {
                (void)value;
                if (state.invalid.count(name) != 0) {
                    diagnostics->push_back(
                        StyleDiagnostic{StyleDiagnosticKind::VarCycle, 0, name,
                                        "custom property takes part in a var() dependency cycle"});
                }
            }
        }
    }

    struct Update {
        std::string property;
        std::optional<std::string> value;
        // A typed value with its resolved text, when the declaration read a typed theme token
        // (ADR-085 slice 6); then `value` always holds the text to store beside it.
        std::optional<ComputedValue> typed;
    };
    std::vector<Update> updates;
    bool applied_typed = false;

    if (!custom_settled) {
        for (const auto& [property, value] : custom) {
            if (state.invalid.count(property) != 0) {
                // Cycle members get one VarCycle diagnostic each; they are invalid, not unset.
                updates.push_back(Update{property, std::nullopt, std::nullopt});
                continue;
            }
            const auto resolved = state.resolved.find(property);
            if (resolved == state.resolved.end() || !resolved->second) {
                if (diagnostics != nullptr) {
                    const bool typed_mismatch = state.typed_invalid.count(property) != 0;
                    diagnostics->push_back(StyleDiagnostic{
                        StyleDiagnosticKind::UnresolvedVar, 0, property,
                        typed_mismatch
                            ? "custom property value does not match its @property syntax"
                            : "custom property references a var() with no value and no usable "
                              "fallback"});
                }
                updates.push_back(Update{property, std::nullopt, std::nullopt});
            } else if (*resolved->second != value) {
                updates.push_back(Update{property, *resolved->second, std::nullopt});
            }
        }
    }

    detail::DeferredResolution deferred;
    for (const auto& [property, value] : properties) {
        if (!contains_var_function(value)) {
            continue;
        }
        bool reported = false;
        const int references_before = state.continuous_references;
        std::optional<std::string> resolved;
        bool reads_continuous = false;
        if (detail::is_deferred_value(value)) {
            // A shorthand deferred until its custom properties are known (issue #1880).
            reported = true; // the resolution reports a failure once per shorthand
            auto outcome =
                deferred.longhand(value, property, diagnostics, [&](std::string_view text) {
                    const int before = state.continuous_references;
                    std::optional<std::string> substituted = substitute(state, text, 0);
                    return detail::SubstitutedText{std::move(substituted),
                                                   state.continuous_references != before};
                });
            resolved = std::move(outcome.value);
            reads_continuous = outcome.continuous;
        } else {
            resolved = substitute(state, value, 0);
            reads_continuous = state.continuous_references != references_before;
        }
        if (reads_continuous && is_layout_property(property)) {
            // A hinge angle must never be a layout input (ADR-074 section 4): the declaration is
            // invalid at computed-value time, which is `unset`.
            resolved = std::nullopt;
            reported = true;
            if (diagnostics != nullptr) {
                diagnostics->push_back(StyleDiagnostic{
                    StyleDiagnosticKind::UnresolvedVar, 0, property,
                    "a continuous env() variable (--tessera-hinge-angle) may feed only a "
                    "paint-only property, not a layout property"});
            }
        }
        if (resolved) {
            *resolved = trim(*resolved);
            if (resolved->empty()) {
                // An empty token stream is invalid at computed-value time like an unresolved ref.
                resolved = std::nullopt;
            }
        }
        if (!resolved) {
            if (diagnostics != nullptr && !reported) {
                diagnostics->push_back(
                    StyleDiagnostic{StyleDiagnosticKind::UnresolvedVar, 0, property,
                                    "var() or env() reference has no usable value"});
            }
            // Invalid at computed-value time behaves like unset: inherit, else drop to initial.
            if (is_inherited_property(property) && parent != nullptr) {
                const PropertyId inherited_id = property_id(property);
                if (inherited_id != PropertyId::Count) {
                    if (const auto inherited_typed = parent->find_typed(inherited_id);
                        inherited_typed) {
                        const TypedTables* dest = tables != nullptr && *tables != nullptr
                                                      ? tables->get()
                                                      : style.typed_tables_ptr().get();
                        updates.push_back(
                            Update{property, std::nullopt,
                                   rebase_typed_value(*inherited_typed,
                                                      parent->typed_tables_ptr().get(), dest)});
                        continue;
                    }
                }
                if (const auto inherited = parent->find(property); inherited != nullptr) {
                    updates.push_back(Update{property, std::string(*inherited), std::nullopt});
                    continue;
                }
            }
            updates.push_back(Update{property, std::nullopt, std::nullopt});
            continue;
        }
        std::optional<ComputedValue> typed;
        if (theme_tokens != nullptr) {
            if (const std::optional<std::string> reference = single_var_reference(value);
                reference) {
                const auto token = theme_tokens->find(*reference);
                if (token != theme_tokens->end() && trim(token->second.text) == *resolved) {
                    const PropertyId id = property_id(property);
                    if (id != PropertyId::Count && (token->second.typed.tag != ValueTag::Color ||
                                                    is_color_property_name(property))) {
                        ComputedValue value_typed = token->second.typed;
                        value_typed.id = id;
                        typed = value_typed;
                    }
                }
            }
        }
        if (*resolved != value || typed) {
            updates.push_back(Update{property, std::move(resolved), typed});
        }
    }

    // Apply every new value first, then remove every absent property in one sweep: a per-property
    // `erase` is a vector erase in the middle, quadratic for a theme with thousands of invalid
    // custom properties. A name occurs at most once across `updates` (a property lives in either
    // the ordinary or the custom delta, and each is walked once), so the set/erase order cannot
    // matter; doing the sets first also leaves the queued removals pointing at the final storage.
    std::vector<std::string> removals;
    for (Update& update : updates) {
        if (update.typed) {
            style.set_typed(update.typed->id, *update.typed);
            applied_typed = true;
        } else if (update.value) {
            style.set(std::move(update.property), std::move(*update.value));
        } else {
            removals.push_back(std::move(update.property));
        }
    }
    style.erase_all(std::move(removals));
    if (applied_typed && tables != nullptr && *tables != nullptr) {
        style.attach_typed_tables(*tables);
    }

    detail::resolve_color_functions(style, parent, color_context, diagnostics);
    style.mark_custom_properties_resolved();
}
} // namespace tessera::ui::style
