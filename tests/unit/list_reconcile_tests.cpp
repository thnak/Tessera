// SPDX-License-Identifier: MIT
//
// ListKeyIndex hands out slots exactly as a scan of the previous table in slot order would: the
// lowest unclaimed slot with an equal key, duplicates included.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/list_reconcile.hpp"

#include <string>
#include <vector>

namespace {

using tessera::ui::ListKeyIndex;
using tessera::ui::ListKeySet;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "list_reconcile: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    const std::vector<std::string> keys = {"a", "b", "a", "c", "a"};
    ListKeyIndex index(keys);
    bool ok = expect(index.take("b") == 1, "b is slot 1");
    ok = expect(index.take("b") == ListKeyIndex::kNone, "b is claimed once") && ok;
    ok = expect(index.take("a") == 0, "first a is slot 0") && ok;
    ok = expect(index.take("a") == 2, "second a is slot 2") && ok;
    ok = expect(index.take("a") == 4, "third a is slot 4") && ok;
    ok = expect(index.take("a") == ListKeyIndex::kNone, "no fourth a") && ok;
    ok = expect(index.take("zz") == ListKeyIndex::kNone, "unknown key") && ok;
    ok = expect(index.take("c") == 3, "c is slot 3") && ok;

    const std::vector<std::string> none;
    ListKeyIndex empty(none);
    ok = expect(empty.take("a") == ListKeyIndex::kNone, "an empty table claims nothing") && ok;

    const std::vector<std::string> taken = {"x", "y"};
    ListKeySet seen(2);
    ok = expect(!seen.contains(taken[0]), "nothing seen yet") && ok;
    seen.add(taken[0]);
    ok = expect(seen.contains("x") && !seen.contains(taken[1]), "x seen, y not") && ok;

    // The flat tables behave the same at scale: a thousand keys, every other one duplicated,
    // claimed in slot order; and a set that is asked to hold more keys than it was sized for.
    {
        std::vector<std::string> many;
        for (int i = 0; i < 1000; ++i) {
            many.push_back("key" + std::to_string(i % 500));
        }
        ListKeyIndex big(many);
        bool in_order = true;
        for (int i = 0; i < 1000; ++i) {
            in_order =
                (big.take(many[static_cast<std::size_t>(i)]) == static_cast<std::size_t>(i)) &&
                in_order;
        }
        ok = expect(in_order, "duplicate keys are claimed in slot order") && ok;
        ok = expect(big.take("key7") == ListKeyIndex::kNone, "every slot was claimed once") && ok;

        ListKeySet grown(1);
        bool all_seen = true;
        for (const std::string& key : many) {
            grown.add(key);
        }
        for (const std::string& key : many) {
            all_seen = grown.contains(key) && all_seen;
        }
        ok = expect(all_seen && !grown.contains("absent") && !grown.contains(""),
                    "a set grows past its expected size") &&
             ok;
        ListKeySet empty_key(4);
        empty_key.add("");
        ok = expect(empty_key.contains(""), "the empty key is a key") && ok;
    }

    // ParkedRows (issue #1450): a parked row is handed back once, the oldest row goes first past
    // the bound, and a replaced key keeps only the newest row.
    tessera::ui::ParkedRows<int> parked;
    parked.park("k1", 1);
    parked.park("k2", 2);
    int value = 0;
    ok = expect(parked.take("k1", value) && value == 1, "a parked row comes back") && ok;
    ok = expect(!parked.take("k1", value), "a row comes back once") && ok;
    parked.park("k2", 22);
    ok = expect(parked.size() == 1 && parked.take("k2", value) && value == 22,
                "a replaced key keeps the newest row") &&
         ok;
    for (std::size_t i = 0; i < tessera::ui::kParkedRowsFloor + 10; ++i) {
        parked.park("row" + std::to_string(i), static_cast<int>(i));
    }
    ok =
        expect(parked.size() == tessera::ui::kParkedRowsFloor, "the parked rows are bounded") && ok;
    ok = expect(!parked.take("row0", value) && !parked.take("row9", value),
                "the oldest rows were dropped first") &&
         ok;
    ok = expect(parked.take("row10", value) && value == 10, "the newest rows are kept") && ok;
    // Rows taken and parked again must not grow the bookkeeping without bound.
    for (std::size_t i = 0; i < 10 * tessera::ui::kParkedRowsFloor; ++i) {
        parked.park("churn", static_cast<int>(i));
        ok = parked.take("churn", value) && ok;
    }
    ok = expect(parked.size() == tessera::ui::kParkedRowsFloor - 1,
                "churn leaves the parked set alone") &&
         ok;

