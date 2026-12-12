// SPDX-License-Identifier: MIT
//
// Large-list churn (Campaign Phase 1, audit P2/issue #1450): what one keyed-list `sync` costs in
// allocations at N = 1 000 / 10 000 rows, on the four shapes a filter/search-heavy app actually
// makes --
//
//   noop          the same table re-applied (the key/order hash must short-circuit)
//   park_restore  the odd rows are filtered out, then restored under the same keys (the
//                 ParkedRows revive path: subtrees, hashes and instance state come back)
//   fresh_restore the same filter, then restored under NEW keys (every row rebuilt; the old rows
//                 park and age out -- the no-parking ceiling the park floor/peak bound applies to)
//   one_changed   one row's content changes under the same keys (the content-hash memo target)
//
// There is no runtime "list sync" API to call: the keyed reconcile exists only as the code the
// compiler emits into a generated component (`apply_list_<n>` in src/compiler/codegen/src/
// emit_list.cpp, with the park/revive branches of emit_item_instances.cpp). This probe is that
// emission, instantiated by hand over the same runtime pieces it names -- `ui::ListKeyIndex`,
// `ui::ListKeySet`, `ui::ParkedRows` and `Node` add/insert/remove -- with one deliberate
// simplification: a row is a node with one text child, and the content hash is FNV-1a over the
// row's text (`ui::effect_hash`, the hash the generated apply_item pass compares). The scenario
// shapes (table moves, detach-from-the-back, park in slot order, revive-or-build per key) are the
// generated ones, line for line where it matters; what is NOT modelled is per-item component
// instances (mount/detach calls), which exist only when the template instantiates a child
// component, and style/layout/paint (those are frame_alloc_probe's rows).
//
// Counting is the replaced global `operator new` of frame_alloc_probe/alloc_per_frame_tests,
// switched on only around each measured sync. Reported `allocs`/`bytes` are deterministic and
// asserted (an unchanged key list must cost exactly the order-hash pass: zero); the wall times are
// trend-only medians over repeats, printed never gated.
//
// Usage: list_churn_probe [--quick]   Output: one `name=value` row per (shape, N).

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "list_churn_scene.hpp"
#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/ui/scene/component_lifecycle.hpp"
#include "tessera/ui/scene/list_reconcile.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace {

bool g_counting = false;
std::size_t g_allocations = 0;
std::size_t g_bytes = 0;

void count(std::size_t size) {
    if (g_counting) {
        ++g_allocations;
        g_bytes += size;
    }
}

} // namespace

