// SPDX-License-Identifier: MIT

// CSS counters (issue #1005, docs/design/counters.md): the value grammar, the scope walk
// (`counter-reset`/`counter-set`/`counter-increment`, shadowing, following-sibling scope) and the
// `content` substitution of `counter()`/`counters()`.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"
#include "tessera/ui/style/text/counters.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace style = tessera::ui::style;
using tessera::ui::Node;
using tessera::ui::NodeId;

int failures = 0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "counters: " << message << "\n";
        ++failures;
    }
    return condition;
}

std::string resolve(style::SceneStyleTree& tree, const style::CompiledStyleSheet& sheet,
                    const Node& node, std::string_view content) {
    const auto text = tree.resolve_marker_content(sheet, node, content);
    return text.has_value() ? *text : std::string("<unresolved>");
}

void test_grammar() {
    using style::parse_counter_values;
    const auto simple = parse_counter_values("chapter");
    expect(simple && simple->size() == 1 && (*simple)[0].name == "chapter" &&
               /*explicit=*/!(*simple)[0].explicit_value,
           "a bare name carries no explicit value");
    const auto numbers = parse_counter_values("chapter 2 section -1");
    expect(numbers && numbers->size() == 2 && (*numbers)[0].value == 2 &&
               (*numbers)[0].explicit_value && (*numbers)[1].name == "section" &&
               (*numbers)[1].value == -1,
           "pairs take an optional integer");
    expect(!parse_counter_values("2"), "a number where a name belongs is rejected");
    expect(!parse_counter_values("none 2"), "none cannot start a pair");
    const auto none = parse_counter_values("none");
    expect(none && none->empty(), "none is the empty list");
}

void test_content_functions() {
    using style::CounterInstance;
    const std::vector<CounterInstance> stack = {
        {std::string("c"), 1, 0}, {std::string("other"), 7, 0}, {std::string("c"), 2, 1}};
    const style::SnapshotLookup lookup(stack);
    expect(style::resolve_content("'item '", lookup).value_or("") == "item ",
           "a plain string resolves to itself");
    expect(style::resolve_content("counter(c)", lookup).value_or("") == "2",
           "counter() takes the innermost value");
    expect(style::resolve_content("counter(c, upper-roman)", lookup).value_or("") == "II",
           "counter() honours a style argument");
    expect(style::resolve_content("counters(c, '.')", lookup).value_or("") == "1.2",
           "counters() joins the path outermost first");
    expect(style::resolve_content("counter(missing)", lookup).value_or("") == "0",
           "a missing counter is zero, as CSS says");
    expect(style::resolve_content("none", lookup).value_or("x").empty(),
           "none resolves to no text");
    expect(!style::resolve_content("normal", lookup), "normal is not an override");
    expect(!style::resolve_content("attr(data-x)", lookup), "attr() is unsupported");
    expect(style::is_supported_content("'a' counter(c)"), "strings and functions combine");
    expect(!style::is_supported_content("open-quote"), "quote keywords are rejected");
}

struct Scene {
    std::unique_ptr<Node> root;
    std::vector<Node*> nodes;

    explicit Scene(std::string_view css) {
        root = std::make_unique<Node>(1);
        root->set_class_name("root");
        const auto prepared = style::prepare_stylesheet(css);
        sheet = std::make_unique<style::CompiledStyleSheet>(prepared, style::Origin::Author);
    }

    Node& add(std::string_view classes) {
        auto child = std::make_unique<Node>(static_cast<NodeId>(nodes.size() + 2));
        child->set_class_name(classes);
        Node& ref = root->add_child(std::move(child));
        nodes.push_back(&ref);
        return ref;
    }

    Node& add_to(Node& parent, std::string_view classes) {
        auto child = std::make_unique<Node>(static_cast<NodeId>(nodes.size() + 2));
        child->set_class_name(classes);
        Node& ref = parent.add_child(std::move(child));
        nodes.push_back(&ref);
        return ref;
    }