    // The bound follows the live peak (ADR-095 Amendment 1): max(floor, peak), oldest first.
    constexpr std::size_t kFloor = tessera::ui::kParkedRowsFloor;
    {
        tessera::ui::ParkedRows<int> big;
        ok =
            expect(big.bound() == kFloor && big.peak_live() == 0, "an empty table has the floor") &&
            ok;
        big.begin_pass(100, 90);
        ok = expect(big.peak_live() == 100 && big.bound() == kFloor,
                    "a small peak keeps the floor") &&
             ok;
        big.begin_pass(3000, 0);
        ok = expect(big.peak_live() == 3000 && big.bound() == 3000, "the bound follows the peak") &&
             ok;
        for (int i = 0; i < 3000; ++i) {
            big.park("r" + std::to_string(i), i);
        }
        ok = expect(big.size() == 3000, "a search that hides every row retains them all") && ok;
        big.park("extra", -1);
        ok = expect(big.size() == 3000 && !big.take("r0", value) && big.take("r1", value) &&
                        value == 1 && big.take("extra", value),
                    "past the peak the oldest row goes first") &&
             ok;
        big.begin_pass(10, 10);
        ok = expect(big.peak_live() == 3000, "a later smaller pass does not lower the peak") && ok;
        for (int i = 0; i < 20000; ++i) {
            big.park("n" + std::to_string(i), i);
        }
        ok =
            expect(big.size() == 3000, "a churn through many keys never grows past the peak") && ok;
        // Revival after eviction misses: the caller builds the row again.
        ok = expect(!big.take("n0", value) && big.take("n19999", value) && value == 19999,
                    "an evicted key rebuilds, a retained one revives") &&
             ok;
    }
    {
        // Age rule: rows parked more than kParkedRowsMaxAge passes ago are destroyed.
        tessera::ui::ParkedRows<int> aged;
        aged.begin_pass(5, 5);
        aged.park("old", 1);
        for (std::uint64_t pass = 0; pass < tessera::ui::kParkedRowsMaxAge; ++pass) {
            aged.begin_pass(5, 5);
        }
        aged.park("young", 2);
        ok = expect(aged.size() == 2, "a row at the age limit is kept") && ok;
        aged.begin_pass(5, 5);
        ok = expect(aged.size() == 1 && !aged.take("old", value) && aged.take("young", value),
                    "a row past the age limit is destroyed, a younger one stays") &&
             ok;
        // A re-parked key is judged by its newest park, not the stale record.
        aged.park("k", 1);
        aged.begin_pass(5, 5);
        aged.park("k", 2);
        for (std::uint64_t pass = 0; pass < tessera::ui::kParkedRowsMaxAge; ++pass) {
            aged.begin_pass(5, 5);
        }
        ok = expect(aged.size() == 1 && aged.take("k", value) && value == 2,
                    "a replaced key ages from its newest park") &&
             ok;
        // Passes with nothing parked leave the table empty and bookkeeping empty.
        for (std::uint64_t pass = 0; pass < 10 * tessera::ui::kParkedRowsMaxAge; ++pass) {
            aged.begin_pass(5, 5);
        }
        ok = expect(aged.size() == 0, "idle passes keep an empty table empty") && ok;
    }
    return ok ? 0 : 1;
}
