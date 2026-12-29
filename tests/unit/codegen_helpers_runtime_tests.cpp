// SPDX-License-Identifier: MIT
//
// Pure project helpers end to end (ADR-128): `Report.g.hpp` is generated from a component that
// imports `utils/format.ts` (codegen_helpers_emit). The expected values below are what the
// TypeScript source computes, so this proves the inlined C++ keeps its meaning: declared parameter
// and return types convert as a call would, early returns pick the same branch, and nested calls
// see their own arguments.

#include "Report.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string_view>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

struct Rig {
    demo::Report report;
    tessera::ui::Node root{900};

    Rig() {
        report.build(root);
    }

    bool click(std::size_t index) {
        tessera::ui::Event event;
        event.type = tessera::ui::EventType::Click;
        if (root.children().empty() || root.children()[0]->children().size() <= index) {
            return false;
        }
        const bool handled = root.children()[0]->children()[index]->run_event_bindings(event) == 1;
        report.update();
        return handled;
    }
};

void test_helpers_in_handler_arguments() {
    Rig rig;
    for (std::size_t index = 0; index < 8; ++index) {
        check(rig.click(index), "the view has a click binding");
    }
    // count is 7.
    check(rig.report.price() == "$86.38", "formatPrice(8638, \"$\")");
    check(rig.report.half() == 3.5F, "ratio(7, 2) divides as float, as its parameters declare");
    check(rig.report.whole() == 3.0F, "quotient(7, 2) divides ints and returns a float");
    check(rig.report.clamped() == 100700, "clampCount takes each branch: 0, 7, 10");
    check(rig.report.noun() == "one file,no dirs", "plural(1) and plural(0)");
    check(rig.report.who() == "AL", "initials goes through the unexported helper");
    check(rig.report.longest() == 2, "countLong filters with its own callback");
    check(rig.report.nested() == 64, "twice(twice(twice(8)))");
}

void test_a_helper_follows_the_state() {
    Rig rig;
    check(rig.click(8), "count up");
    check(rig.click(4), "the noun view");
    check(rig.report.noun() == "some files,one dir", "count 8: plural(2) and plural(1)");
}

} // namespace

int main() {
    test_helpers_in_handler_arguments();
    test_a_helper_follows_the_state();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen helpers runtime tests passed\n";
    return 0;
}
