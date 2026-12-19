// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/cache_line.hpp"
#include "tessera/ui/style/core/property_id.hpp"
#include "tessera/ui/style/core/style_value.hpp"
#include "tessera/ui/style/core/typed_theme_tokens.hpp"
#include "tessera/ui/style/core/typed_value.hpp"
#include "tessera/ui/style/core/value_fwd.hpp"
#include "tessera/ui/style/properties/style_defaults.hpp"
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

std::string normalize_property(std::string_view property);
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

class ComputedStyle {
public:
    void set(std::string property, std::string value);
    // Stores a typed value (ADR-085 slice 2). Sets `value.id` to `property`; `ValueTag::None` is a
    // raw set. The readable text is derived on demand (slice 7e), never stored beside it.
    void set_typed(PropertyId property, ComputedValue value);
    // Makes room for `count` more entries in this style's own delta. A style that shares its
    // storage is cloned at exactly `size() + count` capacity, so a writer that knows how many
    // entries it is about to add pays for one allocation of the right size instead of a clone
    // followed by a doubling that leaves as many empty slots as the delta had entries.
    void reserve_for_set(std::size_t count);
    void erase(std::string_view property);
    // Removes every one of `properties` this style holds itself, sweeping each delta once instead
    // of an `erase` (a vector erase in the middle) per property. A batch that matches nothing
    // leaves the shared storage untouched, exactly as single `erase` calls would. The removals all
    // happen together, after any `set` the caller has already made; a name in both is not a
    // supported mix.
    void erase_all(std::vector<std::string> properties);
    // The effective value: this style's entry else the registry default, valid while a holder
    // lives.
    [[nodiscard]] StyleValue find(std::string_view property) const;
    // The same read by a registered property's id (ADR-085): no name normalisation and, for a style
    // computed against the registry's defaults, the default is one array read instead of a hash of
    // the name. Same answer as `find(property_name(id))`.
    [[nodiscard]] StyleValue find(PropertyId property) const;
    // The typed delta entry for `property`, or nullopt when the entry is raw/unsettled or absent.
    // The entries are sorted by `PropertyId`: one binary search, no name normalisation.
    [[nodiscard]] std::optional<ComputedValue> find_typed(PropertyId property) const;
    // The typed entries this style holds itself, sorted by `PropertyId` (ADR-085 slice 2).
    [[nodiscard]] std::span<const ComputedValue> typed_delta() const noexcept;
    // Raw text delta for untyped holes/open lists; the typed delta's text is derived on demand.
    [[nodiscard]] const std::vector<std::pair<std::string, std::string>>& raw_delta() const;
    // Typed readers for migrated consumers (ADR-085 slice 4); raw/unsettled values stay null/empty.
    [[nodiscard]] std::optional<ColorRgba> typed_color(PropertyId property) const noexcept;
    [[nodiscard]] std::string_view typed_keyword(PropertyId property) const noexcept;
    // Effective typed value: delta entry, else the registry's typed initial (non-table kinds).
    [[nodiscard]] std::optional<ComputedValue> effective_typed(PropertyId property) const noexcept;
    // Parsed aggregate when the typed delta/initial carries a Ref (ADR-085 slice 5); else null.
    [[nodiscard]] const AggregateValue* aggregate(PropertyId property) const noexcept;
    // Aggregate table text for a Ref/InlineRef entry, without the derived view (ADR-085 slice 7e).
    [[nodiscard]] std::optional<std::string_view>
    aggregate_text(PropertyId property) const noexcept;
    // Keyword text (typed or raw/default), read without the derived text delta (ADR-085 slice 7e).
    [[nodiscard]] StyleValue keyword_or_raw(PropertyId property) const noexcept;
    // Canonical CSS text of one property's effective value, without building the full text delta.
    [[nodiscard]] std::string value_text(PropertyId property) const;
    // Keeps the typed tables alive with the storage; inherited entries carry parent tables.
    void attach_typed_tables(std::shared_ptr<const TypedTables> tables);
    // Per-paint typed overlay (ADR-085 slice 7): held in derived, read first, never inherited.
    void apply_paint_overlay(std::shared_ptr<const SampledPaintValues> values);
    [[nodiscard]] const SampledPaintValues* paint_overlay() const noexcept;
    [[nodiscard]] const std::shared_ptr<const TypedTables>& typed_tables_ptr() const noexcept;
    [[nodiscard]] bool contains(std::string_view property) const;
    // The entries this style holds *itself*, sorted by property name (byte order): a delta over the
    // registry's initial values, not the ~100-entry effective style (issue #735, slice F). A copy
    // is one allocation instead of one per property, and a lookup is a binary search with no key
    // materialised (issue #711).
    using Entries = std::vector<std::pair<std::string, std::string>>;
    // One (name, value) pair of the effective style. Views, not copies: the name points into the
    // delta or the shared defaults table, both of which outlive the view.
    using Entry = std::pair<std::string_view, std::string_view>;
    // The effective style: this style's delta merged with the defaults, sorted by name - the
    // iteration order `properties()` always gave. A view: reading the ~100-entry effective style
    // allocates nothing and touches only the delta plus the defaults table (issue #735, slice F).
    class Properties {
    public:
        class const_iterator {
        public:
            [[nodiscard]] const Entry& operator*() const noexcept {
                return current_;
            }
            [[nodiscard]] const Entry* operator->() const noexcept {
                return &current_;
            }
            const_iterator& operator++();
            [[nodiscard]] bool operator==(const const_iterator& other) const noexcept {
                return done_ == other.done_ && di_ == other.di_ && si_ == other.si_;
            }
            [[nodiscard]] bool operator!=(const const_iterator& other) const noexcept {
                return !(*this == other);
            }

