// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::ui::style;

bool g_ok = true;
constexpr std::size_t kHeaderBytes = 24;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "stylesheet_blob: " << message << "\n";
        g_ok = false;
    }
}

// Covers every prepared item kind: selectors with nesting, attributes, pseudo-classes, media,
// container, layers (named, anonymous, statement), supports, keyframes and shorthand expansion.
constexpr std::string_view kCorpus[] = {
    "button { color: red; margin: 1px 2px; }\n.a > .b:hover, #c[x=\"y\" i] { width: 10px }\n",
    "@layer base, theme;\n@layer base { .x { color: blue } }\n@layer { .y { color: green } }\n"
    ".z { color: black }\n",
    "@media (min-width: 800px) { .wide { width: 800px } @layer late { .l { color: red } } }\n"
    "@media (prefers-color-scheme: dark) { .t { color: white } }\n"
    "@layer late { .m { color: tan } }\n.t { color: black }\n",
    "@container card (min-width: 300px) { .c { padding: 4px } }\n"
    "@container (width >= 100px) and (height < 50px) { .d { gap: 2px } }\n"
    // `or` and `not` (issue #1307) carry their join through the blob.
    "@container (width < 300px) or (width >= 800px) { .e { gap: 3px } }\n"
    "@container card not (min-width: 400px) { .h { gap: 1px } }\n",
    "@supports (display: flex) { .f { display: flex } }\n"
    "@supports (not-a-property: 1) { .g { color: red } }\n"
    "@media (min-width: 10px) { @keyframes spin { from { opacity: 0 } to { opacity: 1 } } }\n"
    "@keyframes fade { 0% { opacity: 1 } 50% { opacity: .5 } 100% { opacity: 0 } }\n",
    ".n:not(.a, .b) { color: red } .p::part(label) { color: blue } .q { not-real: 1; color: red }\n"
    "@media (bogus {{ .never { color: red } }\n",
    // The highest MediaFeature enumerator (WindowBackdrop, glass-v1 section 6). The reader used to
    // bound the feature byte below it, so this sheet's blob failed to load at all (issue #274).
    "@media (window-backdrop: mica) { .w { color: red } }\n"
    "@media (window-backdrop: none) and (min-width: 100px) { .w2 { color: blue } }\n",
    // `@scope` (issue #622): the region is part of the rule, so it must survive the round trip.
    "@scope (.card) { .title { color: red } }\n"
    "@scope (.card) to (.stop) { .body { color: blue } }\n"
    "@scope (.a) { @scope (.b) { .nested { color: green } } }\n",
    // Isolation-boundary selectors (ADR-141 section 3): nested host/slotted arguments survive.
    ":host(.unit) .label { color: red } ::slotted(.item) { color: blue }\n",
    // Background layer geometry (issue #1883 slice 5): the aggregate-backed lists round-trip.
    ".g1 { background-image: linear-gradient(90deg, #000, #fff); background-size: 100% 66px; "
    "background-position: bottom; background-repeat: no-repeat, repeat; }\n",
    // `@starting-style` (issue #1313): the rule joins the starting style cascade only, and the flag
    // must survive the round trip.
    "@starting-style { .enter { opacity: 0 } } .enter { opacity: 1; transition: opacity 200ms "
    "linear }\n",
    "",
};

std::vector<std::uint8_t> blob_of(std::string_view css) {
    return serialize_stylesheet(prepare_stylesheet(css));
}

