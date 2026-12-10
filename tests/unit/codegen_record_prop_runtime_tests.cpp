// SPDX-License-Identifier: MIT
//
// ADR-103 end to end: the headers `codegen_record_prop_emit` generated from two TSX files compile
// against the real component runtime, and an object literal (or an array of them) on a component
// reference reaches the child as the aggregate the callee declared.
//
// What it pins:
//   * a constant `options` and `series` reach the child with every field, nested record, optional
//     member (set and omitted), negative number and empty list intact;
//   * a dynamic `options` reads the caller's prop and state, and follows them;
//   * the child is woken only when the value differs: a refresh that rebuilds an equal record
//     runs the caller and nothing else, and a constant value is never rewritten.

#include "tessera/testing/err_stream.hpp"
#include "Dash.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <string_view>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

struct Fixture {
    demo::Dash page;
    ui::Node root{1000};
    ui::UpdateScheduler scheduler;

    Fixture() {
        page.build(root);
        page.mount();
        page.attach_scheduler(scheduler);
        page.child_2().attach_scheduler(scheduler);
        page.child_3().attach_scheduler(scheduler);
        scheduler.flush();
    }
    ~Fixture() {
        page.child_3().detach_scheduler(scheduler);
        page.child_2().detach_scheduler(scheduler);
        page.detach_scheduler(scheduler);
        page.unmount();
    }
};

void test_constant_record_and_list_reach_the_child() {
    Fixture f;
    const demo::Plot& fixed = f.page.child_2();
    const demo::gen::Options& options = fixed.options();
    check(options.ticks == 5 && !options.log, "scalar members arrive");
    check(options.colors.size() == 2 && options.colors[0] == "#fff" && options.colors[1] == "#000",
          "a list of strings arrives in order");
    check(options.axis.title == "Q", "a nested record arrives");
    check(options.axis.max.has_value() && *options.axis.max == 20.5, "a set optional arrives");
    check(!options.axis.min.has_value(), "an omitted optional stays empty");

    const auto& series = fixed.series();
    check(series.size() == 2, "an array of records arrives with both elements");
    if (series.size() == 2) {
        check(series[0].name == "A" && series[0].data.size() == 3 && series[0].data[0] == 10.0 &&
                  series[0].data[1] == -5.0 && series[0].data[2] == 20.5,
              "the data list keeps its order and the negative number");
        check(!series[0].hidden.has_value(), "an omitted optional of an element stays empty");
        check(series[1].name == "B" && series[1].data.empty() && series[1].hidden.value_or(false),
              "an empty list and a set optional arrive");
    }
}

void test_dynamic_record_follows_the_caller() {
    Fixture f;
    const demo::Plot& live = f.page.child_3();
    check(live.options().ticks == 0 && !live.options().log, "the initial caller values arrive");
    check(live.options().axis.min.has_value() && *live.options().axis.min == -1.0,
          "a constant member of a dynamic record arrives");

    f.page.set_log(true);
    const ui::UpdateFlushStats after_state = f.scheduler.flush();
    check(live.options().log, "a state change reaches the child");
    check(after_state.updated == 2, "only the caller and the live child ran after a state change");

    f.page.prop_top_ = 7;
    f.page.note_dirty(demo::gen::DashBase<demo::Dash>::kBit_prop_top_);
    f.page.schedule_update();
    f.scheduler.flush();
    check(live.options().ticks == 7, "a prop change reaches the child");
    check(live.options().log, "the earlier state is kept");
}

void test_equal_value_does_not_wake_the_child() {
    Fixture f;
    f.page.mark_all_dirty();
    f.page.schedule_update();
    const ui::UpdateFlushStats stats = f.scheduler.flush();
    check(stats.updated == 1, "an equal record and a constant record wake no child");
    check(f.scheduler.flush().updated == 0, "nothing is queued afterwards");
}

} // namespace

int main() {
    test_constant_record_and_list_reach_the_child();
    test_dynamic_record_follows_the_caller();
    test_equal_value_does_not_wake_the_child();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen record prop runtime tests passed\n";
    return 0;
}
