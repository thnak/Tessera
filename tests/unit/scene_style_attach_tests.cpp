// SPDX-License-Identifier: MIT

// Attached stylesheets (ADR-141 section 2, issue #1805): a sheet attached to a subtree styles that
// subtree only, sorts after the global sheet at an equal key, lets the nearer attachment win a
// tie, resolves `:scope` to the attachment root, and attaching or detaching restyles only the
// subtree it names.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/scene_style.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace {

using tessera::ui::Node;
using namespace tessera::ui::style;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "scene_style_attach: " << message << "\n";
    }
    return condition;
}

std::shared_ptr<const CompiledStyleSheet> sheet_of(std::string_view css) {
    return std::make_shared<const CompiledStyleSheet>(compile_stylesheet(css));
}

std::string value_of(const ComputedStyle& style, const char* property) {
    const auto value = style.find(property);
    return value != nullptr ? std::string(*value) : std::string{};
}

// page > (card > (title, panel > deep), other > title2)
struct Scene {
    Node page{1};
    Node* card = nullptr;
    Node* title = nullptr;
    Node* panel = nullptr;
    Node* deep = nullptr;
    Node* other = nullptr;
    Node* other_title = nullptr;

    Scene() {
        page.set_element_kind("View");
        card = &add(page, 2, "card");
        title = &add(*card, 3, "title");
        panel = &add(*card, 4, "panel");
        deep = &add(*panel, 5, "title");
        other = &add(page, 6, "other");
        other_title = &add(*other, 7, "title");
    }

    static Node& add(Node& parent, std::uint64_t id, const char* classes) {
        Node& child = parent.add_child(std::make_unique<Node>(id));
        child.set_element_kind("View");
        child.set_class_name(classes);
        return child;
    }
};

bool style_follows_attachment() {
    Scene scene;
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet(".title { color: black; margin-left: 1px; }");
    tree.begin_memo();
    bool ok = expect(value_of(tree.resolve(global, *scene.title), "color") == "black",
                     "the global sheet styles the title");
    tree.end_memo();

    tree.attach_sheet(*scene.card, sheet_of(".title { color: red; }"));
    tree.begin_memo(true);
    ok = expect(value_of(tree.resolve(global, *scene.title), "color") == "red",
                "an attached sheet beats the global one at an equal key") &&
         expect(value_of(tree.resolve(global, *scene.title), "margin-left") == "1px",
                "and the global declarations it does not override still apply") &&
         expect(value_of(tree.resolve(global, *scene.deep), "color") == "red",
                "it reaches descendants of the root") &&
         expect(value_of(tree.resolve(global, *scene.other_title), "color") == "black",
                "but not a node outside the attachment root") &&
         ok;
    tree.end_memo();

    tree.detach_sheet(*scene.card);
    tree.begin_memo(true);
    ok = expect(value_of(tree.resolve(global, *scene.title), "color") == "black",
                "detaching restores the global style") &&
         ok;
    tree.end_memo();
    return ok;
}

// A global rule with higher specificity still wins; the attachment only wins the tie.
bool specificity_still_decides() {
    Scene scene;
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet("View.title { color: black; }");
    tree.attach_sheet(*scene.card, sheet_of(".title { color: red; }"));
    tree.begin_memo();
    const bool ok = expect(value_of(tree.resolve(global, *scene.title), "color") == "black",
                           "the more specific global rule beats the attached one");
    tree.end_memo();
    return ok;
}

// Two nested attachments: the nearer root's sheet wins the tie (scope proximity).
bool proximity() {
    Scene scene;
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet("");
    // Attach the nearer one first, so attach order cannot be what decides it.
    tree.attach_sheet(*scene.panel, sheet_of(".title { color: blue; }"));
    tree.attach_sheet(*scene.card, sheet_of(".title { color: red; }"));
    tree.begin_memo();
    const bool ok = expect(value_of(tree.resolve(global, *scene.deep), "color") == "blue",
                           "the nearer attachment wins") &&
                    expect(value_of(tree.resolve(global, *scene.title), "color") == "red",
                           "a node under only the outer root takes the outer sheet");
    tree.end_memo();
    return ok;
}

// `:scope` is the attachment root, and a prelude-less `@scope { }` is the whole attached sheet.
bool scope_root() {
    Scene scene;
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet("");
    tree.attach_sheet(*scene.card, sheet_of(":scope { padding-left: 4px; }\n"
                                            "@scope { :scope > .panel { padding-left: 9px; } }\n"));
    tree.begin_memo();
    const bool ok = expect(value_of(tree.resolve(global, *scene.card), "padding-left") == "4px",
                           ":scope matches the attachment root") &&
                    expect(value_of(tree.resolve(global, *scene.panel), "padding-left") == "9px",
                           "and a child of it") &&
                    expect(value_of(tree.resolve(global, *scene.title), "padding-left") == "0",
                           "a descendant is not the scope root");
    tree.end_memo();
    return ok;
}

// Attaching restyles the subtree and nothing else.
bool invalidation_is_local() {
    Scene scene;
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet(".title { color: black; }");
    tree.begin_memo();
    for (Node* node : {&scene.page, scene.card, scene.title, scene.panel, scene.deep, scene.other,
                       scene.other_title}) {
        (void)tree.resolve(global, *node);
    }
    tree.end_memo();
    (void)tree.take_resolved();

    tree.attach_sheet(*scene.card, sheet_of(".title { color: red; }"));
    tree.begin_memo(true);
    for (Node* node : {&scene.page, scene.card, scene.title, scene.panel, scene.deep, scene.other,
                       scene.other_title}) {
        (void)tree.resolve(global, *node);
    }
    tree.end_memo();
    // card, title, panel and deep: the attachment subtree. page, other and other_title keep theirs.
    return expect(tree.take_resolved() == 4, "attaching recomputes only the attachment subtree");
}

} // namespace

int main() {
    return style_follows_attachment() && specificity_still_decides() && proximity() &&
                   scope_root() && invalidation_is_local()
               ? 0
               : 1;
}