bool same_rules(const CompiledStyleSheet& lhs, const CompiledStyleSheet& rhs) {
    if (lhs.rules().size() != rhs.rules().size() ||
        lhs.keyframes().size() != rhs.keyframes().size() ||
        lhs.layer_order() != rhs.layer_order() ||
        lhs.container_queries().size() != rhs.container_queries().size() ||
        lhs.has_container_queries() != rhs.has_container_queries() ||
        lhs.has_starting_style() != rhs.has_starting_style() ||
        lhs.diagnostics().size() != rhs.diagnostics().size() ||
        lhs.index().size() != rhs.index().size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.rules().size(); ++i) {
        const CompiledRule& a = lhs.rules()[i];
        const CompiledRule& b = rhs.rules()[i];
        if (a.source_order != b.source_order || a.layer != b.layer ||
            a.part_crossing != b.part_crossing || a.starting_style != b.starting_style ||
            a.declarations.size() != b.declarations.size() ||
            a.containers.size() != b.containers.size() || a.scopes.size() != b.scopes.size()) {
            return false;
        }
        for (std::size_t s = 0; s < a.scopes.size(); ++s) {
            if (a.scopes[s].has_end != b.scopes[s].has_end ||
                a.scopes[s].start.selectors.size() != b.scopes[s].start.selectors.size() ||
                a.scopes[s].end.selectors.size() != b.scopes[s].end.selectors.size()) {
                return false;
            }
        }
        for (std::size_t d = 0; d < a.declarations.size(); ++d) {
            if (a.declarations[d].property != b.declarations[d].property ||
                a.declarations[d].value != b.declarations[d].value ||
                a.declarations[d].important != b.declarations[d].important ||
                !(a.declarations[d].typed == b.declarations[d].typed)) {
                return false;
            }
        }
    }
    return true;
}

void round_trip_matches_direct_compile() {
    const MediaContext contexts[] = {
        MediaContext{},
        MediaContext{500.0, 400.0, 96.0, ColorScheme::Dark, true},
        MediaContext{1200.0, 900.0, 192.0, ColorScheme::Dark, false},
    };
    for (const std::string_view css : kCorpus) {
        const std::vector<std::uint8_t> bytes = blob_of(css);
        const auto loaded = load_stylesheet_blob(bytes, fnv1a64(css));
        expect(loaded.has_value(), "blob loads: " + std::string(css.substr(0, 24)));
        if (!loaded) {
            continue;
        }
        expect(serialize_stylesheet(*loaded) == bytes,
               "serialize(load(blob)) is byte-identical: " + std::string(css.substr(0, 24)));
        for (const MediaContext& media : contexts) {
            const CompiledStyleSheet direct =
                compile_stylesheet(css, Origin::Author, PropertyRegistry{}, media);
            const CompiledStyleSheet from_blob(*loaded, Origin::Author, PropertyRegistry{}, media);
            expect(same_rules(direct, from_blob),
                   "blob resolve equals compile_stylesheet: " + std::string(css.substr(0, 24)));
        }
    }
}

void output_is_deterministic() {
    for (const std::string_view css : kCorpus) {
        expect(blob_of(css) == blob_of(css), "two serializations are identical");
    }
    // Byte-level regression guard for the v5 layout of a small sheet. Format 3 added the typed
    // keyword/colour tables ahead of the layers (two empty/one-entry counts here) and eight typed
    // bytes to every declaration (ADR-085 slice 3); format 4 added the aggregate table count
    // (ADR-085 slice 5); format 5 added the `starting_style` flag to every rule (issue #1313).
    const std::vector<std::uint8_t> bytes = blob_of(".a { color: red }");
    expect(bytes.size() == 176, "v5 layout size of the reference sheet is 176 bytes, got " +
                                    std::to_string(bytes.size()));
    expect(std::string_view(reinterpret_cast<const char*>(bytes.data()), 4) == "TSSB",
           "blob starts with the magic");
}

void media_is_resolved_at_load_not_baked() {
    const std::string_view css =
        "@media (min-width: 800px) { .a { color: red } } .b { color: blue }";
    const PreparedStyleSheet prepared = prepare_stylesheet(css);
    const CompiledStyleSheet narrow(prepared, Origin::Author, PropertyRegistry{},
                                    MediaContext{400.0, 300.0});
    const CompiledStyleSheet wide(prepared, Origin::Author, PropertyRegistry{},
                                  MediaContext{1000.0, 300.0});
    expect(narrow.rules().size() == 1, "narrow viewport drops the media rule");
    expect(wide.rules().size() == 2,
           "wide viewport keeps the media rule from the same prepared data");
}

void layers_in_false_media_take_no_slot() {
    const std::string_view css = "@media (min-width: 5000px) { @layer a { .x { color: red } } }\n"
                                 "@layer b { .y { color: red } }\n@layer a { .z { color: red } }\n";
    const CompiledStyleSheet sheet = compile_stylesheet(css);
    expect(sheet.layer_order().at("b") == 0 && sheet.layer_order().at("a") == 1,
           "layer order follows applicable appearances only");
}

