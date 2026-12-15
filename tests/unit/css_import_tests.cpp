// SPDX-License-Identifier: MIT

// `@import` inlined at build time (ADR-141 section 1, issue #1804): the prelude grammar, the
// inlined result against a hand-inlined sheet byte for byte, and every refusal as a diagnostic.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/prepared_stylesheet.hpp"
#include "tessera/ui/style/stylesheet_blob.hpp"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::ui::style;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "css_import: " << message << "\n";
    }
    return condition;
}

using Files = std::map<std::string, std::string, std::less<>>;

// A resolver over an in-memory file set. The id is the specifier itself, so two spellings of one
// file are not exercised here; the resolver contract (canonical ids) is the caller's.
PrepareOptions options_for(const Files& files, std::vector<std::string>* requested = nullptr) {
    PrepareOptions options;
    options.root_id = "root.css";
    options.resolver = [&files, requested](std::string_view specifier, std::string_view importer)
        -> std::expected<ImportedSource, ImportFailure> {
        if (requested != nullptr) {
            requested->push_back(std::string(importer) + ">" + std::string(specifier));
        }
        const auto found = files.find(specifier);
        if (found == files.end()) {
            return std::unexpected(ImportFailure{"TESSERA_CSS_IMPORT_UNRESOLVED",
                                                 "cannot find \"" + std::string(specifier) + "\""});
        }
        return ImportedSource{std::string(specifier), found->second};
    };
    return options;
}

// Offsets are positions in the author's text: a hand-written `@layer x { ... }` wrapper shifts them
// relative to the imported file's own text, so they are zeroed on both sides. Everything else in
// the blob (selectors, declarations, layers, media, order) is compared exactly.
std::vector<std::uint8_t> bytes(PreparedStyleSheet sheet) {
    sheet.source_hash = 0;
    for (PreparedItem& item : sheet.items) {
        item.offset = 0;
        for (Declaration& declaration : item.declarations) {
            declaration.offset = 0;
        }
    }
    return serialize_stylesheet(sheet);
}

PreparedStyleSheet prepared(std::string_view source, const Files& files) {
    return prepare_stylesheet(source, PropertyRegistry{}, options_for(files));
}

std::string code_of(const PreparedStyleSheet& sheet, std::size_t index = 0) {
    return index < sheet.diagnostics.size() ? sheet.diagnostics[index].property : std::string{};
}

bool has_import_error(const PreparedStyleSheet& sheet, std::string_view code) {
    for (const StyleDiagnostic& diagnostic : sheet.diagnostics) {
        if (diagnostic.kind == StyleDiagnosticKind::ImportError && diagnostic.property == code) {
            return true;
        }
    }
    return false;
}

bool prelude_cases() {
    const auto plain = parse_import_prelude("\"a.css\"");
    const auto url = parse_import_prelude("url(a.css)");
    const auto quoted_url = parse_import_prelude("url( 'dir/a.css' )");
    const auto layered = parse_import_prelude("\"a.css\" layer(base.reset)");
    const auto anonymous = parse_import_prelude("\"a.css\" layer");
    const auto full = parse_import_prelude(
        "\"a.css\" layer(x) supports(display: grid) screen and (min-width: 600px)");
    const auto media_only = parse_import_prelude("\"a.css\" print");
    const auto not_layer = parse_import_prelude("\"a.css\" layered");
    return expect(plain.ok && plain.prelude.specifier == "a.css" && !plain.prelude.has_layer &&
                      plain.prelude.media.empty(),
                  "a plain string import") &&
           expect(url.ok && url.prelude.specifier == "a.css", "url() without quotes") &&
           expect(quoted_url.ok && quoted_url.prelude.specifier == "dir/a.css",
                  "url() with quotes and space") &&
           expect(layered.ok && layered.prelude.has_layer &&
                      layered.prelude.layer_name == "base.reset",
                  "layer(name)") &&
           expect(anonymous.ok && anonymous.prelude.has_layer &&
                      anonymous.prelude.layer_name.empty(),
                  "the anonymous layer keyword") &&
           expect(full.ok && full.prelude.layer_name == "x" && full.prelude.has_supports &&
                      full.prelude.supports == "display: grid" &&
                      full.prelude.media == "screen and (min-width: 600px)",
                  "layer, supports and media together") &&
           expect(media_only.ok && !media_only.prelude.has_layer &&
                      media_only.prelude.media == "print",
                  "a media type alone") &&
           expect(not_layer.ok && !not_layer.prelude.has_layer &&
                      not_layer.prelude.media == "layered",
                  "`layered` is a media type, not the layer keyword") &&
           expect(!parse_import_prelude("a.css").ok && !parse_import_prelude("\"\"").ok &&
                      !parse_import_prelude("\"a.css").ok &&
                      !parse_import_prelude("url(a.css").ok &&
                      !parse_import_prelude("\"a.css\" layer()").ok,
                  "malformed preludes are refused");
}

