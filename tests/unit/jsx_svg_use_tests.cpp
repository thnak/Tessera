// SPDX-License-Identifier: MIT
//
// The `<defs>`/`<use>` subset of the `<svg>` rewrite and the `<picture>`/`<source>` attribute
// surface (docs/specs/jsx-intrinsics-v1/html-aliases.md section 5.1, issue #1159). Definitions are
// expanded at rewrite time with paint and transform inheritance, and the reference graph is
// bounded by the named depth/shape caps (ADR-127).

#include "jsx_test_util.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"

#include <string>
#include <string_view>

namespace {

using namespace jsx_test;
using namespace tessera::compiler::jsx;

constexpr std::string_view kSvg = "TESSERA_JSX_SUBSET_SVG";

std::string wrap(std::string_view body) {
    return "export function Icon() {\n  return " + std::string(body) + ";\n}\n";
}

struct Rewritten {
    std::string dumped;
    std::string codes;
    std::string message;
    bool error = false;
};

Rewritten rewrite(std::string_view body) {
    const std::string source = wrap(body);
    auto parsed = parse_module(source);
    Rewritten out;
    if (parsed.root == nullptr) {
        out.dumped = "<null>";
        return out;
    }
    const SourceMap map(source);
    DiagnosticSink sink(map, Limits{});
    expand_shims(*parsed.root, sink);
    out.dumped = dump(*parsed.root);
    for (const Diagnostic& diagnostic : sink.diagnostics()) {
        out.codes += std::string(diagnostic.code) + ";";
        out.message = diagnostic.message;
        out.error = out.error || diagnostic.severity == Severity::Error;
    }
    return out;
}

void same(std::string_view written, std::string_view stands_for, std::string_view message) {
    check_eq(rewrite(written).dumped, dump_module(wrap(stands_for)), message);
    check_eq(rewrite(written).codes, "", std::string(message) + ": no diagnostic");
}

void rejects(std::string_view written, std::string_view needle, std::string_view message) {
    const Rewritten out = rewrite(written);
    check_eq(out.codes, std::string(kSvg) + ";", message);
    check(out.error, std::string(message) + ": is an error");
    check(out.message.find(needle) != std::string::npos,
          std::string(message) + ": message mentions `" + std::string(needle) +
              "`: " + out.message);
}

// Builds a `<defs>` chain of `depth` groups, each expanding the next twice, over one path leaf.
std::string doubling_defs(int depth) {
    std::string defs = "<defs>";
    for (int i = 0; i < depth; ++i) {
        const std::string id = "g" + std::to_string(i);
        const std::string next = i + 1 == depth ? "leaf" : "g" + std::to_string(i + 1);
        defs +=
            "<g id=\"" + id + "\"><use href=\"#" + next + "\" /><use href=\"#" + next + "\" /></g>";
    }
    defs += "<path id=\"leaf\" d=\"M0 0h1\" /></defs>";
    return defs;
}

void test_defs_use() {
    same("<svg viewBox=\"0 0 8 8\"><defs><path id=\"p\" d=\"M0 0L1 0\" /></defs>"
         "<use href=\"#p\" x=\"2\" y=\"3\" /></svg>",
         "<Path d=\"M2 3L3 3\" viewBox=\"0 0 8 8\" fill=\"#000000\" />",
         "a definition expands with the use's x/y translation baked into the path");
    same("<svg viewBox=\"0 0 8 8\" fill=\"green\"><defs><path id=\"p\" d=\"M0 0h1\" /></defs>"
         "<use href=\"#p\" /></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 8 8\" fill=\"green\" />",
         "a use inherits the svg paint when the definition sets none");
    same("<svg viewBox=\"0 0 8 8\" fill=\"green\"><defs><path id=\"p\" d=\"M0 0h1\" /></defs>"
         "<use href=\"#p\" fill=\"blue\" /></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 8 8\" fill=\"blue\" />",
         "a use's paint applies to the definition");
    same("<svg viewBox=\"0 0 8 8\"><defs><path id=\"p\" d=\"M0 0h1\" fill=\"red\" /></defs>"
         "<use href=\"#p\" fill=\"blue\" /></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 8 8\" fill=\"red\" />",
         "a definition's own paint wins over the use's");
    same("<svg viewBox=\"0 0 8 8\"><defs><g id=\"g\"><path d=\"M0 0h1\" />"
         "<path d=\"M2 2h1\" /></g></defs><use href=\"#g\" /></svg>",
         "<Path d=\"M0 0h1 M2 2h1\" viewBox=\"0 0 8 8\" fill=\"#000000\" />",
         "a group definition expands every child in source order");
    same("<svg viewBox=\"0 0 8 8\"><defs><path id=\"p\" d=\"M0 0L1 0\" /></defs>"
         "<use href=\"#p\" transform=\"scale(2)\" x=\"2\" y=\"3\" /></svg>",
         "<Path d=\"M4 6L6 6\" viewBox=\"0 0 8 8\" fill=\"#000000\" />",
         "x/y translate inside the use's own transform");
    same("<svg viewBox=\"0 0 8 8\"><use href=\"#p\" /><defs><path id=\"p\" d=\"M0 0h1\" />"
         "</defs></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 8 8\" fill=\"#000000\" />",
         "a use may reference a definition written later in the source");
    same("<svg viewBox=\"0 0 8 8\"><defs><path id=\"p\" d=\"M0 0h1\" /></defs>"
         "<use xlinkHref=\"#p\" /></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 8 8\" fill=\"#000000\" />",
         "xlinkHref is accepted as the reference spelling");
    same("<svg viewBox=\"0 0 8 8\" width={8} height={8}><defs><path id=\"p\" d=\"M0 0h1\" "
         "/></defs><use href=\"#p\" fill=\"red\" /><use href=\"#p\" fill=\"blue\" /></svg>",
         "<View style={{ position: \"relative\", width: 8, height: 8 }}>"
         "<Path d=\"M0 0h1\" viewBox=\"0 0 8 8\" fill=\"red\" "
         "style={{ position: \"absolute\", left: 0, top: 0, width: \"100%\", height: \"100%\" }} />"
         "<Path d=\"M0 0h1\" viewBox=\"0 0 8 8\" fill=\"blue\" "
         "style={{ position: \"absolute\", left: 0, top: 0, width: \"100%\", height: \"100%\" }} />"
         "</View>",
         "uses with different paint become separate Path layers in source order");
    same("<svg viewBox=\"0 0 8 8\"><path d=\"M0 0h1\" /><defs /></svg>",
         "<Path d=\"M0 0h1\" viewBox=\"0 0 8 8\" fill=\"#000000\" />",
         "an unused empty defs draws nothing");
}

void test_defs_use_rejections() {
    rejects("<svg viewBox=\"0 0 8 8\"><defs><path id=\"p\" d=\"M0 0h1\" /></defs>"
            "<use href=\"#missing\" /></svg>",
            "names no definition", "a missing definition is named");
    rejects("<svg viewBox=\"0 0 8 8\"><defs><path id=\"p\" d=\"M0 0h1\" /></defs>"
            "<use href=\"other.svg#p\" /></svg>",
            "#id", "an external reference is rejected");
    rejects("<svg viewBox=\"0 0 8 8\"><use /></svg>", "needs a literal `href`",
            "a use needs a reference");
    rejects("<svg viewBox=\"0 0 8 8\"><defs><path id=\"p\" d=\"M0 0h1\" /></defs>"
            "<use href=\"#p\" x={offset} /></svg>",
            "plain number", "a dynamic x is rejected");
    rejects("<svg viewBox=\"0 0 8 8\"><defs><path id=\"p\" d=\"M0 0h1\" /></defs>"
            "<use href=\"#p\" cx=\"1\" /></svg>",
            "not supported", "an unknown use attribute is rejected");
    rejects("<svg viewBox=\"0 0 8 8\"><defs><path id=\"p\" d=\"M0 0h1\" />"
            "<path id=\"p\" d=\"M1 1h1\" /></defs><use href=\"#p\" /></svg>",
            "duplicate SVG id", "duplicate definition ids are rejected");
    rejects("<svg viewBox=\"0 0 8 8\"><defs><defs /></defs><path d=\"M0 0h1\" /></svg>",
            "nested `<defs>`", "nested defs is rejected");
    rejects("<svg viewBox=\"0 0 8 8\"><defs><text>hi</text></defs><path d=\"M0 0h1\" /></svg>",
            "text", "text in defs stays unsupported");
    rejects("<svg viewBox=\"0 0 8 8\"><defs fill=\"red\"><path id=\"p\" d=\"M0 0h1\" /></defs>"
            "<use href=\"#p\" /></svg>",
            "only `key` and `id`", "defs paint is rejected");
    rejects("<svg viewBox=\"0 0 8 8\"><defs><path id=\"p\" d=\"M0 0h1\" /></defs>"
            "<use href=\"#p\" xlinkHref=\"#p\" /></svg>",
            "not both", "two reference attributes are rejected");
}

void test_defs_use_caps() {
    // ADR-127 pathological input: a self-referential group is a named error, not recursion.
    rejects("<svg viewBox=\"0 0 8 8\"><defs><g id=\"a\"><use href=\"#a\" /></g></defs>"
            "<use href=\"#a\" /></svg>",
            "cyclically", "a direct reference cycle is rejected");
    rejects("<svg viewBox=\"0 0 8 8\"><defs><g id=\"a\"><use href=\"#b\" /></g>"
            "<g id=\"b\"><use href=\"#a\" /></g></defs><use href=\"#a\" /></svg>",
            "cyclically", "a mutual reference cycle is rejected");

    std::string chain = "<defs>";
    for (int i = 0; i < 40; ++i) {
        const std::string id = "n" + std::to_string(i);
        const std::string next = i == 39 ? "leaf" : "n" + std::to_string(i + 1);
        chain += "<g id=\"" + id + "\"><use href=\"#" + next + "\" /></g>";
    }
    chain += "<path id=\"leaf\" d=\"M0 0h1\" /></defs>";
    rejects("<svg viewBox=\"0 0 8 8\">" + chain + "<use href=\"#n0\" /></svg>", "exceed",
            "a reference chain deeper than the use cap is rejected");

    rejects("<svg viewBox=\"0 0 8 8\">" + doubling_defs(15) + "<use href=\"#g0\" /></svg>", "4096",
            "an exponential use expansion past the shape cap is rejected");
}

void test_picture_attributes() {
    const Rewritten keyed =
        rewrite("<picture key=\"hero\"><img src=\"a.png\" alt=\"x\" /></picture>");
    check_eq(keyed.dumped, dump_module(wrap("<img src=\"a.png\" alt=\"x\" key=\"hero\" />")),
             "picture's key forwards to its img");
    check_eq(keyed.codes, "TESSERA_JSX_HTML_APPROX;", "only the approximation is reported");
    rejects("<picture className=\"pic\"><img src=\"a.png\" alt=\"x\" /></picture>", "`<picture>`",
            "picture rejects attributes other than key");
    rejects("<picture key=\"a\"><img src=\"a.png\" alt=\"x\" key=\"b\" /></picture>", "ambiguous",
            "a key on both picture and img is rejected");
    rejects("<picture><source srcSet=\"a.png\" width=\"10\" /><img src=\"a.png\" alt=\"x\" />"
            "</picture>",
            "width", "source rejects attributes outside its source-group set");
    rejects("<picture><source srcSet=\"a.png\" {...rest} /><img src=\"a.png\" alt=\"x\" />"
            "</picture>",
            "spread", "a spread on source is rejected");
}

} // namespace

int main() {
    test_defs_use();
    test_defs_use_rejections();
    test_defs_use_caps();
    test_picture_attributes();
    return finish("jsx svg use tests");
}