void header_errors_are_reported() {
    const std::string_view css = ".a { color: red }";
    const std::vector<std::uint8_t> good = blob_of(css);

    auto code_of = [](const std::vector<std::uint8_t>& bytes, std::optional<std::uint64_t> hash) {
        const auto result = load_stylesheet_blob(bytes, hash);
        return result ? std::optional<BlobErrorCode>{}
                      : std::optional<BlobErrorCode>{result.error().code};
    };

    expect(!code_of(good, fnv1a64(css)).has_value(), "good blob loads");
    expect(code_of(good, fnv1a64(css) + 1) == BlobErrorCode::HashMismatch, "hash mismatch");
    expect(code_of({}, std::nullopt) == BlobErrorCode::Truncated, "empty input");

    std::vector<std::uint8_t> bad_magic = good;
    bad_magic[0] = 'X';
    expect(code_of(bad_magic, std::nullopt) == BlobErrorCode::BadMagic, "bad magic");

    std::vector<std::uint8_t> bad_format = good;
    // Any version other than the one this build writes is rejected; 1 is the pre-`@scope` layout.
    bad_format[4] = 1;
    expect(code_of(bad_format, std::nullopt) == BlobErrorCode::UnsupportedFormatVersion,
           "format version");

    std::vector<std::uint8_t> bad_schema = good;
    bad_schema[8] = 10;
    expect(code_of(bad_schema, std::nullopt) == BlobErrorCode::EngineSchemaMismatch,
           "engine schema version");

    std::vector<std::uint8_t> trailing = good;
    trailing.push_back(0);
    expect(code_of(trailing, std::nullopt) == BlobErrorCode::Truncated,
           "trailing byte vs payload size");
}

void malformed_input_never_crashes() {
    for (const std::string_view css : kCorpus) {
        const std::vector<std::uint8_t> good = blob_of(css);
        // Every strict prefix must fail cleanly.
        for (std::size_t length = 0; length < good.size(); ++length) {
            const auto result =
                load_stylesheet_blob(std::span<const std::uint8_t>(good.data(), length));
            expect(!result.has_value(), "truncated blob is rejected");
        }
        // Single-byte corruption anywhere in the payload either fails or loads a valid structure;
        // loading must never read out of bounds (checked under the sanitizers/CRT debug heap).
        for (std::size_t i = kHeaderBytes; i < good.size(); ++i) {
            for (const std::uint8_t value :
                 {std::uint8_t{0}, std::uint8_t{0xFF}, std::uint8_t{0x7F}}) {
                std::vector<std::uint8_t> mutated = good;
                mutated[i] = value;
                const auto result = load_stylesheet_blob(mutated);
                if (result) {
                    const CompiledStyleSheet sheet(*result);
                    (void)sheet.rules().size();
                }
            }
        }
    }
}

// The writer copies a diagnostic kind verbatim, so a reader bound below the enum's last enumerator
// refuses a blob the writer produced. Prepare-time diagnostics only use the first four kinds today;
// this covers every kind so a prepare pass that starts reporting a `var()` cycle or an undeclared
// part cannot silently make its blobs unloadable (issue #274).
void every_diagnostic_kind_round_trips() {
    constexpr std::uint8_t kLastKind =
        static_cast<std::uint8_t>(StyleDiagnosticKind::UndeclaredPart);
    for (std::uint8_t value = 0; value <= kLastKind; ++value) {
        const auto kind = static_cast<StyleDiagnosticKind>(value);
        PreparedStyleSheet prepared = prepare_stylesheet(".a { color: red }");
        prepared.diagnostics.push_back(StyleDiagnostic{kind, 0, "color", "synthetic diagnostic"});
        const std::vector<std::uint8_t> bytes = serialize_stylesheet(prepared);
        const auto loaded = load_stylesheet_blob(bytes);
        const std::string label = std::to_string(value);
        expect(loaded.has_value(), "blob with diagnostic kind " + label + " loads");
        if (!loaded) {
            continue;
        }
        expect(loaded->diagnostics.size() == 1 && loaded->diagnostics.front().kind == kind,
               "diagnostic kind " + label + " round-trips");
    }
}

