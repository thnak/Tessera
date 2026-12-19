// SPDX-License-Identifier: MIT

#include "accent_signal.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "values/computed_value_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string>
#include <utility>

namespace tessera::ui::style {
namespace {

// The engine-provided direction and accent signals (see compute_style); documented in
// stylesheet-v1.
constexpr std::string_view kDirectionSign = "--tessera-dir-sign";
constexpr std::string_view kAccentSignal = "--tessera-accent-color";

int origin_rank(Origin origin, bool important) {
    if (important) {
        switch (origin) {
        case Origin::UserAgent:
            return 5;
        case Origin::User:
            return 4;
        case Origin::Theme:
            return 3;
        case Origin::Inline:
            return 2;
        case Origin::Author:
            return 1;
        }
    } else {
        switch (origin) {
        case Origin::Inline:
            return 5;
        case Origin::Author:
            return 4;
        case Origin::Theme:
            return 3;
        case Origin::User:
            return 2;
        case Origin::UserAgent:
            return 1;
        }
    }
    return 0;
}

bool is_keyword(std::string_view value, std::string_view keyword) {
    if (value.size() != keyword.size()) {
        return false;
    }
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(value[i])) !=
            std::tolower(static_cast<unsigned char>(keyword[i]))) {
            return false;
        }
    }
    return true;
}

bool is_unset_keyword(std::string_view value) {
    return is_keyword(value, "unset") || is_keyword(value, "revert") ||
           is_keyword(value, "revert-layer");
}

thread_local std::uint64_t g_inherit_size_uses = 0;

// Copies the parent's effective value for `property` into `style`, carrying its typed delta entry
// when the parent has one (ADR-085 slice 2). Returns false when the parent has no value for it.
bool inherit_from(ComputedStyle& style, const ComputedStyle& parent, std::string_view property,
                  const TypedTables* destination_tables) {
    const StyleValue inherited = parent.find(property);
    if (inherited == nullptr) {
        return false;
    }
    const std::string normalized = normalize_property(property);
    const PropertyId id = property_id(normalized);
    if (id != PropertyId::Count) {
        if (const auto typed = parent.find_typed(id); typed) {
            style.set_typed(id, rebase_typed_value(*typed, parent.typed_tables_ptr().get(),
                                                   destination_tables));
            return true;
        }
    }
    style.set_normalized(normalized, std::string(*inherited));
    return true;
}

void apply_keyword(ComputedStyle& style, std::string_view property, std::string_view value,
                   const ComputedStyle* parent, const ComputedValue& typed,
                   const TypedTables* destination_tables) {
    if (is_keyword(value, "inherit")) {
        if (property == "width" || property == "height") {
            ++g_inherit_size_uses;
        }
        if (parent != nullptr && inherit_from(style, *parent, property, destination_tables)) {
            return;
        }
        style.erase(property);
        return;
    }
    if (is_keyword(value, "initial")) {
        style.erase(property);
        return;
    }
    if (is_unset_keyword(value)) {
        if (is_inherited_property(property) && parent != nullptr &&
            inherit_from(style, *parent, property, destination_tables)) {
            return;
        }
        style.erase(property);
        return;
    }
    if (typed.tag != ValueTag::None) {
        if (const PropertyId id = property_id(property); id != PropertyId::Count) {
            style.set_typed(id, typed);
            return;
        }
    }
    style.set(std::string(property), std::string(value));
}

} // namespace

std::uint64_t inherit_size_uses() noexcept {
    return g_inherit_size_uses;
}

CascadeKey cascade_key(const CascadeDeclaration& declaration) {
    return CascadeKey{declaration.origin, declaration.important, declaration.specificity,
                      declaration.source_order, declaration.layer};
}