        private:
            friend class Properties;
            const_iterator(const Entries* delta, const Entries* custom,
                           const StyleDefaults* defaults, std::size_t di, std::uint16_t si)
                : delta_(delta),
                  custom_(custom),
                  defaults_(defaults),
                  di_(di),
                  si_(si) {
                advance();
            }
            // Merges the two sorted ranges: the delta wins on a name it holds, and a default with
            // no initial value (absent until declared) is skipped.
            void advance();
            // `di_` walks the custom block first and then the delta as one sequence: every custom
            // name (`--x`) sorts before every other name, so the two are already in name order.
            const Entries* delta_ = nullptr;
            const Entries* custom_ = nullptr;
            const StyleDefaults* defaults_ = nullptr;
            std::size_t di_ = 0;
            std::uint16_t si_ = 0;
            Entry current_{};
            bool done_ = true;
        };
        Properties(const Entries* delta, const Entries* custom, const StyleDefaults* defaults)
            : delta_(delta),
              custom_(custom),
              defaults_(defaults) {}

        [[nodiscard]] const_iterator begin() const {
            return const_iterator(delta_, custom_, defaults_, 0, 0);
        }
        [[nodiscard]] const_iterator end() const {
            // The exhausted position `advance` normalises to, so every exhausted iterator compares
            // equal to this one.
            return const_iterator(delta_, custom_, defaults_,
                                  (delta_ != nullptr ? delta_->size() : 0) +
                                      (custom_ != nullptr ? custom_->size() : 0),
                                  defaults_ != nullptr
                                      ? static_cast<std::uint16_t>(defaults_->size())
                                      : std::uint16_t{0});
        }
        [[nodiscard]] bool empty() const {
            return begin() == end();
        }
        [[nodiscard]] std::size_t size() const;
        [[nodiscard]] bool operator==(const Properties& other) const;

