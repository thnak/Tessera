// SPDX-License-Identifier: MIT
//
// ElementKind (include/tessera/ui/scene/element_kind.hpp): the engine's names have stable
// constants, every other name is interned once, the empty name is "no kind", an over-long name is
// cut, the table is bounded, and concurrent interning agrees on one id per name. No GPU.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/node.hpp"

#include <atomic>
#include <cstddef>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

using tessera::ui::ElementKind;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void test_builtin_constants() {
    check(ElementKind{}.empty() && ElementKind{}.name().empty(), "default is no kind");
    check(ElementKind::named("") == ElementKind{}, "the empty name is no kind");
    check(ElementKind::named("View") == ElementKind::View, "View resolves to its constant");
    check(ElementKind::named("TextInput") == ElementKind::TextInput, "TextInput constant");
    check(ElementKind::Button.name() == "Button", "a constant keeps its name");
    check(ElementKind::View != ElementKind::Text, "constants differ");
    check(ElementKind::Text == std::string_view("Text"), "compares to its name");
    check(!ElementKind::Text.empty(), "a builtin is not empty");
}

void test_custom_names_are_interned() {
    const ElementKind first = ElementKind::named("Gauge");
    const ElementKind again = ElementKind::named(std::string("Gauge"));
    check(first == again, "the same name is the same kind, whatever owns the characters");
    check(first.id() > tessera::ui::kBuiltinElementKinds, "a custom id is above the builtins");
    check(first.name() == "Gauge", "a custom kind keeps its name");
    check(ElementKind::named("Meter") != first, "different names differ");
    std::string scratch = "Dial";
    const ElementKind dial = ElementKind::named(scratch);
    scratch = "overwritten";
    check(dial.name() == "Dial", "the table owns its copy of the name");
}

void test_long_name_is_cut() {
    const std::string long_name(ElementKind::kMaxNameBytes + 40, 'k');
    const ElementKind kind = ElementKind::named(long_name);
    check(kind.name().size() == ElementKind::kMaxNameBytes, "an over-long name is cut");
    check(ElementKind::named(long_name) == kind, "the cut name interns once");
}

void test_node_round_trip() {
    tessera::ui::Node node(1);
    check(node.element_kind().empty(), "a new node has no kind");
    node.set_element_kind("Button");
    check(node.element_kind() == ElementKind::Button, "set by name reads back as the constant");
    node.set_element_kind(ElementKind::Scroll);
    check(node.element_kind() == "Scroll", "set by kind reads back by name");
    node.set_element_kind(std::string_view{});
    check(node.element_kind().empty(), "clearing gives no kind");
}

void test_concurrent_interning() {
    constexpr int kThreads = 8;
    constexpr int kNames = 64;
    std::vector<std::vector<ElementKind::Id>> seen(kThreads);
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&seen, t] {
            for (int n = 0; n < kNames; ++n) {
                seen[static_cast<std::size_t>(t)].push_back(
                    ElementKind::named("race-" + std::to_string(n)).id());
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    bool agree = true;
    for (int t = 1; t < kThreads; ++t) {
        agree = agree && seen[static_cast<std::size_t>(t)] == seen[0];
    }
    check(agree, "every thread got the same id for the same name");
    check(ElementKind::named("race-7").name() == "race-7", "an id interned by a thread reads back");
}

// Last on purpose: it fills the process-wide table.
void test_table_is_bounded() {
    ElementKind last;
    for (int n = 0; n < static_cast<int>(ElementKind::kMaxDynamic) + 8; ++n) {
        last = ElementKind::named("fill-" + std::to_string(n));
    }
    check(last.empty(), "a full table answers no kind instead of growing");
    check(ElementKind::named("Gauge") == ElementKind::named("Gauge"),
          "a known name still resolves when the table is full");
    check(ElementKind::named("View") == ElementKind::View, "a builtin never needs a slot");
}

} // namespace

int main() {
    test_builtin_constants();
    test_custom_names_are_interned();
    test_long_name_is_cut();
    test_node_round_trip();
    test_concurrent_interning();
    test_table_is_bounded();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "element_kind tests passed\n";
    return 0;
}