bool cascades_over(const CascadeKey& candidate, const CascadeKey& current) {
    if (candidate.important != current.important) {
        return candidate.important;
    }
    const int candidate_rank = origin_rank(candidate.origin, candidate.important);
    const int current_rank = origin_rank(current.origin, current.important);
    if (candidate_rank != current_rank) {
        return candidate_rank > current_rank;
    }

    if (candidate.layer != current.layer) {
        if (candidate.important) {
            if (candidate.layer == kUnlayeredLayer) {
                return false;
            }
            if (current.layer == kUnlayeredLayer) {
                return true;
            }
            return candidate.layer < current.layer;
        }
        if (candidate.layer == kUnlayeredLayer) {
            return true;
        }
        if (current.layer == kUnlayeredLayer) {
            return false;
        }
        return candidate.layer > current.layer;
    }

    if (candidate.specificity != current.specificity) {
        return candidate.specificity > current.specificity;
    }
    return candidate.source_order > current.source_order;
}

bool cascades_over(const CascadeDeclaration& candidate, const CascadeDeclaration& current) {
    return cascades_over(cascade_key(candidate), cascade_key(current));
}

std::string normalize_property(std::string_view property) {
    if (property.size() >= 2 && property[0] == '-' && property[1] == '-') {
        return std::string(property);
    }
    std::string result(property);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

void CascadeTable::set_typed_tables(std::shared_ptr<const TypedTables> tables) {
    typed_tables_ = std::move(tables);
}

const std::shared_ptr<const TypedTables>& CascadeTable::typed_tables() const noexcept {
    return typed_tables_;
}

void CascadeTable::set_typed_tokens(const TypedThemeTokens* tokens) noexcept {
    typed_tokens_ = tokens;
}

const TypedThemeTokens* CascadeTable::typed_tokens() const noexcept {
    return typed_tokens_;
}

std::size_t CascadeTable::size() const {
    return winners_.size();
}

void CascadeTable::add(CascadeDeclaration declaration) {
    const std::string property = normalize_property(declaration.property);
    declaration.property = property;
    const auto found = winners_.find(property);
    if (found == winners_.end() || cascades_over(declaration, found->second)) {
        winners_[property] = std::move(declaration);
    }
}

void CascadeTable::add_declarations(const std::vector<Declaration>& declarations, Origin origin,
                                    Specificity specificity, std::uint64_t& source_order,
                                    std::uint32_t layer, bool keep_typed) {
    for (const Declaration& declaration : declarations) {
        add(CascadeDeclaration{declaration.property, declaration.value, declaration.important,
                               origin, specificity, source_order, layer,
                               keep_typed ? declaration.typed : ComputedValue{}});
        ++source_order;
    }
}

void CascadeTable::clear() {
    winners_.clear();
}

const CascadeDeclaration* CascadeTable::winner(std::string_view property) const {
    const std::string normalized = normalize_property(property);
    const auto found = winners_.find(normalized);
    return found == winners_.end() ? nullptr : &found->second;
}

std::vector<CascadeDeclaration> CascadeTable::winners() const {
    std::vector<CascadeDeclaration> result;
    result.reserve(winners_.size());
    for (const auto& [property, declaration] : winners_) {
        (void)property;
        result.push_back(declaration);
    }
    return result;
}

ComputedStyle compute_style(const ComputedStyle* parent, const CascadeTable& cascade,
                            std::vector<StyleDiagnostic>* diagnostics,
                            const StyleEnvironment* environment,
                            const std::vector<PropertyRegistration>* registrations) {
    ComputedStyle style;
    // Keep the keyword/colour tables with the typed delta before computed-value resolution
    // (ADR-085 slice 4): the colour-function pass reads the element's typed `color`. A bare cascade
    // over an inherited typed parent keeps the parent's tables, so an inherited colour still
    // resolves.
    const std::shared_ptr<const TypedTables>& tables =
        cascade.typed_tables() != nullptr
            ? cascade.typed_tables()
            : (parent != nullptr ? parent->typed_tables_ptr()
                                 : std::shared_ptr<const TypedTables>{});
    if (parent != nullptr) {
        // The parent's delta is enough: an inherited property the parent left at its default is
        // not in its delta, and the child, computed against the same defaults, starts at that same
        // default - copying it into the child's delta only grew every node's style by the dozen
        // inherited names. Walking the merged effective view instead (about 100 entries, a string
        // compare per entry to merge and again to classify) was a quarter of a cold style pass. A
        // parent with no defaults attached holds everything itself, so its delta is its whole
        // style.
        for (const auto& [property, value] : parent->raw_delta()) {
            if (!is_inherited_property(property)) {
                continue;
            }
            style.set_normalized(property, value);
        }
        const TypedTables* parent_tables = parent->typed_tables_ptr().get();
        for (const ComputedValue& value : parent->typed_delta()) {
            const std::string_view property = property_name(value.id);
            if (!is_inherited_property(property)) {
                continue;
            }
            style.set_typed(value.id, rebase_typed_value(value, parent_tables, tables.get()));
        }
        // Custom properties always inherit, and a theme declares a hundred of them on the root:
        // share the parent's block instead of copying every entry into every node.
        style.adopt_custom_properties(*parent);
    }

    for (const CascadeDeclaration& declaration : cascade.winners()) {
        apply_keyword(style, declaration.property, declaration.value, parent, declaration.typed,
                      tables.get());
    }
    // `inherits: false` is a per-registration override of the custom-property default. The child
    // adopted the parent's block above; a property this element did not declare (not in the
    // cascade, which already includes inline-origin declarations) must not see the parent's value.
    // A plain `erase` on an absent name is one binary search and touches neither allocation nor
    // sharing, so a sheet whose registrations the node inherited unchanged pays almost nothing.
    if (registrations != nullptr && !registrations->empty()) {
        for (std::size_t i = registrations->size(); i-- > 0;) {
            const PropertyRegistration& registration = (*registrations)[i];
            if (registration.universal || registration.inherits) {
                continue;
            }
            // A later registration of the same name is the effective one; this entry is dead.
            const bool superseded = std::any_of(
                registrations->begin() + static_cast<std::ptrdiff_t>(i) + 1, registrations->end(),
                [&](const PropertyRegistration& later) { return later.name == registration.name; });
            if (!superseded && cascade.winner(registration.name) == nullptr) {
                style.erase(registration.name);
            }
        }
    }
    // The engine's direction signal: `--tessera-dir-sign` is -1 where the computed `direction` is
    // rtl and absent otherwise, so a stylesheet can mirror by `var(--tessera-dir-sign,1)` without a
    // direction selector. It is a custom property, hence inherited, and recomputed per node so an
    // ltr island inside an rtl root drops it again. Set only for rtl to cost ltr styles nothing.
    {
        const std::string_view direction = style.typed_keyword(PropertyId::Direction);
        const bool rtl = direction == "rtl";
        const auto sign = style.find(kDirectionSign);
        if (rtl) {
            if (sign == nullptr || *sign != "-1") {
                style.set(std::string(kDirectionSign), "-1");
            }
        } else if (sign != nullptr) {
            style.erase(kDirectionSign);
        }
    }
    // The engine's accent signal: `--tessera-accent-color` carries the computed `accent-color`
    // where it names a colour (a resolved `currentColor` included) and is absent for `auto`, so a
    // widget part's `var(--tessera-accent-color, var(--accent))` keeps the theme default. It is a
    // custom property, hence inherited, and recomputed per node so an `auto` island drops an
    // inherited signal. Set before `var()` resolution so the node's own declarations see it too.
    {
        const std::optional<std::string> accent = accent_signal(style);
        const auto held = style.find(kAccentSignal);
        if (accent) {
            if (held == nullptr || *held != *accent) {
                style.set(std::string(kAccentSignal), *accent);
            }
        } else if (held != nullptr) {
            style.erase(kAccentSignal);
        }
    }
    if (tables != nullptr && !style.typed_delta().empty()) {
        style.attach_typed_tables(tables);
    }
    // var() is resolved at computed-value time (stylesheet-v1 section 9), after inheritance and
    // the cascade so custom properties from both are visible to every dependent declaration.
    resolve_variables(style, parent, diagnostics, environment, registrations,
                      cascade.typed_tokens(), &tables);
    resolve_font_size(style, parent);
    return style;
}

} // namespace tessera::ui::style
