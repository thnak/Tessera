// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/value_fwd.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/query/container_query.hpp"
#include "tessera/ui/style/query/media_query.hpp"
#include "tessera/ui/style/query/style_environment.hpp"
#include "tessera/ui/style/selector/selector.hpp"
#include "tessera/ui/style/stylesheet/keyframes.hpp"
#include "tessera/ui/style/syntax/css_import.hpp"
#include "tessera/ui/style/syntax/parser.hpp"
#include "tessera/ui/style/text/font_feature_values.hpp"
#include "tessera/ui/style/var/property_registration.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style {

// The media-independent stage of stylesheet compilation (ADR-048 decision 2). Prepare parses
// selectors, expands shorthands, parses at-rule blocks, evaluates `@supports` and fixes layer and
// source order, but never evaluates `@media`: every item carries the media queries that enclose it
// and `CompiledStyleSheet` resolves them against a `MediaContext`. The blob format of
// docs/specs/compiled-stylesheet-v1.md serializes exactly this structure.
enum class PreparedItemKind : std::uint8_t {
    Rule,
    Layer,
    Container,
    Keyframes,
};

// One `@scope (<start>) [to (<end>)]` block a rule sits inside (issue #622). A rule applies only
// when the node is inside the scope: some ancestor (or the node itself) matches `start`, and no
// ancestor between that one and the node matches `end`. An empty `end` runs to the end of the tree.
// The scope is a filter on top of the rule's own selector, not a replacement for it.
struct ScopeRegion {
    SelectorList start;
    SelectorList end;
    bool has_end = false;
};

// One entry in source order. Only the fields of `kind` are meaningful.
struct PreparedItem {
    PreparedItemKind kind = PreparedItemKind::Rule;
    // Enclosing `@media` queries; the item applies when all of them match.
    std::vector<MediaQueryList> media;

    // Rule
    SelectorList selectors;
    // The selector list as the author wrote it, and the byte offset of the rule in its sheet. Both
    // exist for the designer's `style.info` (designer-protocol-v1 section 9.1), which has to name
    // the rule a developer would recognise and point at it in their file.
    //
    // **Why they are not in the blob** (docs/specs/compiled-stylesheet-v1.md section 5): the text
    // is reconstructible from `selectors` and the offset is meaningless in a build artifact, which
    // has no source file to point into. Carrying them would bump `format_version` and regenerate
    // every committed blob golden for a field only a design-time query reads, so a blob-loaded
    // sheet leaves `selector` empty and `offset` 0 and the resolve step prints the selector back.
    std::string selector;
    std::size_t offset = 0;
    std::vector<Declaration> declarations; // shorthands already expanded
    std::uint32_t layer = kUnlayeredLayer; // index into PreparedStyleSheet::layers
    std::vector<ContainerQuery> containers;
    // Enclosing `@scope` regions, outermost first. All of them must hold (nesting is a
    // conjunction).
    std::vector<ScopeRegion> scopes;
    // Rule came from a `@starting-style` block (issue #1313): it participates only in the starting
    // style cascade (CSS Transitions Level 2), never in the after-change style.
    bool starting_style = false;

    // Layer: every layer the at-rule names or creates, in order of first appearance.
    std::vector<std::uint32_t> layer_refs;

    // Container: the query of an `@container` block, registered for the container-query tracker.
    ContainerQuery container;

    // Keyframes
    KeyframeBlock keyframes;
};

// The sheet's typed tables behind one pointer, so this header does not include the colour and
// aggregate value types the tables hold by value. Always non-null except after a move; copying
// copies the tables, exactly as the by-value member it replaces did. The special members are in
// `typed_tables_box.cpp`, where `TypedTables` is complete.
class TypedTablesBox {
public:
    TypedTablesBox();
    ~TypedTablesBox();
    TypedTablesBox(const TypedTablesBox& other);
    TypedTablesBox(TypedTablesBox&& other) noexcept;
    TypedTablesBox& operator=(const TypedTablesBox& other);
    TypedTablesBox& operator=(TypedTablesBox&& other) noexcept;

    [[nodiscard]] TypedTables& operator*() noexcept {
        return *tables_;
    }
    [[nodiscard]] const TypedTables& operator*() const noexcept {
        return *tables_;
    }
    [[nodiscard]] TypedTables* operator->() noexcept {
        return tables_.get();
    }
    [[nodiscard]] const TypedTables* operator->() const noexcept {
        return tables_.get();
    }

private:
    std::unique_ptr<TypedTables> tables_;
};

