// SPDX-License-Identifier: MIT
//
// ADR-165 slice 0: what rows whose key never returns cost. A keyed list parks a removed row, with
// its component instance, for the key's return (ADR-095). A field array never reuses a row key, so
// this cycles append and remove and checks that the parked rows stay bounded: the live heap stops
// growing once the age bound (`kParkedRowsMaxAge` passes) is reached.

#include "RowsPage.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/scene/list_reconcile.hpp"
#include "tessera/ui/scene/node.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>

namespace {

std::atomic<std::size_t> g_live_bytes{0};
constexpr std::size_t kHeader = alignof(std::max_align_t);

} // namespace

// The replaceable unaligned forms; over-aligned allocations keep the default pair, so they are not
// counted and never mixed with these.
void* operator new(std::size_t size) {
    void* block = std::malloc(size + kHeader);
    if (block == nullptr) {
        throw std::bad_alloc();
    }
    *static_cast<std::size_t*>(block) = size;
    g_live_bytes.fetch_add(size, std::memory_order_relaxed);
    return static_cast<std::byte*>(block) + kHeader;
}
void operator delete(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    void* block = static_cast<std::byte*>(pointer) - kHeader;
    g_live_bytes.fetch_sub(*static_cast<std::size_t*>(block), std::memory_order_relaxed);
    std::free(block);
}
void operator delete(void* pointer, std::size_t) noexcept {
    operator delete(pointer);
}
void* operator new[](std::size_t size) {
    return operator new(size);
}
void operator delete[](void* pointer) noexcept {
    operator delete(pointer);
}
void operator delete[](void* pointer, std::size_t) noexcept {
    operator delete(pointer);
}
// The nothrow forms too: a sanitizer supplies its own, which would not carry the header.
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return operator new(size);
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}
void* operator new[](std::size_t size, const std::nothrow_t& tag) noexcept {
    return operator new(size, tag);
}
void operator delete(void* pointer, const std::nothrow_t&) noexcept {
    operator delete(pointer);
}
void operator delete[](void* pointer, const std::nothrow_t&) noexcept {
    operator delete(pointer);
}

namespace {

namespace testing = tessera::testing;
namespace ui = tessera::ui;

constexpr std::uint64_t kAppend = 3001;
constexpr std::uint64_t kSwap = 3003;
constexpr std::uint64_t kDropFirst = 3005;

class RowsApp final : public testing::TestApp {
public:
    void build_scene() override {
        mount(page_);
    }

private:
    rowinstances::RowsPage page_;
};

void activate(RowsApp& app, std::uint64_t id) {
    ui::Node* button = app.find(id);
    testing::expect(button != nullptr, "the list button exists");
    if (button != nullptr) {
        ui::Event event;
        event.type = ui::EventType::Click;
        (void)ui::dispatch_event_to(*button, event);
        (void)app.settle();
    }
}

// One append and one removal: the list keeps three rows and parks one more per list.
void cycle(RowsApp& app, int count) {
    for (int i = 0; i < count; ++i) {
        activate(app, kAppend);
        activate(app, kDropFirst);
    }
}

} // namespace

int main() {
    RowsApp app;
    app.build();
    const std::size_t at_start = g_live_bytes.load();
    // Two passes a cycle, so the age bound is reached after half as many cycles.
    constexpr int kWarmup = static_cast<int>(ui::kParkedRowsMaxAge);
    cycle(app, kWarmup);
    const std::size_t warm = g_live_bytes.load();
    cycle(app, 4 * kWarmup);
    const std::size_t late = g_live_bytes.load();
    testing::out() << "row_memory: start " << at_start << " B, after " << kWarmup << " cycles "
                   << warm << " B, after " << 5 * kWarmup << " cycles " << late << " B\n";
    testing::expect(warm > at_start, "removed rows are parked");
    // A leak of one parked row per cycle would add several megabytes here; key strings and ids
    // grow by a few digits.
    testing::expect(late < warm + (warm - at_start) / 8, "the heap stops growing");

    // Passes that remove nothing age every parked row out: only then is the memory returned. A
    // list that stops changing keeps its parked rows.
    for (std::uint64_t pass = 0; pass <= ui::kParkedRowsMaxAge; ++pass) {
        activate(app, kSwap);
    }
    const std::size_t aged = g_live_bytes.load();
    // A removal parks one row per list every second pass, so the table held this many.
    constexpr std::size_t kParked = 2 * (ui::kParkedRowsMaxAge / 2);
    testing::out() << "row_memory: aged out " << aged << " B, about " << (late - aged) / kParked
                   << " B for each parked row\n";
    testing::expect(aged + (late - aged) / 2 < late, "parked rows are released by age");
    if (testing::failures() != 0) {
        testing::err() << testing::failures() << " failure(s)\n";
        return 1;
    }
    return 0;
}