// The provenance the designer's `style.info` reports (designer-protocol-v1 section 9.1) is NOT in
// the blob, and this is the case that says so out loud (docs/specs/compiled-stylesheet-v1.md
// section 5). A sheet prepared from source carries the authored selector text and the rule's byte
// offset; the same sheet loaded from a blob carries the selector printed back from the parsed list
// and offset 0, because a build artifact has no source file to point into. The two must agree on
// the selector, which is what makes the inspector's answer the same either way.
void provenance_survives_a_blob_as_text_only() {
    constexpr std::string_view kCss =
        ".card > .title:hover, #hero { color: red; margin: 1px 2px }\n";
    const PreparedStyleSheet prepared = prepare_stylesheet(kCss);
    const CompiledStyleSheet direct(prepared);
    expect(direct.rules().size() == 1, "the reference sheet compiles to one rule");
    if (direct.rules().empty()) {
        return;
    }
    // Prepared from source: the authored text, and the rule's offset in the sheet.
    expect(direct.rules().front().selector == ".card > .title:hover, #hero",
           "a source-prepared rule carries the authored selector text, got `" +
               direct.rules().front().selector + "`");
    expect(direct.rules().front().offset == 0, "the reference rule starts at offset 0");

    const std::vector<std::uint8_t> bytes = serialize_stylesheet(prepared);
    const auto loaded = load_stylesheet_blob(bytes);
    expect(loaded.has_value(), "the reference blob loads");
    if (!loaded) {
        return;
    }
    // The blob does not carry the text: the prepared item it loads has none.
    expect(loaded->items.size() == 1 && loaded->items.front().selector.empty(),
           "the blob does not carry the authored selector text");
    expect(loaded->items.front().offset == 0, "the blob does not carry the rule's offset");
    // Resolving it prints the selector back, so the inspector still names the rule.
    const CompiledStyleSheet from_blob(*loaded);
    expect(from_blob.rules().size() == 1, "the loaded sheet compiles to one rule");
    if (from_blob.rules().empty()) {
        return;
    }
    expect(from_blob.rules().front().selector == direct.rules().front().selector,
           "the reconstructed selector equals the authored one, got `" +
               from_blob.rules().front().selector + "`");
    expect(from_blob.rules().front().offset == 0, "a blob-loaded rule reports offset 0");
}

bool same_typed_tables(const TypedTables& lhs, const TypedTables& rhs) {
    if (lhs.keywords.size() != rhs.keywords.size() || lhs.colors.size() != rhs.colors.size() ||
        lhs.aggregates.size() != rhs.aggregates.size()) {
        return false;
    }
    for (std::uint32_t i = 0; i < lhs.keywords.size(); ++i) {
        if (lhs.keywords.text(i) != rhs.keywords.text(i)) {
            return false;
        }
    }
    for (std::uint32_t i = 0; i < lhs.colors.size(); ++i) {
        const ColorRgba& a = lhs.colors.at(i);
        const ColorRgba& b = rhs.colors.at(i);
        if (a.r != b.r || a.g != b.g || a.b != b.b || a.a != b.a) {
            return false;
        }
    }
    return lhs.aggregates.equals(rhs.aggregates);
}