struct PreparedStyleSheet {
    // Content hash of the inputs (FNV-1a 64 of the CSS text); 0 when prepared from a parsed tree.
    std::uint64_t source_hash = 0;
    // The keyword and colour tables this sheet's typed declaration values index (ADR-085 slice 3).
    // Sheet-local and ordered by first use while preparing; the blob carries them and a resolved
    // `CompiledStyleSheet` adopts them into one table for every combined sheet.
    TypedTablesBox typed_tables;
    // Layer names by first use; an empty name is an anonymous layer.
    std::vector<std::string> layers;
    std::vector<PreparedItem> items;
    // Valid `@property` registrations in source order (issue #1307). Not in the blob; a compiled
    // sheet consults them for typed computed values, the `initial-value` `var()` fallback and
    // `inherits: false` (stylesheet-v1 section 10).
    std::vector<PropertyRegistration> property_registrations;
    // `@font-feature-values` blocks (issue #1031) with their enclosing `@media` queries. Like the
    // `@property` registrations they are not in the blob: a blob-loaded sheet carries no alias
    // table, so a named `font-variant-alternates` argument resolves to nothing there.
    std::vector<FontFeatureValuesBlock> font_feature_values;
    // Media-independent diagnostics (unsupported properties, invalid at-rules).
    std::vector<StyleDiagnostic> diagnostics;

    // True when resolving this sheet against `before` and against `after` can produce a different
    // cascade (issue #436). A window resize asks this before it re-resolves anything, so a
    // drag-resize that crosses no breakpoint stays a layout pass.
    //
    // **Why the answer is exact rather than a breakpoint list.** A rule participates or not
    // depending on `evaluate(list, context)` for each enclosing `@media` (at-rule blocks sit in
    // `PreparedItem::media`), and that boolean is a pure function of the context. So comparing the
    // booleans is the same question as "did a breakpoint get crossed", answered without parsing a
    // length, special-casing `orientation` or guessing at `vw`/`vh`: a unit-, negation- or
    // comma-list-shaped query is handled by the same evaluation the cascade itself would run. A
    // threshold list can only ever be a superset of this answer, and a superset that is wrong in
    // the common case is exactly the "rebuild the cascade on every pixel" bug this exists to stop.
    [[nodiscard]] bool media_answer_can_change(const MediaContext& before,
                                               const MediaContext& after) const;

    // True when a variable this sheet reads through `env()` differs between `before` and `after`
    // (ADR-074 section 4). A sheet that never calls `env()` answers false for every pair, so a
    // window that moves a safe-area inset re-resolves nothing for it; one that reads only
    // `safe-area-inset-top` ignores a change to the other three. The references are read from the
    // declaration text, not stored, so a sheet loaded from a blob answers the same way.
    [[nodiscard]] bool environment_answer_can_change(const StyleEnvironment& before,
                                                     const StyleEnvironment& after) const;
};

[[nodiscard]] std::uint64_t fnv1a64(std::string_view bytes);

PreparedStyleSheet prepare_stylesheet(const StyleSheet& sheet,
                                      const PropertyRegistry& registry = PropertyRegistry{});
PreparedStyleSheet prepare_stylesheet(std::string_view source,
                                      const PropertyRegistry& registry = PropertyRegistry{});

// How a prepare call resolves `@import` (ADR-141 section 1). With no resolver an `@import` is an
// `ImportError` diagnostic, never a silent drop. `root_id` names the sheet being prepared so a
// file that imports it back is a cycle; leave it empty when the text has no file identity.
struct PrepareOptions {
    ImportResolver resolver;
    std::string root_id;
};

// Inlines every `@import` at its position, wrapped in the `layer(...)`, `supports(...)` and media
// conditions it carries, so the result is what a hand-inlined sheet would prepare to. A file
// imported twice is inlined once, at its first position. `source_hash` covers the root text and
// every inlined file. Items from an imported file keep that file's offsets.
PreparedStyleSheet prepare_stylesheet(std::string_view source, const PropertyRegistry& registry,
                                      const PrepareOptions& options);

} // namespace tessera::ui::style
