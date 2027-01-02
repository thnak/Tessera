// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/matched_style_memo.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/style_interner.hpp"
#include "tessera/ui/style/query/container_query.hpp"
#include "tessera/ui/style/query/media_query.hpp"
#include "tessera/ui/style/query/style_environment.hpp"
#include "tessera/ui/style/selector/selector_match.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"
#include "tessera/ui/style/syntax/keyframes.hpp"
#include "tessera/ui/style/syntax/parser.hpp"
#include "tessera/ui/style/text/font_feature_values.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style {

class CompiledStyleSheet;

struct CompiledRule {
    std::vector<Declaration> declarations;
    std::uint64_t source_order = 0;
    std::uint32_t layer = kUnlayeredLayer;
    // True when any selector of the rule has a `::part()` subject: an outer sheet may still style a
    // boundary's named parts from outside even when global rules are isolated (ADR-141 section 3).
    bool part_crossing = false;
    // Enclosing `@container` queries, all of which must hold (nesting is a conjunction).
    std::vector<ContainerQuery> containers;
    // Enclosing `@scope` regions, outermost first (issue #622). All of them must hold: the node
    // must be inside every one of them. Empty for an unscoped rule.
    std::vector<ScopeRegion> scopes;
    // Rule came from a `@starting-style` block (issue #1313): it joins the starting style cascade
    // only, never the after-change style.
    bool starting_style = false;
    // Cascade origin of this rule. A single-source sheet has one origin for all its rules; a
    // combination carries the origin of the sheet each rule came from.
    Origin origin = Origin::Author;
    // The selector list as text, and the byte offset of the rule in its sheet: the provenance the
    // designer's `style.info` reports (designer-protocol-v1 section 9.1). A rule resolved from a
    // blob has no authored text, so `selector` is printed back from the parsed list and `offset` is
    // 0 - a build artifact has no source file to point into
    // (docs/specs/compiled-stylesheet-v1.md section 5).
    std::string selector;
    std::size_t offset = 0;
    // The sheet `offset` is an offset into, borrowed from the `StylesheetSource` the rule came from
    // (empty for a single-sheet compile, which names no path). It is a view, so the source's path
    // must outlive this sheet - `AppHost` and the preview both keep their prepared sheets.
    std::string_view source_path;
    // The parsed selectors of a rule that names a `::view-transition*` pseudo-element, null for
    // every other rule. The compositor matches these each frame and must not parse there.
    std::shared_ptr<const SelectorList> transition_selectors;
};

// One input of an ordered multi-sheet cascade (ADR-048 decisions 5-6;
// docs/specs/compiled-stylesheet-v1.md section 10). `path` only names the sheet in diagnostics.
// `library` marks first-party library CSS: every rule of that sheet lands in `@layer tessera-ui`
// (its named layers nested under it, `@layer base` -> `tessera-ui.base`), so unlayered app CSS wins
// regardless of specificity. The cascade keeps working unchanged for single-sheet callers, which
// never set it.
// One attached sheet as seen from a node (ADR-141 section 2-3): `outer` marks a sheet attached
// outside the node's isolation boundary, so only its `::part()` and theme rules cross; `host` is
// the boundary root view when the sheet is itself attached as a boundary (for `:host` /
// `::slotted`).
struct AttachedSheet {
    const CompiledStyleSheet* sheet = nullptr;
    const StyleNode* host = nullptr;
    bool outer = false;
};

struct StylesheetSource {
    std::string_view path;
    const PreparedStyleSheet* prepared = nullptr;
    Origin origin = Origin::Author;
    bool library = false;
};

