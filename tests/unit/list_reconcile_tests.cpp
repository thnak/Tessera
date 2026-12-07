// SPDX-License-Identifier: MIT
//
// ListKeyIndex hands out slots exactly as a scan of the previous table in slot order would: the
// lowest unclaimed slot with an equal key, duplicates included.

#include "tessera/ui/scene/list_reconcile.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

using tessera::ui::ListKeyIndex;
using tessera::ui::ListKeySet;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "list_reconcile: " << message << "\n";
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
    for (std::size_t i = 0; i < tessera::ui::kParkedRowsMax + 10; ++i) {
        parked.park("row" + std::to_string(i), static_cast<int>(i));
    }
    ok = expect(parked.size() == tessera::ui::kParkedRowsMax, "the parked rows are bounded") && ok;
    ok = expect(!parked.take("row0", value) && !parked.take("row9", value),
                "the oldest rows were dropped first") &&
         ok;
    ok = expect(parked.take("row10", value) && value == 10, "the newest rows are kept") && ok;
    // Rows taken and parked again must not grow the bookkeeping without bound.
    for (std::size_t i = 0; i < 10 * tessera::ui::kParkedRowsMax; ++i) {
        parked.park("churn", static_cast<int>(i));
        ok = parked.take("churn", value) && ok;
    }
    ok = expect(parked.size() == tessera::ui::kParkedRowsMax - 1,
                "churn leaves the parked set alone") &&
         ok;
    return ok ? 0 : 1;
}
