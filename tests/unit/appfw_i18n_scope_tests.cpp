// SPDX-License-Identifier: MIT
//
// The runtime locale scope for a scene subtree (issue #1613): resolution/shadowing, dirties for
// dependent nodes, direction inheritance, app-locale fallback and bounded diagnostics. The
// formatting half lives in `appfw_i18n_scope_format_tests.cpp`.

#include "appfw_i18n_test_support.hpp"
#include "tessera/appfw/i18n_scope.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace i18n_test {
namespace {

using tessera::appfw::kLocaleDirectionDirty;
using tessera::appfw::kLocaleTextDirty;
using tessera::appfw::LocaleChange;
using tessera::appfw::LocaleDirection;
using tessera::appfw::LocaleScopeRequest;
using tessera::appfw::LocaleScopeRuntime;
using tessera::appfw::LocaleScopeSettleResult;
using tessera::ui::Dirty;
using tessera::ui::has_flag;
using tessera::ui::Node;

struct ScopeFixture {
    explicit ScopeFixture(std::vector<std::string> requests = {"en"})
        : harness(std::move(requests)),
          runtime(harness.service) {}

    Harness harness;
    LocaleScopeRuntime runtime;
};

struct Tree {
    Tree() {
        root = std::make_unique<Node>(1);
        scope = &root->add_child(std::make_unique<Node>(2));
        child = &scope->add_child(std::make_unique<Node>(3));
        sibling = &root->add_child(std::make_unique<Node>(4));
        // add_child marks the new node with every domain; start each assertion from clean.
        root->clear_subtree_dirty(Dirty::All);
    }