class CompiledStyleSheet {
public:
    explicit CompiledStyleSheet(StyleSheet sheet, Origin origin = Origin::Author,
                                PropertyRegistry registry = PropertyRegistry{},
                                MediaContext media = MediaContext{});
    // Resolve stage (ADR-048): evaluates `@media` against `media` and builds the cascade
    // structures from an already prepared sheet, without tokenizing or parsing.
    explicit CompiledStyleSheet(const PreparedStyleSheet& prepared, Origin origin = Origin::Author,
                                PropertyRegistry registry = PropertyRegistry{},
                                MediaContext media = MediaContext{});
    // Ordered combination (ADR-048 decisions 5-6; docs/specs/compiled-stylesheet-v1.md section 10):
    // resolves every source in one cascade. Rules are concatenated with a global, monotonically
    // increasing `source_order` in source order, so for an equal
    // origin/importance/layer/specificity key the later sheet wins (the web import-graph rule).
    // Layer names are remapped into one global table (`@layer base` in two sheets is one layer),
    // keyframes keep the first definition of a name, and container queries and diagnostics
    // concatenate in source order. Library sources are combined before app sources so `@layer
    // tessera-ui` (and its nested layers) always sorts below every app layer; within each group the
    // given order is kept.
    explicit CompiledStyleSheet(std::span<const StylesheetSource> sheets,
                                PropertyRegistry registry = PropertyRegistry{},
                                MediaContext media = MediaContext{});

    // Appends one prepared sheet to this cascade with a single global source order. Registration
    // uses the compiled overload below; both keep the cascade in one place.
    void append_sheet(const PreparedStyleSheet& prepared, Origin origin = Origin::Author,
                      bool library = false);
    // Appends one already resolved sheet: its rules continue this sheet's source order, its layer
    // names merge into this sheet's layer table, and a repeated keyframes name is dropped (the
    // first definition wins). Used by `AppHost` to rebuild a cascade from its constructor sheet
    // plus the app's embedded sheets.
    void append_sheet(const CompiledStyleSheet& sheet, bool library = false);

