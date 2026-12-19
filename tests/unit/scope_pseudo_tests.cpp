// SPDX-License-Identifier: MIT

// `:scope` and the prelude-less `@scope { }` (ADR-141 section 2, issue #1805): the scope root a
// rule is written against. Inside `@scope (<start>)` it is the nearest start match; in a sheet with
// no explicit start it is the attachment root (`StyleNode::scope_root`), else the tree root.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/selector/selector.hpp"
#include "tessera/ui/style/selector/selector_match.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"

#include <string>
#include <string_view>

namespace {

using namespace tessera::ui::style;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "scope_pseudo: " << message << "\n";
    }
    return condition;
}

void attach(StyleNode& parent, StyleNode& child) {
    child.parent = &parent;
    parent.children().push_back(&child);
}

// root > card > (title, body > deep), root > other.
struct Tree {
    StyleNode root;
    StyleNode card;
    StyleNode title;
    StyleNode body;
    StyleNode deep;
    StyleNode other;

    Tree() {
        root.set_tag("root");
        card.set_tag("div");
        card.set_classes({"card"});
        title.set_tag("span");
        title.set_classes({"title"});
        body.set_tag("div");
        body.set_classes({"body"});
        deep.set_tag("span");
        deep.set_classes({"title"});
        other.set_tag("span");
        other.set_classes({"title"});
        attach(root, card);
        attach(card, title);
        attach(card, body);
        attach(body, deep);
        attach(root, other);
    }
};

// How many of the sheet's rules apply to `node`.
std::size_t applied(const CompiledStyleSheet& sheet, const StyleNode& node) {
    return sheet.matched_rules(node).size();
}

bool pseudo_grammar() {
    const auto parsed = parse_selector_list(":scope > .a");
    return expect(parsed.ok, ":scope parses") &&
           expect(selector_supported(":scope"), "@supports selector(:scope) answers true");
}

// Outside any `@scope`, `:scope` is the tree root, or the attachment root once the capture flags
// it.
bool implicit_scope() {
    Tree tree;
    const CompiledStyleSheet sheet = compile_stylesheet(":scope { color: red; }\n");
    bool ok = expect(applied(sheet, tree.root) == 1, ":scope matches the tree root") &&
              expect(applied(sheet, tree.card) == 0, "and not a descendant");
    tree.card.scope_root = true;
    ok =
        expect(applied(sheet, tree.card) == 1, ":scope matches a node flagged as scope root") && ok;
    return ok;
}

// Inside `@scope (.card)`, `:scope` is the card: `:scope > .title` is a direct child only, and
// `:scope` alone styles the card, not its descendants.
bool explicit_scope() {
    Tree tree;
    const CompiledStyleSheet sheet = compile_stylesheet("@scope (.card) {\n"
                                                        "  :scope { padding: 1px; }\n"
                                                        "  :scope > .title { color: red; }\n"
                                                        "  :scope .title { margin: 2px; }\n"
                                                        "  .body:not(:scope) { gap: 3px; }\n"
                                                        "}\n");
    return expect(applied(sheet, tree.card) == 1, ":scope styles the scope root") &&
           expect(applied(sheet, tree.title) == 2,
                  "the child matches :scope > .title and :scope .title") &&
           expect(applied(sheet, tree.deep) == 1, "a deeper .title matches only :scope .title") &&
           expect(applied(sheet, tree.other) == 0, "a node outside the scope matches nothing") &&
           expect(applied(sheet, tree.body) == 1, ":not(:scope) is rewritten inside the argument");
}

// A prelude-less `@scope { }` is transparent: its rules carry no region, and `:scope` inside it is
// the implicit scope.
bool preludeless_scope() {
    Tree tree;
    const CompiledStyleSheet sheet =
        compile_stylesheet("@scope {\n  .title { color: red; }\n  :scope { margin: 1px; }\n}\n");
    bool ok = expect(sheet.diagnostics().empty(), "a prelude-less @scope is not a diagnostic") &&
              expect(sheet.rules().size() == 2, "its rules are kept");
    for (const CompiledRule& rule : sheet.rules()) {
        ok = expect(rule.scopes.empty(), "and carry no scope region") && ok;
    }
    return expect(applied(sheet, tree.title) == 1, "the whole-sheet scope applies everywhere") &&
           expect(applied(sheet, tree.root) == 1, ":scope inside it is the tree root") && ok;
}

// The blob keeps `:scope` and the region; the rewrite happens when the sheet resolves, so a
// blob-loaded sheet behaves like one compiled from text.
bool blob_round_trip() {
    Tree tree;
    const std::string_view css = "@scope (.card) { :scope > .title { color: red; } }\n";
    const auto loaded = load_stylesheet_blob(serialize_stylesheet(prepare_stylesheet(css)));
    if (!expect(loaded.has_value(), "the blob loads")) {
        return false;
    }
    const CompiledStyleSheet sheet(*loaded);
    return expect(applied(sheet, tree.title) == 1 && applied(sheet, tree.deep) == 0 &&
                      applied(sheet, tree.other) == 0,
                  "a blob-loaded sheet resolves :scope the same way");
}

} // namespace

int main() {
    return pseudo_grammar() && implicit_scope() && explicit_scope() && preludeless_scope() &&
                   blob_round_trip()
               ? 0
               : 1;
}