    private:
        const Entries* delta_ = nullptr;
        const Entries* custom_ = nullptr;
        const StyleDefaults* defaults_ = nullptr;
    };
    [[nodiscard]] Properties properties() const {
        return Properties(&text_delta(), &custom_entries(),
                          properties_ != nullptr ? properties_->defaults.get() : nullptr);
    }
    // The derived text delta this style holds itself, without the defaults or custom properties:
    // sorted by name, with typed entries projected back to CSS text on demand (slice 7e).
    [[nodiscard]] const Entries& delta() const {
        return text_delta();
    }
    // The custom properties (`--name`) this style carries, sorted by name. They are held apart
    // from the ordinary delta because a theme declares a hundred of them on the root and every
    // descendant inherits all of them: a child starts from its parent's block by sharing it
    // (`adopt_custom_properties`), and only a node that declares or overrides one pays for a copy.
    [[nodiscard]] const Entries& custom_delta() const {
        return custom_entries();
    }
    // Starts this style's custom properties as the very block `from` holds: no entry is copied. A
    // later write to a custom property clones the block first, so `from` never sees it. Call it on
    // a style that has no custom properties of its own yet.
    void adopt_custom_properties(const ComputedStyle& from);
    // True when both styles hold the same block (or none), so nothing in either differs.
    [[nodiscard]] bool shares_custom_properties(const ComputedStyle& other) const noexcept {
        return custom_block() == other.custom_block();
    }
    // Whether the block's `var()` references were substituted. `resolve_variables` marks the block
    // when it finishes with it and a write drops the mark, so a block inherited from an ancestor is
    // not scanned and re-resolved by every descendant.
    [[nodiscard]] bool custom_properties_resolved() const noexcept;
    void mark_custom_properties_resolved() const noexcept;
    // The registry's initial values this style is a delta over. A style with none (a bare
    // `ComputedStyle`, as `compute_style` returns) holds every entry itself, which is what the
    // cascade tests pin. Attaching is idempotent and drops the cached digest, because the effective
    // style changed.
    void attach_defaults(std::shared_ptr<const StyleDefaults> defaults);
    // The table this style is a delta over, or nullptr for a bare style. The pointer stays valid as
    // long as this style (or any copy sharing its entries) lives.
    [[nodiscard]] const StyleDefaults* defaults() const noexcept;
    // Two styles that share their entries are equal without comparing them (`equals` takes that
    // shortcut first). `identity` keeps the entries alive, so a holder can recognise the same
    // style without the address being reused.
    [[nodiscard]] bool same_entries(const ComputedStyle& other) const noexcept;
    // Equality of the EFFECTIVE style: over the same defaults, equal when the raw and typed
    // deltas (and custom block) are equal; different defaults fall back to the full comparison.
    [[nodiscard]] bool equals(const ComputedStyle& other) const {
        if (same_entries(other)) {
            return true;
        }
        const StyleDefaults* mine = properties_ != nullptr ? properties_->defaults.get() : nullptr;
        const StyleDefaults* theirs =
            other.properties_ != nullptr ? other.properties_->defaults.get() : nullptr;
        if (mine == theirs) {
            return entries() == other.entries() && same_typed_entries(other) &&
                   custom_entries_equal(other);
        }
        return properties() == other.properties() && same_typed_entries(other);
    }
    [[nodiscard]] std::shared_ptr<const void> identity() const {
        return properties_;
    }
    // `identity() == held` without the reference-count round trip a returned shared_ptr costs; the
    // memo walks compare once per node, so it adds up over a large tree.
    [[nodiscard]] bool has_identity(const std::shared_ptr<const void>& held) const noexcept {
        return properties_ == held;
    }
    // One cached 64-bit digest of the effective style (the layout signature); it lives with the
    // shared entries, so every copy of an unchanged style computes it once across frames; a
    // mutation drops it. Zero means "not computed" (a digest of zero is stored as one). Values
    // derived from this style alone, built on first read (the paint pass's lengths and colours, the
    // text style). One slot per kind lives with the shared entries, so every copy and every
    // interned node parses once; a mutation, or attaching other defaults, drops them.
    // `build(style)` must depend on the style's effective content only. The reference stays valid
    // while this style is neither mutated nor destroyed: use it within the call that asked.
    enum class DerivedSlot : std::uint8_t {
        TextDelta,
        TextStyle,
        Paint,
        Interaction,
        Transitions,
        BoxShadows,
        TextShadows,
        Animations,
        Grid,
        Count
    };
    template<class T, class Build>
    [[nodiscard]] const T& derived(DerivedSlot slot, Build&& build) const {
        if (properties_ == nullptr) {
            static const T kEmpty = build(*this); // a style with no storage is empty: one value
            return kEmpty;
        }
        if (const void* hit = derived_get(slot)) {
            return *static_cast<const T*>(hit);
        }
        T* made = new T(build(*this));
        return *static_cast<const T*>(
            derived_publish(slot, made, [](void* value) { delete static_cast<T*>(value); }));
    }
    // The derived value itself (const_cast away), for the paint pass's one deferred verdict
    // (`ParsedPaintStyle::has_mask_image` through the layer cache). Null when the slot was
    // never built or the style has no storage; the caller decides.
    [[nodiscard]] const void* derived_value(DerivedSlot slot) const noexcept {
        return derived_get(slot);
    }

    [[nodiscard]] std::uint64_t cached_digest() const noexcept;
    void cache_digest(std::uint64_t digest) const;

    // Adds every `defaults` entry whose name this style does not already hold. `defaults` must be
    // sorted by name; one merge pass instead of a lookup and an insert per entry.
    void merge_missing(const Entries& defaults);
    // The same two operations for a caller that already holds a *normalized* name (lower case, the
    // form `normalize_property` produces). The registry's own longhand names are normalized by
    // construction, so the initial-value pass can skip the per-lookup `std::string` that
    // `normalize_property` would otherwise build (security review finding P1). A name that is not
    // normalized is simply not found, so this is only for names the registry owns.
    [[nodiscard]] StyleValue find_normalized(std::string_view normalized) const;
    [[nodiscard]] bool contains_normalized(std::string_view normalized) const;
    void set_normalized(std::string_view normalized, std::string value);

private:
    // The delta itself, for the operations that maintain it. `properties()` is the effective view.
    [[nodiscard]] const Entries& entries() const {
        return properties_ != nullptr ? properties_->raw : empty_entries();
    }
    [[nodiscard]] const Entries& text_delta() const;
    [[nodiscard]] Entries::const_iterator lower_bound(std::string_view normalized) const;
    [[nodiscard]] static const Entries& empty_entries();
    [[nodiscard]] static bool is_custom_name(std::string_view normalized) noexcept {
        return normalized.size() >= 2 && normalized[0] == '-' && normalized[1] == '-';
    }
    // Copy-on-write: copying a style shares the entries (the layout input, the diff baseline and
    // every reader's copy used to deep-copy ~100 strings each, issue #711), and the first mutation
    // of a shared style clones them. A pointer `find` returned stays valid while any holder lives.
    [[nodiscard]] Entries& mutable_entries();

