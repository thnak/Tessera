// SPDX-License-Identifier: MIT
//
// The SDK half of React's state semantics (state_batch.hpp): what a cell, an updater and a hook see
// while a batch is open, what the outermost batch commits, and that a repeated batch allocates
// nothing.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/state_batch.hpp"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
std::size_t allocations = 0;
} // namespace

void* operator new(std::size_t size) {
    ++allocations;
    if (void* const memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}
void operator delete(void* memory) noexcept {
    std::free(memory);
}
void operator delete(void* memory, std::size_t) noexcept {
    std::free(memory);
}

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

struct Cells {
    int n = 0;
    std::string text = "old";
    std::vector<int> list;
    ui::DirtyMask<70> dirty;
    std::vector<int> log;

    void record_n() {
        log.push_back(n);
    }
};

void test_no_batch_applies_at_once() {
    Cells cells;
    ui::set_state(cells.n, cells.n + 1, cells.dirty, 0);
    ui::set_state(cells.n, cells.n + 1, cells.dirty, 0);
    check(cells.n == 2 && cells.dirty.test(0), "outside a batch a set is an assignment");
    ui::after_commit_call<&Cells::record_n>(&cells);
    check(cells.log == std::vector<int>{2}, "and a hook runs at once");
}

void test_batch_reads() {
    Cells cells;
    {
        const ui::StateBatch batch;
        ui::set_state(cells.n, cells.n + 1, cells.dirty, 69);
        ui::set_state(cells.n, cells.n + 1, cells.dirty, 69);
        ui::set_state(cells.text, "a string long enough to live on the heap", cells.dirty, 1);
        ui::set_state(cells.list, {1, 2}, cells.dirty, 2);
        check(cells.n == 0 && cells.text == "old" && cells.list.empty(),
              "the cells keep their rendered values");
        check(!cells.dirty.any(), "a render inside the batch does not consume the bits");
        check(ui::pending_state(cells.n) == 1, "the pending value is the last one set");
        {
            const ui::StateBatch nested;
            ui::set_state(cells.n, ui::pending_state(cells.n) + 1, cells.dirty, 69);
        }
        check(cells.n == 0, "a nested batch does not commit");
    }
    check(cells.n == 2 && cells.text.size() == 40 && cells.list.size() == 2, "all commit");
    check(cells.dirty.test(69) && cells.dirty.test(1) && cells.dirty.test(2) &&
              !cells.dirty.test(0),
          "with their dirty bits, in every word of the mask");
    check(ui::pending_state(cells.n) == 2, "after the batch the cell is the latest value");
}

void test_hooks() {
    Cells cells;
    {
        const ui::StateBatch batch;
        ui::after_commit_call<&Cells::record_n>(&cells);
        ui::set_state(cells.n, 7, cells.dirty, 0);
        ui::after_commit_call<&Cells::record_n>(&cells);
        check(cells.log.empty(), "a hook waits for the commit");
    }
    check(cells.log == std::vector<int>{7}, "and runs once, over the new values");
}

struct Chain {
    int n = 0;
    ui::DirtyMask<2> dirty;
    std::array<int, 2> seen{-1, -1};

    void first() {
        const ui::StateBatch batch;
        ui::set_state(n, n + 1, dirty, 0);
        ui::after_commit_call<&Chain::second>(this);
        seen[0] = n;
    }
    void second() {
        seen[1] = n;
    }
};

void test_hooks_may_batch() {
    Chain chain;
    {
        const ui::StateBatch batch;
        ui::after_commit_call<&Chain::first>(&chain);
    }
    check(chain.n == 1 && chain.seen == std::array{0, 1},
          "a hook's own batch commits before its hook");
}

void test_native_assign_wins() {
    Cells cells;
    {
        const ui::StateBatch batch;
        ui::set_state(cells.n, 5, cells.dirty, 0);
        check(!ui::assign_state(cells.n, 0, cells.dirty, 0), "an unchanged assign reports it");
        check(ui::assign_state(cells.n, 9, cells.dirty, 0) && cells.n == 9, "a plain assignment");
    }
    check(cells.n == 9, "replaces the pending write before it");
}

void test_destroyed_component() {
    Cells kept;
    {
        const ui::StateBatch batch;
        {
            Cells gone;
            ui::set_state(gone.text, std::string(100, 'x'), gone.dirty, 0);
            ui::after_commit_call<&Cells::record_n>(&gone);
            ui::set_state(kept.n, 1, kept.dirty, 0);
            ui::forget_state(&gone, sizeof(gone));
        }
    }
    check(kept.n == 1, "only the destroyed component's writes are dropped");
}

void test_exception() {
    Cells cells;
    try {
        const ui::StateBatch batch;
        ui::set_state(cells.n, 3, cells.dirty, 0);
        ui::after_commit_call<&Cells::record_n>(&cells);
        throw std::runtime_error("handler");
    } catch (const std::runtime_error&) {
    }
    check(cells.n == 3 && cells.log.empty(), "a throwing handler keeps its writes, not its hooks");
    check(!ui::state_batch_open(), "and closes the batch");
}

void bump(void* context, const ui::Event&) {
    auto* const cells = static_cast<Cells*>(context);
    ui::set_state(cells->n, cells->n + 1, cells->dirty, 0);
}

void test_dispatch_is_one_batch() {
    Cells cells;
    ui::Node root(1);
    auto child = std::make_unique<ui::Node>(2);
    ui::Node& target = *child;
    root.add_child(std::move(child));
    (void)root.bind_event(ui::EventType::Click, &bump, &cells);
    (void)target.bind_event(ui::EventType::Click, &bump, &cells);
    ui::Event event;
    event.type = ui::EventType::Click;
    (void)ui::dispatch_event_to(target, event);
    check(cells.n == 1, "two handlers of one event both start from the rendered value");
}

void test_steady_batch_allocates_nothing() {
    Cells cells;
    const auto round = [&cells] {
        const ui::StateBatch batch;
        ui::set_state(cells.n, cells.n + 1, cells.dirty, 0);
        ui::set_state(cells.n, ui::pending_state(cells.n) + 1, cells.dirty, 0);
        ui::after_commit(&cells, [](void*) {});
    };
    round();
    const std::size_t before = allocations;
    for (int i = 0; i < 100; ++i) {
        round();
    }
    check(allocations == before, "a repeated batch reuses its storage");
    check(cells.n == 202, "and still counts");
}

} // namespace

int main() {
    test_no_batch_applies_at_once();
    test_batch_reads();
    test_hooks();
    test_hooks_may_batch();
    test_native_assign_wins();
    test_destroyed_component();
    test_exception();
    test_dispatch_is_one_batch();
    test_steady_batch_allocates_nothing();
    return failures == 0 ? 0 : 1;
}