    std::unique_ptr<Node> root;
    Node* scope = nullptr;
    Node* child = nullptr;
    Node* sibling = nullptr;
};

std::string inline_direction(const Node& node) {
    for (const Node::InlineStyleDeclaration& declaration : node.inline_style()) {
        if (declaration.name() == "direction") {
            if (declaration.is_typed()) {
                return tessera::ui::style::inline_value_text(declaration.typed());
            }
            return std::string(declaration.value());
        }
    }
    return {};
}

std::string computed_direction(const Node& root, const Node& node) {
    using tessera::ui::style::compile_stylesheet;
    using tessera::ui::style::CompiledStyleSheet;
    using tessera::ui::style::Origin;
    using tessera::ui::style::PropertyRegistry;
    using tessera::ui::style::SceneStyleTree;
    const CompiledStyleSheet sheet = compile_stylesheet("", Origin::Author, PropertyRegistry{});
    SceneStyleTree tree(root);
    const auto computed = tree.compute(sheet, node);
    const auto value = computed.find("direction");
    return value ? std::string(*value) : std::string();
}

// A scope resolves for its subtree only; the default with no scope is the app locale (FR3), and
// reads before settle keep the previous settled view instead of an empty tag.
void a_scope_resolves_for_one_subtree() {
    ScopeFixture fixture;
    Tree tree;

    expect(fixture.runtime.set_scope(*tree.scope, LocaleScopeRequest{"de", LocaleDirection::Auto}),
           "the scope is stored");
    expect(fixture.runtime.pending(), "the scope change is pending");
    expect(fixture.runtime.resolve(*tree.scope).tag == "en",
           "a read before settle keeps the previous effective locale");
    const LocaleScopeSettleResult settled = fixture.runtime.settle();
    expect(settled.scopes == 1 && settled.scopes_changed == 1,
           "one scope changed from the app locale to de");
    expect(!settled.app_changed, "the app locale did not change");
    expect(!fixture.runtime.pending(), "settle clears the pending mark");

    const auto scoped = fixture.runtime.resolve(*tree.child);
    expect(scoped.tag == "de" && scoped.scoped, "a descendant resolves the subtree locale");
    expect(scoped.match == tessera::appfw::LocaleMatch::Exact, "de is an exact match");
    expect(fixture.runtime.resolve(*tree.scope).tag == "de", "the scope root itself is scoped");
    const auto outside = fixture.runtime.resolve(*tree.sibling);
    expect(outside.tag == "en" && !outside.scoped, "a sibling keeps the app locale");
    expect(fixture.runtime.text(*tree.child, "orders.title") == "Bestellungen",
           "text under the scope uses de");
    expect(fixture.runtime.text(*tree.sibling, "orders.title") == "Orders",
           "text outside the scope uses en");
    expect(inline_direction(*tree.scope).empty(),
           "an ltr scope over an ltr parent needs no inline direction");
    expect(computed_direction(*tree.root, *tree.child) == "ltr", "the subtree computes ltr");
    expect(!fixture.runtime.set_scope(*tree.scope, LocaleScopeRequest{"de"}),
           "re-setting the same request is a no-op");
    expect(fixture.runtime.clear_scope(*tree.scope), "clear removes the scope");
    expect(!fixture.runtime.clear_scope(*tree.scope), "clearing it again is a no-op");
}

// Inner scopes shadow outer ones; empty locale/direction inherits the enclosing scope, while an
// explicit direction overrides the locale's base direction.
void nested_scopes_shadow_and_inherit() {
    ScopeFixture fixture;
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    Node* outer = &root->add_child(std::make_unique<Node>(2));
    Node* inner = &outer->add_child(std::make_unique<Node>(3));
    Node* inner_child = &inner->add_child(std::make_unique<Node>(4));
    Node* outer_child = &outer->add_child(std::make_unique<Node>(5));

    expect(fixture.runtime.set_scope(*outer, LocaleScopeRequest{"de", LocaleDirection::Auto}),
           "outer de is stored");
    expect(fixture.runtime.set_scope(*inner, LocaleScopeRequest{"ar", LocaleDirection::Auto}),
           "inner ar is stored");
    const LocaleScopeSettleResult first = fixture.runtime.settle();
    expect(first.scopes == 2 && first.scopes_changed == 2, "both scopes changed");
    expect(fixture.runtime.resolve(*outer_child).tag == "de", "outer child is de");
    const auto in_ar = fixture.runtime.resolve(*inner_child);
    expect(in_ar.tag == "ar" && in_ar.direction == tessera::appfw::TextDirection::RightToLeft,
           "inner child is ar and right-to-left");
    expect(inline_direction(*inner) == "rtl", "the rtl scope sets its root direction");
    expect(inline_direction(*outer).empty(), "the ltr outer scope inherits the ltr app direction");
    expect(computed_direction(*root, *inner_child) == "rtl", "inner subtree computes rtl");
    expect(computed_direction(*root, *outer_child) == "ltr", "outer sibling subtree computes ltr");

    root->clear_subtree_dirty(Dirty::All);
    expect(fixture.runtime.set_scope(*inner, LocaleScopeRequest{"", LocaleDirection::Auto}),
           "inner drops its own locale and direction");
    const LocaleScopeSettleResult second = fixture.runtime.settle();
    expect(second.scopes_changed == 1, "only the inner scope changed");
    const auto inherited = fixture.runtime.resolve(*inner_child);
    expect(inherited.tag == "de" &&
               inherited.direction == tessera::appfw::TextDirection::LeftToRight,
           "the inner subtree inherits both de and ltr");
    expect(inline_direction(*inner).empty(), "the inherited direction removes the inner override");
    expect((inner->dirty() & kLocaleDirectionDirty) == kLocaleDirectionDirty,
           "a direction change marks the inner subtree full");
    expect(outer_child->dirty() == Dirty::Clean, "the outer sibling subtree stays clean");

    expect(fixture.runtime.set_scope(*inner, LocaleScopeRequest{"", LocaleDirection::RightToLeft}),
           "an explicit rtl override is stored");
    (void)fixture.runtime.settle();
    const auto overridden = fixture.runtime.resolve(*inner_child);
    expect(overridden.tag == "de" &&
               overridden.direction == tessera::appfw::TextDirection::RightToLeft,
           "the explicit direction wins while the tag stays inherited");
    expect(inline_direction(*inner) == "rtl", "the override is inline on the inner root");
    expect(computed_direction(*root, *inner_child) == "rtl", "the inner subtree computes rtl");
}

// A locale tag change marks only the dependent nodes, with the text mask; the scope root itself is
// untouched when direction did not change. A direction change marks the whole subtree full.
void a_locale_change_marks_only_dependents() {
    ScopeFixture fixture;
    Tree tree;
    expect(fixture.runtime.attach_dependent(*tree.child, nullptr), "the leaf dependent attaches");
    expect(fixture.runtime.attach_dependent(*tree.sibling, nullptr),
           "the outside dependent attaches");
    expect(fixture.runtime.set_scope(*tree.scope, LocaleScopeRequest{"de"}), "de scope is stored");
    const LocaleScopeSettleResult settled = fixture.runtime.settle();
    expect(settled.dependents_dirtied == 1, "only the dependent under the scope is dirtied");
    expect(tree.child->dirty() == kLocaleTextDirty, "a tag change marks the dependent text dirty");
    expect(tree.sibling->dirty() == Dirty::Clean, "the outside dependent stays clean");
    expect(tree.scope->dirty() == Dirty::Clean,
           "an unchanged direction does not dirty the scope root itself");

    tree.root->clear_subtree_dirty(Dirty::All);
    const LocaleScopeSettleResult idle = fixture.runtime.settle();
    expect(!idle.changed() && tree.child->dirty() == Dirty::Clean,
           "settling with no change dirties nothing");

    expect(fixture.runtime.set_scope(*tree.scope,
                                     LocaleScopeRequest{"de", LocaleDirection::RightToLeft}),
           "the scope direction flips");
    const LocaleScopeSettleResult flipped = fixture.runtime.settle();
    expect(flipped.scopes_changed == 1 && flipped.dependents_dirtied == 1,
           "the direction flip is a scope and dependent change");
    expect(has_flag(tree.scope->dirty(), Dirty::Style) &&
               has_flag(tree.scope->dirty(), Dirty::Layout) &&
               has_flag(tree.scope->dirty(), Dirty::Paint) &&
               has_flag(tree.scope->dirty(), Dirty::Render),
           "a direction change marks the scope subtree full");
    expect(inline_direction(*tree.scope) == "rtl", "the rtl scope writes its root direction");
    expect(tree.sibling->dirty() == Dirty::Clean, "outside the scope stays clean");
    expect(computed_direction(*tree.root, *tree.child) == "rtl", "the subtree computes rtl");

    tree.root->clear_subtree_dirty(Dirty::All);
    expect(fixture.runtime.clear_scope(*tree.scope), "the scope clears");
    expect(fixture.runtime.resolve(*tree.child).tag == "de",
           "a cleared scope stays visible to reads until settle");
    const LocaleScopeSettleResult cleared = fixture.runtime.settle();
    expect(cleared.dependents_dirtied == 1, "the dependent flips back to the app locale");
    expect(inline_direction(*tree.scope).empty(), "clearing restores the inherited direction");
    expect(computed_direction(*tree.root, *tree.child) == "ltr", "the subtree computes ltr again");
    expect(fixture.runtime.resolve(*tree.child).tag == "en", "the subtree falls back to en");
}

// A measured Text dependent classifies paint vs layout: the same-width translation is Paint|Render,
// the wider one Layout|Paint|Render (docs/design/dirty-rendering.md section 3).
struct MeasuredDependent {
    const LocaleScopeRuntime* runtime = nullptr;
    const Node* node = nullptr;
    std::shared_ptr<TextMeasureCache> cache;
    std::string_view message_id;
    LocalizedText slot;