    // `containers` resolves `@container` rules; with null, rules inside `@container` never apply.
    void add_to_cascade(const StyleNode& node, CascadeTable& cascade,
                        const ContainerSizeSource* containers = nullptr) const;
    // One rule that matched `node`, with the specificity it matched at. The provenance
    // `add_to_cascade` uses and drops, exposed for the designer's `style.info`
    // (designer-protocol-v1 section 9.1): which rules applied, in what order, at what weight.
    //
    // **Why this is a member and not a preview-side walk.** "Which rules apply to this node" is the
    // container-query filter plus the selector index; a second copy of that filter in the preview
    // would be a second definition of the cascade, and the first time the two disagreed the
    // inspector would name a rule that did not style the node. `add_to_cascade` is written in terms
    // of this, so there is one implementation. The one declaration it adds beyond the matched
    // rules is the component-host `display: contents` default (ADR-136), which is not a rule and
    // so is absent here; `style.info` reports it as a user-agent declaration.
    struct MatchedRule {
        const CompiledRule* rule = nullptr;
        Specificity specificity;
    };
    [[nodiscard]] std::vector<MatchedRule>
    matched_rules(const StyleNode& node, const ContainerSizeSource* containers = nullptr,
                  std::string_view pseudo_element = {}) const;
    // The style of `node`'s `::<element>` pseudo-element (stylesheet-v1 section 6.2; today only
    // `selection`): the rules whose subject is that pseudo-element, cascaded over `element_style`
    // (the node's own computed style, which the pseudo-element inherits from). Null when no rule
    // matches. `contains` tells which properties a rule declared, as opposed to inherited.
    [[nodiscard]] std::optional<ComputedStyle>
    compute_pseudo_element(const StyleNode& node, std::string_view element,
                           const ComputedStyle& element_style,
                           const ContainerSizeSource* containers = nullptr) const;
    [[nodiscard]] CascadeTable cascade(const StyleNode& node,
                                       const ContainerSizeSource* containers = nullptr) const;
    // `inline_customs` are the node's own inline custom-property declarations (the `style={{ "--w":
    // w }}` of ADR-113): they join the cascade as inline-origin declarations before `var()` is
    // resolved, so a stylesheet rule on the same node reads them (`width: var(--w)`). Null or empty
    // is the common case and takes the memoised path; a node that has any is computed fresh,
    // because the memo key is the matched rules and the parent only.
    [[nodiscard]] ComputedStyle
    compute(const StyleNode& node, const ComputedStyle* parent,
            const ContainerSizeSource* containers = nullptr,
            const std::vector<Declaration>* inline_customs = nullptr) const;
    // `compute` with attached sheets (ADR-141 section 2): the sheets whose attachment root is the
    // node or one of its ancestors, outermost first. Their rules join the cascade after this
    // sheet's own, in that order, so at equal origin, layer and specificity an attached sheet
    // beats a global one and a nearer attachment beats a farther one (scope proximity) with no
    // extra cascade key. Attached layers merge into this sheet's by name; an unknown name sorts
    // after every global layer. Not memoised: the memo is keyed by this sheet's rules alone, so
    // only the nodes under an attachment root take this path.
    [[nodiscard]] ComputedStyle
    compute_attached(const StyleNode& node, const ComputedStyle* parent,
                     const ContainerSizeSource* containers,
                     const std::vector<Declaration>* inline_customs,
                     std::span<const CompiledStyleSheet* const> attached) const;
    // Boundary-aware form of `compute_attached` (ADR-141 section 3): global rules stop at a node
    // inside a boundary except theme-origin declarations and `::part()` selectors, and outer
    // attached sheets are filtered the same way. `AttachedSheet::host` supplies the host context
    // for `:host` / `::slotted()`.
    [[nodiscard]] ComputedStyle compute_attached(const StyleNode& node, const ComputedStyle* parent,
                                                 const ContainerSizeSource* containers,
                                                 const std::vector<Declaration>* inline_customs,
                                                 std::span<const AttachedSheet> attached) const;
    // The element's starting style (CSS Transitions Level 2, issue #1313): the after-change style
    // computed with matching `@starting-style` rules applied in addition. It inherits from `parent`
    // (the parent's after-change style) and is never memoised: only a node entering the rendered
    // tree asks for it.
    [[nodiscard]] ComputedStyle
    compute_starting(const StyleNode& node, const ComputedStyle* parent,
                     const ContainerSizeSource* containers = nullptr,
                     const std::vector<Declaration>* inline_customs = nullptr) const;
    // `compute_starting` with attached sheets (ADR-141 section 2).
    [[nodiscard]] ComputedStyle
    compute_attached_starting(const StyleNode& node, const ComputedStyle* parent,
                              const ContainerSizeSource* containers,
                              const std::vector<Declaration>* inline_customs,
                              std::span<const AttachedSheet> attached) const;
    // Every `@container` query of the sheet, in source order, for the container-query tracker.
    [[nodiscard]] const std::vector<ContainerQuery>& container_queries() const {
        return container_queries_;
    }
    // True when any rule sits inside an `@container` block.
    [[nodiscard]] bool has_container_queries() const {
        return has_container_queries_;
    }
    // True when any declaration (including a keyframe's) uses a container-query length unit. Such
    // a sheet needs the container-query settle loop even with no `@container` rule: the unit
    // resolves against the published container size, and a container resize must re-lay-out the
    // descendants that use it.
    [[nodiscard]] bool has_container_units() const {
        return has_container_units_;
    }
    // True when any rule declares a counter longhand or `content`. Only such a sheet needs the
    // counter snapshot walk (issue #1005, docs/design/counters.md); a sheet without them pays
    // nothing for the feature.
    [[nodiscard]] bool has_counter_features() const {
        return has_counter_features_;
    }
    // True when any rule came from an `@starting-style` block (issue #1313). Only such a sheet can
    // make a starting style differ from the after-change style.
    [[nodiscard]] bool has_starting_style() const noexcept {
        return has_starting_style_;
    }
    // True when no selector reads a sibling, `:has()` or a structural pseudo-class, so a restyle of
    // one subtree cannot change a node outside it.
    [[nodiscard]] bool subtree_local() const {
        return subtree_local_;
    }