// Each import form prepares to exactly what the author would get by writing the rules inline.
bool matches_hand_inlined() {
    const Files files{{"a.css", ".a { color: red; }\n.b { margin: 4px; }"}};
    const auto same = [&files](std::string_view imported, std::string_view inlined) {
        const PreparedStyleSheet from_import = prepared(imported, files);
        const PreparedStyleSheet by_hand = prepare_stylesheet(inlined);
        const bool equal = from_import.diagnostics.empty() && bytes(from_import) == bytes(by_hand);
        if (!equal) {
            tessera::testing::err()
                << "  import: items=" << from_import.items.size()
                << " layers=" << from_import.layers.size()
                << " diag=" << from_import.diagnostics.size()
                << " | hand: items=" << by_hand.items.size() << " layers=" << by_hand.layers.size()
                << " diag=" << by_hand.diagnostics.size() << "\n";
        }
        return equal;
    };
    const std::string_view rules = ".a { color: red; }\n.b { margin: 4px; }";
    return expect(same("@import \"a.css\";", rules), "a plain import") &&
           expect(same("@import url(a.css);", rules), "a url() import") &&
           expect(same("@import \"a.css\" layer(base);",
                       "@layer base { .a { color: red; }\n.b { margin: 4px; } }"),
                  "layer(name)") &&
           expect(same("@import \"a.css\" layer;",
                       "@layer { .a { color: red; }\n.b { margin: 4px; } }"),
                  "the anonymous layer") &&
           expect(same("@import \"a.css\" supports(display: flex);", rules),
                  "a supports() condition that holds") &&
           expect(same("@import \"a.css\" supports(not (display: flex));", ""),
                  "a supports() condition that fails skips the file") &&
           expect(same("@import \"a.css\" screen and (min-width: 600px);",
                       "@media screen and (min-width: 600px) { .a { color: red; }\n.b { margin: "
                       "4px; } }"),
                  "a media query list") &&
           expect(same("@import \"a.css\" layer(x) supports(display: flex) print;",
                       "@layer x { @media print { .a { color: red; }\n.b { margin: 4px; } } }"),
                  "all three conditions");
}

bool position_and_order() {
    const Files files{{"a.css", ".a { color: red; }"}, {"b.css", ".b { color: blue; }"}};
    // The imported rules sit at the import position, so a rule after the import comes later.
    const PreparedStyleSheet sheet =
        prepared("@charset \"utf-8\";\n@layer one, two;\n@import \"a.css\";\n@import "
                 "\"b.css\";\n.c { color: green; }",
                 files);
    const PreparedStyleSheet by_hand = prepare_stylesheet(
        "@layer one, two;\n.a { color: red; }\n.b { color: blue; }\n.c { color: green; }");
    bool ordered = sheet.diagnostics.empty() && bytes(sheet) == bytes(by_hand);

    // Once only, at the first position: b is imported by a and again by the root.
    const Files nested{{"a.css", "@import \"b.css\";\n.a { color: red; }"},
                       {"b.css", ".b { color: blue; }"}};
    std::vector<std::string> requested;
    const PreparedStyleSheet twice =
        prepare_stylesheet("@import \"a.css\";\n@import \"b.css\";\n.c { color: green; }",
                           PropertyRegistry{}, options_for(nested, &requested));
    const PreparedStyleSheet twice_by_hand =
        prepare_stylesheet(".b { color: blue; }\n.a { color: red; }\n.c { color: green; }");
    return expect(ordered,
                  "imports inline at their position after @charset and @layer statements") &&
           expect(twice.diagnostics.empty() && bytes(twice) == bytes(twice_by_hand),
                  "a file imported twice is inlined once, at its first position") &&
           expect(requested.size() == 3 && requested[0] == "root.css>a.css" &&
                      requested[1] == "a.css>b.css",
                  "a nested import resolves against the importing file");
}