    std::string content(const Node& node, std::string_view value) {
        if (!tree) {
            tree = std::make_unique<style::SceneStyleTree>(*root);
        }
        return resolve(*tree, *sheet, node, value);
    }

    std::unique_ptr<style::CompiledStyleSheet> sheet;
    std::unique_ptr<style::SceneStyleTree> tree;
};

void test_increment_sequence() {
    Scene scene(".root { counter-reset: item; } .a { counter-increment: item; }");
    Node& first = scene.add("a");
    Node& second = scene.add("a");
    Node& third = scene.add("a");
    expect(scene.content(first, "counter(item)") == "1", "the first increment is one");
    expect(scene.content(second, "counter(item)") == "2", "the value flows to the next sibling");
    expect(scene.content(third, "counter(item)") == "3", "and keeps counting");
}

void test_reset_value_and_increment_step() {
    Scene scene(".root { counter-reset: item 10; } .a { counter-increment: item 2; }");
    Node& first = scene.add("a");
    Node& second = scene.add("a");
    expect(scene.content(first, "counter(item)") == "12", "reset sets the start, increment adds");
    expect(scene.content(second, "counter(item)") == "14", "the step repeats");
}

void test_counter_set() {
    Scene scene(".root { counter-reset: item 5; } .a { counter-set: item 20; } "
                ".b { counter-increment: item; }");
    Node& first = scene.add("a b");
    expect(scene.content(first, "counter(item)") == "21",
           "counter-set overrides the reset before the increment");
}

void test_nested_shadowing() {
    Scene scene(".root { counter-reset: section; } .child { counter-reset: section; } "
                ".inner { counter-increment: section; } .sibling { counter-increment: section; }");
    Node& child = scene.add("child");
    Node& inner = scene.add_to(child, "inner");
    Node& sibling = scene.add("sibling");
    expect(scene.content(inner, "counter(section)") == "1",
           "the inner counter shadows the outer one");
    expect(scene.content(sibling, "counter(section)") == "2",
           "a reset's counter is in scope for its following siblings, so they increment it");
}

void test_counters_path() {
    Scene scene(
        ".root { counter-reset: c 1; } .l1 { counter-reset: c 2; } .l2 { counter-reset: c 3; }");
    Node& first = scene.add("l1");
    Node& second = scene.add_to(first, "l2");
    expect(scene.content(second, "counters(c, '.')") == "1.2.3",
           "counters() joins every in-scope instance");
    expect(scene.content(second, "counter(c)") == "3", "counter() takes the innermost");
}

void test_reset_scope_reaches_following_siblings() {
    Scene scene(
        ".root { counter-reset: c 5; } .a { counter-reset: c 5; } .b { counter-increment: c; }");
    Node& scoped = scene.add("a");
    Node& after = scene.add("b");
    expect(scene.content(scoped, "counter(c)") == "5", "a reset creates the nested counter");
    expect(scene.content(after, "counter(c)") == "6",
           "the reset is in scope for the following sibling");
}

void test_styles() {
    Scene scene(".root { counter-reset: c 4; } .a { counter-increment: c 5; }");
    Node& item = scene.add("a");
    expect(scene.content(item, "counter(c, upper-roman)") == "IX", "roman formatting");
    expect(scene.content(item, "counter(c, lower-alpha)") == "i", "alphabetic formatting");
    expect(scene.content(item, "'(' counter(c) ')'") == "(9)", "string pieces concatenate");
}

void test_no_counters_regression() {
    // A sheet with no counter or content feature caches no snapshots, so the resolver refuses and
    // paint falls back to `list-style-type` (the pre-#1005 path).
    Scene scene(".root { color: red; }");
    Node& item = scene.add("a");
    expect(scene.content(item, "counter(c)") == "<unresolved>",
           "a sheet without counters resolves nothing");
}

} // namespace

int main() {
    test_grammar();
    test_content_functions();
    test_increment_sequence();
    test_reset_value_and_increment_step();
    test_counter_set();
    test_nested_shadowing();
    test_counters_path();
    test_reset_scope_reaches_following_siblings();
    test_styles();
    test_no_counters_regression();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