    [[nodiscard]] const std::vector<CompiledRule>& rules() const {
        return rules_;
    }
    [[nodiscard]] const SelectorIndex& index() const {
        return index_;
    }
    [[nodiscard]] const std::vector<StyleDiagnostic>& diagnostics() const {
        return diagnostics_;
    }
    [[nodiscard]] const PropertyRegistry& registry() const {
        return registry_;
    }
    // The keyword and colour tables this sheet's typed declaration values index (ADR-085 slice 3).
    // One table per compiled sheet: combining sheets remaps their typed values into it.
    [[nodiscard]] const TypedTables& typed_tables() const noexcept {
        return *typed_tables_;
    }
    // Shared view of the same table, for a computed style that receives typed inline declarations
    // after the cascade (ADR-085 slice 6).
    [[nodiscard]] std::shared_ptr<const TypedTables> typed_tables_ptr() const noexcept {
        return typed_tables_;
    }
    // The typed theme tokens of this cascade's sheets (ADR-085 slice 6); payload indices refer to
    // `typed_tables()`. Empty for a sheet without typed theme tokens.
    [[nodiscard]] const TypedThemeTokens& typed_theme_tokens() const noexcept {
        return typed_tokens_;
    }
    // Valid `@property` registrations contributed by this sheet's sources, in source order. A
    // later registration of the same name wins. Typed computed values, the registered
    // `initial-value` fallback and `inherits: false` are applied by `compute` and by the inline
    // resolution pass, which shares this list.
    [[nodiscard]] const std::vector<PropertyRegistration>& property_registrations() const {
        return property_registrations_;
    }
    [[nodiscard]] const MediaContext& media() const {
        return media_;
    }
    // The values `env()` reads (ADR-074). Null, the default, is an environment with no variables:
    // every `env()` takes its fallback. Shared and immutable, so a host swaps the whole snapshot
    // and a copy of the sheet keeps the one it was compiled with. Setting it does not re-resolve
    // anything: computed styles pick it up the next time they are computed, so the host marks
    // `Dirty::Style` when `PreparedStyleSheet::environment_answer_can_change` says it must.
    void set_environment(std::shared_ptr<const StyleEnvironment> environment) {
        environment_ = std::move(environment);
        memo_.clear(); // a remembered result was computed against the old snapshot
    }
    [[nodiscard]] const StyleEnvironment* environment() const {
        return environment_.get();
    }
    [[nodiscard]] const std::vector<KeyframeBlock>& keyframes() const {
        return keyframes_;
    }
    // The `@font-feature-values` alias table (issue #1031), with the blocks of non-matching
    // `@media` queries already dropped. A named `font-variant-alternates` argument resolves against
    // it through the family the element computes.
    [[nodiscard]] const FontFeatureValuesTable& font_feature_values() const {
        return font_feature_values_;
    }
    [[nodiscard]] const std::map<std::string, std::uint32_t>& layer_order() const {
        return layer_order_;
    }
    // The sheet's origin. A combination reports the last source's origin; the authoritative origin
    // of a rule is `CompiledRule::origin`, which `add_to_cascade` uses.
    [[nodiscard]] Origin origin() const {
        return origin_;
    }