// ADR-085 slice 3: prepare parses each scalar once into the sheet-local tables and stores the
// typed value on the declaration; the blob v3 carries both tables and values, and resolving the
// loaded sheet feeds them into ComputedStyle without parsing the text again.
void typed_scalars_survive_prepare_blob_and_cascade() {
    constexpr std::string_view kCss =
        ".t { color: #1e293b; width: 12px; height: 50%; opacity: 0.5; z-index: 3; "
        "transition-duration: 150ms; rotate: 45deg; display: flex; }\n"
        ".hole { width: var(--w); transform: rotate(45deg); mask-image: var(--m); }\n";
    const PreparedStyleSheet prepared = prepare_stylesheet(kCss);
    expect(prepared.items.size() == 2, "two rules prepared");
    if (prepared.items.size() != 2) {
        return;
    }
    expect(prepared.typed_tables->keywords.size() >= 1, "the keyword table is populated");
    expect(prepared.typed_tables->colors.size() >= 1, "the colour table is populated");
    expect(prepared.typed_tables->aggregates.size() >= 1, "the aggregate table is populated");

    auto declaration_of = [](const PreparedItem& item,
                             std::string_view name) -> const Declaration* {
        for (const Declaration& declaration : item.declarations) {
            if (declaration.property == name) {
                return &declaration;
            }
        }
        return nullptr;
    };
    const Declaration* color = declaration_of(prepared.items[0], "color");
    const Declaration* width = declaration_of(prepared.items[0], "width");
    const Declaration* height = declaration_of(prepared.items[0], "height");
    const Declaration* opacity = declaration_of(prepared.items[0], "opacity");
    const Declaration* z_index = declaration_of(prepared.items[0], "z-index");
    const Declaration* duration = declaration_of(prepared.items[0], "transition-duration");
    const Declaration* rotate = declaration_of(prepared.items[0], "rotate");
    const Declaration* display = declaration_of(prepared.items[0], "display");
    expect(color != nullptr && color->typed.tag == ValueTag::Color, "colour is typed at prepare");
    expect(width != nullptr && width->typed.tag == ValueTag::Length &&
               width->typed.unit == Unit::Px && width->typed.as_float() == 12.0f,
           "px length is typed at prepare");
    expect(height != nullptr && height->typed.tag == ValueTag::Percent &&
               height->typed.as_float() == 50.0f,
           "percentage is typed at prepare");
    expect(opacity != nullptr && opacity->typed.tag == ValueTag::Number &&
               opacity->typed.as_float() == 0.5f,
           "number is typed at prepare");
    expect(z_index != nullptr && z_index->typed.tag == ValueTag::Number &&
               z_index->typed.as_float() == 3.0f,
           "integer-as-number is typed at prepare");
    expect(duration != nullptr && duration->typed.tag == ValueTag::Time &&
               duration->typed.unit == Unit::Millis && duration->typed.as_float() == 150.0f,
           "time is typed at prepare");
    expect(rotate != nullptr && rotate->typed.tag == ValueTag::Ref &&
               prepared.typed_tables->aggregates.at(rotate->typed.payload).kind ==
                   AggregateKind::Rotate,
           "rotate is a typed aggregate at prepare");
    expect(display != nullptr && display->typed.tag == ValueTag::Keyword &&
               prepared.typed_tables->keywords.text(display->typed.payload) == "flex",
           "keyword is typed at prepare");
    const Declaration* hole_width = declaration_of(prepared.items[1], "width");
    const Declaration* hole_transform = declaration_of(prepared.items[1], "transform");
    const Declaration* hole_mask = declaration_of(prepared.items[1], "mask-image");
    expect(hole_width != nullptr && hole_width->typed.tag == ValueTag::None,
           "var() stays an untyped hole");
    expect(hole_mask != nullptr && hole_mask->typed.tag == ValueTag::None,
           "a var() aggregate stays an untyped hole");
    expect(hole_transform != nullptr && hole_transform->typed.tag == ValueTag::Ref &&
               prepared.typed_tables->aggregates.at(hole_transform->typed.payload).kind ==
                   AggregateKind::Transform,
           "transform is typed at prepare");

    const std::vector<std::uint8_t> bytes = serialize_stylesheet(prepared);
    const auto loaded = load_stylesheet_blob(bytes);
    expect(loaded.has_value(), "v4 typed blob loads");
    if (!loaded) {
        return;
    }
    expect(same_typed_tables(*prepared.typed_tables, *loaded->typed_tables),
           "the typed tables round-trip exactly");
    expect(loaded->items.size() == prepared.items.size(), "declarations round-trip");
    for (std::size_t i = 0; i < loaded->items.size() && i < prepared.items.size(); ++i) {
        expect(loaded->items[i].declarations.size() == prepared.items[i].declarations.size(),
               "declaration count round-trips");
        for (std::size_t d = 0;
             d < loaded->items[i].declarations.size() && d < prepared.items[i].declarations.size();
             ++d) {
            expect(loaded->items[i].declarations[d].typed ==
                       prepared.items[i].declarations[d].typed,
                   "a declaration's typed value round-trips");
        }
    }

    // Resolving and computing from the blob feeds the typed values into ComputedStyle and parses
    // nothing: the tables and the values were carried, not reparsed.
    reset_parse_counts();
    const CompiledStyleSheet sheet(*loaded);
    StyleNode node;
    node.set_tag("div");
    node.set_class_text("t");
    const ComputedStyle style = sheet.compute(node, nullptr);
    const auto typed_width = style.find_typed(PropertyId::Width);
    const auto typed_height = style.find_typed(PropertyId::Height);
    const auto typed_opacity = style.find_typed(PropertyId::Opacity);
    const auto typed_duration = style.find_typed(PropertyId::TransitionDuration);
    const auto typed_rotate = style.find_typed(PropertyId::Rotate);
    const auto typed_display = style.find_typed(PropertyId::Display);
    const auto typed_color = style.find_typed(PropertyId::Color);
    expect(typed_width && *typed_width == width->typed, "cascade stores the typed length");
    expect(typed_height && *typed_height == height->typed, "cascade stores the typed percentage");
    expect(typed_opacity && *typed_opacity == opacity->typed, "cascade stores the typed number");
    expect(typed_duration && *typed_duration == duration->typed, "cascade stores the typed time");
    expect(typed_rotate && *typed_rotate == rotate->typed, "cascade stores the typed angle");
    expect(typed_display && typed_display->tag == ValueTag::Keyword &&
               sheet.typed_tables().keywords.text(typed_display->payload) == "flex",
           "cascade stores the typed keyword");
    expect(typed_color && typed_color->tag == ValueTag::Color &&
               same_typed_tables(sheet.typed_tables(), *loaded->typed_tables),
           "cascade stores the typed colour against the compiled sheet's tables");
    // The scalar kinds are parsed at prepare only. Colour mention scanning over aggregate text
    // (`rotate(45deg)` in `.hole`) belongs to the aggregate slices; scalar-only compute is covered
    // by `typed_style_consumers`.
    expect(parse_count(ParseKind::Length) == 0 && parse_count(ParseKind::Number) == 0 &&
               parse_count(ParseKind::Time) == 0,
           (std::string("computing a typed style parses no length, number or time; got ") +
            std::to_string(parse_count(ParseKind::Length)) + "/" +
            std::to_string(parse_count(ParseKind::Number)) + "/" +
            std::to_string(parse_count(ParseKind::Time)))
               .c_str());

    // An inline literal with no typed form (an unknown unit) stays raw: its text is visible and
    // no typed entry is stored.
    std::vector<Declaration> inline_style;
    inline_style.push_back(Declaration{"height", "12wat", false, 0});
    const ComputedStyle with_inline = sheet.compute(node, nullptr, nullptr, &inline_style);
    expect(with_inline.find("height") != nullptr && *with_inline.find("height") == "12wat",
           "an unparseable inline literal keeps its text behavior");
    expect(!with_inline.find_typed(PropertyId::Height).has_value(),
           "an unparseable inline literal stays untyped");

    // Preparing does parse the scalar once: the counter sees the declaration at prepare time.
    if (kParseCountersEnabled) {
        reset_parse_counts();
        (void)prepare_stylesheet(".p { color: #123456; width: 7px; opacity: 0.25; "
                                 "transition-duration: 20ms; }");
        expect(parse_count(ParseKind::Color) >= 1 && parse_count(ParseKind::Length) >= 1 &&
                   parse_count(ParseKind::Number) >= 1 && parse_count(ParseKind::Time) >= 1,
               "prepare parse increments the scalar parse counters");
    }
}

} // namespace

int main() {
    round_trip_matches_direct_compile();
    output_is_deterministic();
    media_is_resolved_at_load_not_baked();
    layers_in_false_media_take_no_slot();
    header_errors_are_reported();
    every_diagnostic_kind_round_trips();
    malformed_input_never_crashes();
    provenance_survives_a_blob_as_text_only();
    typed_scalars_survive_prepare_blob_and_cascade();
    return g_ok ? 0 : 1;
}