    static Dirty classify(void* context, const LocaleChange& change) {
        auto* self = static_cast<MeasuredDependent*>(context);
        const std::string_view text = self->runtime->text(*self->node, self->message_id);
        return self->slot.relocalize(*self->cache, text, change.current_direction).dirty;
    }
};

void measured_dependents_classify_paint_vs_layout() {
    ScopeFixture fixture;
    Tree tree;
    Node* second = &tree.scope->add_child(std::make_unique<Node>(5));
    tree.root->clear_subtree_dirty(Dirty::All);
    const auto cache = stub_cache();

    MeasuredDependent short_text{&fixture.runtime, tree.child, cache, "orders.short",
                                 LocalizedText("orders.short", TextStyle{}, TextConstraints{})};
    MeasuredDependent wide_text{&fixture.runtime, second, cache, "orders.title",
                                LocalizedText("orders.title", TextStyle{}, TextConstraints{})};
    // Install the English text first: the scope change is the transition under test.
    (void)short_text.slot.relocalize(*cache, "Orders", tessera::appfw::TextDirection::LeftToRight);
    (void)wide_text.slot.relocalize(*cache, "Orders", tessera::appfw::TextDirection::LeftToRight);
    expect(fixture.runtime.attach_dependent(*tree.child, &MeasuredDependent::classify, &short_text),
           "the short-width dependent attaches");
    expect(fixture.runtime.attach_dependent(*second, &MeasuredDependent::classify, &wide_text),
           "the wide dependent attaches");
    expect(fixture.runtime.set_scope(*tree.scope, LocaleScopeRequest{"de"}), "de scope is stored");
    const LocaleScopeSettleResult settled = fixture.runtime.settle();
    expect(settled.dependents_dirtied == 2, "both measured dependents changed");
    expect(tree.child->dirty() == kPaintOnly,
           "Orders -> Auftra is same-width: Paint | Render only");
    expect(second->dirty() == kRelayout,
           "Orders -> Bestellungen is wider: Layout | Paint | Render");
    expect(fixture.runtime.text(*tree.child, "orders.short") == "Auftra",
           "the dependent reads the new subtree translation");
}

// An app locale change reaches unscoped nodes and scopes that inherit (empty locale); a pinned
// scope keeps its own locale and stays clean.
void app_locale_change_reaches_inherited_scopes_only() {
    ScopeFixture fixture;
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    Node* unscoped = &root->add_child(std::make_unique<Node>(2));
    Node* inherited_root = &root->add_child(std::make_unique<Node>(3));
    Node* inherited_child = &inherited_root->add_child(std::make_unique<Node>(4));
    Node* pinned_root = &root->add_child(std::make_unique<Node>(5));
    Node* pinned_child = &pinned_root->add_child(std::make_unique<Node>(6));
    for (Node* node : {unscoped, inherited_child, pinned_child}) {
        expect(fixture.runtime.attach_dependent(*node, nullptr), "a dependent attaches");
    }
    expect(
        fixture.runtime.set_scope(*inherited_root, LocaleScopeRequest{"", LocaleDirection::Auto}),
        "the inheriting scope is stored");
    expect(fixture.runtime.set_scope(*pinned_root, LocaleScopeRequest{"en", LocaleDirection::Auto}),
           "the pinned scope is stored");
    (void)fixture.runtime.settle();
    root->clear_subtree_dirty(Dirty::All);

    expect(fixture.harness.service.change_language("de"), "the app switches to de");
    const LocaleScopeSettleResult switched = fixture.runtime.settle();
    expect(switched.app_changed &&
               switched.app_direction == tessera::appfw::TextDirection::LeftToRight,
           "the app locale change is reported");
    expect(switched.scopes_changed == 1, "only the inheriting scope changed");
    expect(switched.dependents_dirtied == 2,
           "the unscoped and inherited dependents are dirtied, the pinned one is not");
    expect(unscoped->dirty() == kLocaleTextDirty && inherited_child->dirty() == kLocaleTextDirty,
           "both changed dependents carry the text mask");
    expect(pinned_child->dirty() == Dirty::Clean, "the pinned subtree is unchanged");
    expect(fixture.runtime.resolve(*pinned_child).tag == "en", "the pinned scope still serves en");

    root->clear_subtree_dirty(Dirty::All);
    expect(fixture.harness.service.change_language("ar"), "the app switches to ar");
    const LocaleScopeSettleResult rtl = fixture.runtime.settle();
    expect(rtl.app_changed && rtl.app_direction == tessera::appfw::TextDirection::RightToLeft,
           "the app direction change is reported");
    expect(unscoped->dirty() == kLocaleDirectionDirty &&
               inherited_child->dirty() == kLocaleDirectionDirty,
           "a direction flip carries the full mask");
    expect(fixture.runtime.resolve(*inherited_child).direction ==
               tessera::appfw::TextDirection::RightToLeft,
           "the inherited scope follows the rtl app direction");
    expect(pinned_child->dirty() == Dirty::Clean, "the pinned ltr subtree stays clean");
}

// Unsupported scope tags fall back through the table, record one bounded diagnostic per request,
// and the accessors reject oversized/neutral inputs.
void unsupported_scope_locale_records_a_bounded_diagnostic() {
    ScopeFixture fixture;
    Tree tree;
    expect(fixture.runtime.set_scope(*tree.scope, LocaleScopeRequest{"zz"}),
           "an unsupported tag is still stored and falls back");
    (void)fixture.runtime.settle();
    const auto fallback = fixture.runtime.resolve(*tree.child);
    expect(fallback.tag == "en" && fallback.scoped,
           "the unsupported scope resolves to the default locale, never empty");
    expect(fallback.match == tessera::appfw::LocaleMatch::Fallback,
           "the match records the fallback step");
    expect(fixture.runtime.text(*tree.child, "orders.title") == "Orders",
           "the subtree shows the default locale text");
    auto diagnostics = fixture.runtime.diagnostics();
    expect(diagnostics.entries.size() == 1, "one fallback diagnostic is recorded");
    expect(diagnostics.entries[0].requested == "zz" && diagnostics.entries[0].resolved == "en" &&
               diagnostics.entries[0].match == tessera::appfw::LocaleMatch::Fallback,
           "the diagnostic names request and resolved tag");
    (void)fixture.runtime.settle();
    expect(fixture.runtime.diagnostics().entries.size() == 1,
           "an idle settle does not repeat the diagnostic");

    expect(fixture.runtime.set_scope(*tree.scope, LocaleScopeRequest{"de_DE"}),
           "a regional request inherits its language");
    (void)fixture.runtime.settle();
    expect(fixture.runtime.resolve(*tree.child).tag == "de" &&
               fixture.runtime.resolve(*tree.child).match == tessera::appfw::LocaleMatch::Language,
           "de_DE resolves through the language step");
    expect(fixture.runtime.diagnostics().entries.size() == 1,
           "the language step is not a diagnostic");

    expect(!fixture.runtime.set_scope(*tree.scope, LocaleScopeRequest{std::string(200, 'x')}),
           "an oversized request is refused");
    expect(fixture.runtime.set_scope(*tree.scope, LocaleScopeRequest{"ar", LocaleDirection::Auto}),
           "the request can recover from an unsupported one");
    const LocaleScopeSettleResult reconnected = fixture.runtime.settle();
    expect(!reconnected.app_changed, "scope changes do not report an app change");
}

} // namespace

int run_scope_tests() {
    const int before = g_failures;
    a_scope_resolves_for_one_subtree();
    nested_scopes_shadow_and_inherit();
    a_locale_change_marks_only_dependents();
    measured_dependents_classify_paint_vs_layout();
    app_locale_change_reaches_inherited_scopes_only();
    unsupported_scope_locale_records_a_bounded_diagnostic();
    return g_failures - before;
}

} // namespace i18n_test