    friend class StyleInterner;

    struct Storage;
    // The custom properties, shared between a style and every descendant that declares none of its
    // own. Immutable while shared (`use_count() > 1`); a writer clones it first.
    struct CustomBlock {
        Entries entries;
        // Content hash for the interner, so two blocks cloned from the same parent with the same
        // override still intern to one style. Zero means "not computed".
        mutable std::atomic<std::uint64_t> hash{0};
        // Set once `resolve_variables` has substituted every `var()` in the block.
        mutable std::atomic<bool> resolved{false};
        CustomBlock() = default;
        explicit CustomBlock(const Entries& values)
            : entries(values) {}
        CustomBlock(const CustomBlock&) = delete;
        CustomBlock& operator=(const CustomBlock&) = delete;
    };
    [[nodiscard]] const CustomBlock* custom_block() const noexcept {
        return properties_ != nullptr ? properties_->custom.get() : nullptr;
    }
    [[nodiscard]] const Entries& custom_entries() const {
        const CustomBlock* block = custom_block();
        return block != nullptr ? block->entries : empty_entries();
    }
    [[nodiscard]] bool custom_entries_equal(const ComputedStyle& other) const;
    [[nodiscard]] bool same_typed_entries(const ComputedStyle& other) const noexcept;
    [[nodiscard]] const std::vector<ComputedValue>& typed_entries() const;
    void invalidate_derived() const noexcept;
    void write_raw(std::string_view normalized, std::string value);
    void write_typed(PropertyId property, ComputedValue value);
    // Copy-on-write, like `mutable_entries`, for the custom block: makes the storage and the block
    // unique to this style and drops the cached digest, the block's hash and its resolved mark.
    [[nodiscard]] Entries& mutable_custom();
    [[nodiscard]] static std::shared_ptr<Storage> clone_storage(const Storage& from,
                                                                std::size_t extra);

    struct Derived;
    [[nodiscard]] const void* derived_get(DerivedSlot slot) const noexcept;
    // Stores `value` unless another thread got there first; returns the stored one and frees the
    // loser with `release`.
    const void* derived_publish(DerivedSlot slot, void* value, void (*release)(void*)) const;
    struct Storage {
        // Raw text entries: registered longhands with no typed form, sorted by name.
        Entries raw;
        // The typed delta: registered longhands whose value parsed to a scalar, sorted by
        // `PropertyId`. Raw/unsettled values have a text entry only (ADR-085 slice 2).
        std::vector<ComputedValue> typed;
        // The custom properties; null when the style has none. Shared with the parent's style.
        std::shared_ptr<CustomBlock> custom;
        // The initial values this delta is over. Shared, immutable and never reset by a mutation:
        // only the entries change.
        std::shared_ptr<const StyleDefaults> defaults;
        // The typed tables the typed delta indexes (shared, immutable; ADR-085 slice 4).
        std::shared_ptr<const TypedTables> typed_tables;
        // The digest and derived values share one lazily allocated block, so a style nobody asks
        // about costs one pointer (per-style budget `computed_style_one_property_bytes`).
        mutable std::atomic<Derived*> derived{nullptr};

        Storage() = default;
        ~Storage();
        Storage(const Storage&) = delete;
        Storage& operator=(const Storage&) = delete;
        explicit Storage(Entries values)
            : raw(std::move(values)) {}
    };
    std::shared_ptr<Storage> properties_;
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
// #608). A value it does not understand (a keyword, `calc()`) is left as written.
void resolve_font_size(ComputedStyle& style, const ComputedStyle* parent);

// `registrations` also decide inheritance: a registered `inherits: false` property is not
// inherited; universal and `inherits: true` registrations keep normal inheritance.
ComputedStyle compute_style(const ComputedStyle* parent, const CascadeTable& cascade,
                            std::vector<StyleDiagnostic>* diagnostics = nullptr,
                            const StyleEnvironment* environment = nullptr,
                            const std::vector<PropertyRegistration>* registrations = nullptr);

TESSERA_CACHE_LINE_GROUP(ComputedStyle);

} // namespace tessera::ui::style