bool refusals() {
    const Files files{{"a.css", "@import \"b.css\";\n.a { color: red; }"},
                      {"b.css", "@import \"a.css\";\n.b { color: blue; }"},
                      {"self.css", "@import \"root.css\";"},
                      {"root.css", ".r { color: red; }"},
                      {"plain.css", ".p { color: red; }"}};
    const PreparedStyleSheet cycle = prepared("@import \"a.css\";", files);
    const PreparedStyleSheet back_to_root = prepared("@import \"self.css\";", files);
    const PreparedStyleSheet missing = prepared("@import \"nope.css\";\n.x { color: red; }", files);
    const PreparedStyleSheet late = prepared(".x { color: red; }\n@import \"plain.css\";", files);
    const PreparedStyleSheet in_block = prepared("@media print { @import \"plain.css\"; }", files);
    const PreparedStyleSheet invalid = prepared("@import nope;", files);
    const PreparedStyleSheet no_resolver =
        prepare_stylesheet("@import \"a.css\";\n.x { color: red; }");

    Files deep;
    for (int i = 0; i < 20; ++i) {
        deep["f" + std::to_string(i) + ".css"] = "@import \"f" + std::to_string(i + 1) + ".css\";";
    }
    const PreparedStyleSheet too_deep = prepared("@import \"f0.css\";", deep);

    return expect(has_import_error(cycle, "TESSERA_CSS_IMPORT_CYCLE") &&
                      cycle.diagnostics[0].message.find("root.css -> a.css -> b.css") !=
                          std::string::npos,
                  "a cycle names the chain") &&
           expect(has_import_error(back_to_root, "TESSERA_CSS_IMPORT_CYCLE"),
                  "importing the root back is a cycle") &&
           expect(
               has_import_error(missing, "TESSERA_CSS_IMPORT_UNRESOLVED") && !missing.items.empty(),
               "a missing file is the resolver's code and the rest of the sheet still prepares") &&
           expect(has_import_error(late, "TESSERA_CSS_IMPORT_LATE") && late.items.size() == 1,
                  "an @import after a rule is a diagnostic and is ignored") &&
           expect(has_import_error(in_block, "TESSERA_CSS_IMPORT_LATE") && in_block.items.empty(),
                  "an @import inside a block is ignored") &&
           expect(has_import_error(invalid, "TESSERA_CSS_IMPORT_INVALID"), "a malformed prelude") &&
           expect(has_import_error(no_resolver, "TESSERA_CSS_IMPORT_NO_RESOLVER") &&
                      no_resolver.items.size() == 1,
                  "no resolver is a diagnostic, never a silent drop") &&
           expect(has_import_error(too_deep, "TESSERA_CSS_IMPORT_TOO_DEEP"), "the depth budget");
}

bool blob_round_trip() {
    const Files files{{"a.css", ".a { color: red; }"}};
    const PreparedStyleSheet sheet = prepared("@import \"a.css\" layer(base);", files);
    const std::vector<std::uint8_t> written = bytes(sheet);
    const auto loaded = load_stylesheet_blob(written);
    return expect(loaded.has_value(), "the blob of an inlined sheet loads") &&
           expect(loaded.has_value() && serialize_stylesheet(*loaded) == written,
                  "and round trips to the same bytes");
}

bool source_hash_covers_imports() {
    Files files{{"a.css", ".a { color: red; }"}};
    const std::uint64_t before = prepared("@import \"a.css\";", files).source_hash;
    files["a.css"] = ".a { color: blue; }";
    const std::uint64_t after = prepared("@import \"a.css\";", files).source_hash;
    return expect(before != after, "editing an imported file changes the source hash");
}

} // namespace

int main() {
    return prelude_cases() && matches_hand_inlined() && position_and_order() && refusals() &&
                   blob_round_trip() && source_hash_covers_imports()
               ? 0
               : 1;
}