void* operator new(std::size_t size) {
    count(size);
    if (void* p = std::malloc(size == 0 ? 1 : size)) {
        return p;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    count(size);
    return tessera::detail::aligned_allocate(size, alignment);
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}
// The nothrow forms are replaced too: libstdc++'s std::stable_sort takes its scratch buffer from
// `new (std::nothrow)`. Left to the default, that buffer comes from the sanitizer's allocator and
// is released by the malloc/free delete above, an alloc-dealloc mismatch under ASan.
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    count(size);
    return std::malloc(size == 0 ? 1 : size);
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    count(size);
    return std::malloc(size == 0 ? 1 : size);
}
void* operator new[](std::size_t size) {
    return ::operator new(size);
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete[](void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept {
    std::free(p);
}

namespace list_churn {

// A measured sync: allocations/bytes, wall microseconds, and the counters the sync moved.
struct SyncRun {
    std::size_t allocs = 0;
    std::size_t bytes = 0;
    double us = 0.0;
    std::size_t rebuilt = 0;
    std::size_t reused = 0;
    std::size_t parked = 0;
    std::size_t revived = 0;
    std::size_t content_changes = 0;
};

SyncRun measured_sync(KeyedList& list, Node& parent, const std::vector<Item>& source) {
    SyncRun run;
    const std::size_t before_rebuilt = list.rebuilt_rows;
    const std::size_t before_reused = list.reused_rows;
    const std::size_t before_parked = list.parked_rows;
    const std::size_t before_revived = list.revived_rows;
    const std::size_t before_changes = list.content_changes;
    g_allocations = 0;
    g_bytes = 0;
    g_counting = true;
    const auto t0 = std::chrono::steady_clock::now();
    list.sync(parent, source);
    const auto t1 = std::chrono::steady_clock::now();
    g_counting = false;
    run.allocs = g_allocations;
    run.bytes = g_bytes;
    run.us = std::chrono::duration<double, std::micro>(t1 - t0).count();
    run.rebuilt = list.rebuilt_rows - before_rebuilt;
    run.reused = list.reused_rows - before_reused;
    run.parked = list.parked_rows - before_parked;
    run.revived = list.revived_rows - before_revived;
    run.content_changes = list.content_changes - before_changes;
    return run;
}

double median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

std::vector<Item> make_items(std::size_t count, const char* key_prefix, const char* text_prefix) {
    std::vector<Item> items;
    items.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        items.push_back(Item{std::string(key_prefix) + std::to_string(i),
                             std::string(text_prefix) + "row " + std::to_string(i)});
    }
    return items;
}

std::vector<Item> even_items(const std::vector<Item>& items) {
    std::vector<Item> kept;
    kept.reserve(items.size() / 2);
    for (std::size_t i = 0; i < items.size(); i += 2) {
        kept.push_back(items[i]);
    }
    return kept;
}

bool expect(bool condition, const char* what) {
    if (!condition) {
        std::fprintf(stderr, "list_churn_probe: FAIL %s\n", what);
    }
    return condition;
}

struct RowResult {
    const char* shape = "";
    std::size_t n = 0;
    std::size_t allocs = 0;
    std::size_t bytes = 0;
    double median_us = 0.0;
    std::size_t rebuilt = 0;
    std::size_t reused = 0;
    std::size_t parked = 0;
    std::size_t revived = 0;
    std::size_t content_changes = 0;
    bool ok = true;
};

// Run one shape `repeats` times on a fresh list (each repeat re-seeds the same starting table, so
// the counters are comparable), then print one row. The first sync result is asserted; later
// repeats only feed the time median.
RowResult run_shape(const char* shape, std::size_t n, int repeats) {
    RowResult result;
    result.shape = shape;
    result.n = n;
    bool first = true;
    std::vector<double> times;
    for (int repeat = 0; repeat < repeats; ++repeat) {
        Node root(1);
        KeyedList list(n);
        const std::vector<Item> full = make_items(n, "key-", "Item ");
        list.sync(root, full); // seed (unmeasured)
        const std::vector<Item> evens = even_items(full);

        SyncRun measured;
        if (std::strcmp(shape, "noop") == 0) {
            measured = measured_sync(list, root, full);
            result.ok = expect(measured.allocs == 0 && measured.bytes == 0,
                               "noop sync allocates nothing") &&
                        result.ok;
            result.ok = expect(measured.rebuilt == 0 && measured.parked == 0 &&
                                   measured.revived == 0 && measured.content_changes == 0,
                               "noop sync touches nothing") &&
                        result.ok;
        } else if (std::strcmp(shape, "park_restore") == 0) {
            (void)measured_sync(list, root, evens); // the filter (not the measured sync)
            measured = measured_sync(list, root, full);
            result.ok = expect(measured.revived == n / 2 && measured.rebuilt == 0,
                               "parked rows revive, none rebuilt") &&
                        result.ok;
            result.ok =
                expect(list.parked_count() == 0, "restore drains the parked table") && result.ok;
        } else if (std::strcmp(shape, "fresh_restore") == 0) {
            (void)measured_sync(list, root, evens);
            const std::vector<Item> fresh = make_items(n, "new-", "Item ");
            measured = measured_sync(list, root, fresh);
            // Every row is a new key: nothing reuses, nothing revives, and the bound follows the
            // live peak (N), so the N/2 evens parked by the filter are all still held.
            result.ok = expect(measured.rebuilt == n && measured.revived == 0,
                               "fresh restore rebuilds every row") &&
                        result.ok;
            result.ok = expect(measured.parked == n / 2, "old evens park on the fresh restore") &&
                        result.ok;
        } else if (std::strcmp(shape, "one_changed") == 0) {
            std::vector<Item> changed = full;
            changed[n / 2].text = "Item row CHANGED";
            measured = measured_sync(list, root, changed);
            result.ok = expect(measured.content_changes == 1 && measured.rebuilt == 0,
                               "one content change applies to one row") &&
                        result.ok;
        } else {
            result.ok = expect(false, "unknown shape") && result.ok;
        }
        result.ok = expect(list.count() == n, "list ends with N rows") && result.ok;
        if (first) {
            result.allocs = measured.allocs;
            result.bytes = measured.bytes;
            result.rebuilt = measured.rebuilt;
            result.reused = measured.reused;
            result.parked = measured.parked;
            result.revived = measured.revived;
            result.content_changes = measured.content_changes;
            first = false;
        }
        times.push_back(measured.us);
    }
    result.median_us = median(times);
    return result;
}

} // namespace list_churn

int main(int argc, char** argv) {
#if !defined(NDEBUG)
    // The budgets are uninstrumented Release numbers; a Debug build is a different claim, so the
    // check is skipped (CTest SKIP_RETURN_CODE) rather than failed -- the cpu_benchmark rule.
    (void)argc;
    (void)argv;
    std::printf("list_churn_probe: SKIP the budget is Release numbers and this is a Debug build\n");
    return 77;
#else
    const bool quick = argc > 1 && std::strcmp(argv[1], "--quick") == 0;
    const int repeats = quick ? 3 : 9;
    const std::size_t sizes[] = {1000, 10000};
    const char* shapes[] = {"noop", "park_restore", "fresh_restore", "one_changed"};
    bool ok = true;
    for (std::size_t n : sizes) {
        for (const char* shape : shapes) {
            const list_churn::RowResult row = list_churn::run_shape(shape, n, repeats);
            std::printf("list_churn shape=%s n=%zu allocs=%zu bytes=%zu rebuilt=%zu reused=%zu "
                        "parked=%zu revived=%zu content_changed=%zu median_us=%.1f\n",
                        row.shape, row.n, row.allocs, row.bytes, row.rebuilt, row.reused,
                        row.parked, row.revived, row.content_changes, row.median_us);
            ok = row.ok && ok;
        }
    }
    if (!ok) {
        std::fprintf(stderr, "list_churn_probe: FAILED\n");
        return 1;
    }
    std::printf("list_churn_probe: all rows within their deterministic expectations\n");
    return 0;
#endif
}
