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
    return ok ? 0 : 1;
}
