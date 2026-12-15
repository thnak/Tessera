// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet_blob.hpp"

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
        lhs.diagnostics().size() != rhs.diagnostics().size() ||
        lhs.index().size() != rhs.index().size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.rules().size(); ++i) {
        const CompiledRule& a = lhs.rules()[i];
        const CompiledRule& b = rhs.rules()[i];
        if (a.source_order != b.source_order || a.layer != b.layer ||
            a.part_crossing != b.part_crossing || a.declarations.size() != b.declarations.size() ||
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
                a.declarations[d].important != b.declarations[d].important) {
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
    // Byte-level regression guard for the v2 layout of a small sheet. Format 2 added the enclosing
    // `@scope` regions to the rule body (issue #622), so the reference sheet grew by the four bytes
    // of an empty scope count.
    const std::vector<std::uint8_t> bytes = blob_of(".a { color: red }");
    expect(bytes.size() == 139, "v2 layout size of the reference sheet is 139 bytes, got " +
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
    bad_schema[8] = 9;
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
    return g_ok ? 0 : 1;
}