    // What `compute` did since the last call, then reset: how many nodes ran the selector match,
    // and how many of those found their (parent style, matched rules) pair in the memo. The host
    // adds them to the perf counters once per restyle pass, so the hot path pays two integer
    // increments, not an atomic (ADR-088 slice 0).
    struct ComputeStats {
        std::uint64_t matches = 0;
        std::uint64_t memo_hits = 0;
    };
    [[nodiscard]] ComputeStats take_compute_stats() const noexcept {
        const ComputeStats taken = compute_stats_;
        compute_stats_ = ComputeStats{};
        return taken;
    }

private:
    // Resolves `prepared` straight into this cascade, continuing its layer table, typed tables and
    // source order. `appending` drops a keyframes name this sheet already has.
    void resolve(const PreparedStyleSheet& prepared, Origin origin, bool library, bool appending);
    // Every rule that matches `node` under the given host context; when `outer_only` is true the
    // sheet is outside the node's isolation boundary, so only theme-origin declarations and
    // `::part()` rules cross (ADR-141 section 3). The list is this sheet's scratch: the next match
    // on the same sheet overwrites it.
    [[nodiscard]] const std::vector<MatchedRule>&
    matched_rules_scoped(const StyleNode& node, const ContainerSizeSource* containers,
                         std::string_view pseudo_element, const StyleNode* host, bool outer_only,
                         bool include_starting) const;
    // Shared body of `compute_attached` and `compute_attached_starting`; `include_starting` adds
    // the `@starting-style` rules (issue #1313).
    [[nodiscard]] ComputedStyle
    compute_attached_impl(const StyleNode& node, const ComputedStyle* parent,
                          const ContainerSizeSource* containers,
                          const std::vector<Declaration>* inline_customs,
                          std::span<const AttachedSheet> attached, bool include_starting) const;
    // The component-host `display: contents` default (issue #1237, ADR-136): a user-agent-origin
    // declaration fed into `cascade` for a host node, below every author declaration.
    void add_host_display(const StyleNode& node, CascadeTable& cascade) const;
    // Global slot of `name` (optionally namespaced by `prefix`), assigned on first use.
    [[nodiscard]] std::uint32_t layer_slot(std::string_view name, std::string_view prefix);

    Origin origin_ = Origin::Author;
    PropertyRegistry registry_;
    // Shared with every computed style whose typed delta indexes it (ADR-085 slice 4); append_sheet
    // copies the table before extending it, so styles keep the immutable table they were built on.
    std::shared_ptr<TypedTables> typed_tables_;
    // Typed theme tokens collected from the theme-origin sheets of this cascade; keys are token
    // names, values carry canonical text and a typed value indexing `typed_tables_`.
    TypedThemeTokens typed_tokens_;
    MediaContext media_;
    std::shared_ptr<const StyleEnvironment> environment_;
    // The sheet's `@property` rules; empty for a sheet that has none, which is the common case.
    std::vector<PropertyRegistration> property_registrations_;
    std::vector<CompiledRule> rules_;
    SelectorIndex index_;
    // Reused by `matched_rules` so a per-node match does not allocate (security review finding P3).
    // `mutable` because matching is a read of the sheet; the buffer is scratch, not state.
    mutable std::vector<SelectorMatch> match_scratch_;
    mutable std::vector<MatchedRule> matched_scratch_;
    std::vector<KeyframeBlock> keyframes_;
    FontFeatureValuesTable font_feature_values_;
    std::vector<StyleDiagnostic> diagnostics_;
    std::map<std::string, std::uint32_t> layer_order_;
    std::vector<ContainerQuery> container_queries_;
    bool has_container_queries_ = false;
    bool has_container_units_ = false;
    bool has_counter_features_ = false;
    bool has_starting_style_ = false;
    bool subtree_local_ = true;
    // Next free global layer slot and source order, so an appended sheet continues the cascade.
    std::uint32_t next_layer_ = 0;
    std::uint64_t next_source_order_ = 0;
    // Shares the storage of equal computed styles (`compute`); a copy of the sheet shares the
    // table, which is sound because sharing is decided by content, not by sheet.
    std::shared_ptr<StyleInterner> interner_ = std::make_shared<StyleInterner>();
    // What `compute` last produced per (parent style, matched rules). Per sheet, not shared: it
    // keys on this sheet's rule indices. `mutable` like `match_scratch_`: computing is a read of
    // the sheet.
    mutable MatchedStyleMemo memo_;
    mutable std::vector<MatchedStyleMemo::Item> memo_items_;
    mutable ComputeStats compute_stats_;
};

CompiledStyleSheet compile_stylesheet(std::string_view source, Origin origin = Origin::Author,
                                      PropertyRegistry registry = PropertyRegistry{},
                                      MediaContext media = MediaContext{});

} // namespace tessera::ui::style
