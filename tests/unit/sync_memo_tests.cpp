// SPDX-License-Identifier: MIT
//
// SyncMemo's walk bracket: `sweep` drops exactly the entries the walk did not touch, and a walk
// that touched every entry skips the scan without keeping anything stale.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/computed/sync_memo.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <string>

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::SceneStyleTree;
using tessera::ui::style::SyncMemo;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "sync_memo: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    Node root(1);
    root.set_class_name("card");
    const auto sheet = compile_stylesheet(".card { width: 10px; }");
    SceneStyleTree tree(root);
    tree.begin_memo();
    const auto& style = tree.resolve(sheet, root);

    SyncMemo memo;
    memo.begin();
    memo.put(1, style);
    memo.put(2, style);
    memo.sweep();

    // A walk that touches both entries (one by hit, one by put over an existing entry) keeps both.
    memo.begin();
    bool ok = expect(memo.hit(1, style), "entry 1 hits");
    memo.put(2, style);
    memo.sweep();
    memo.begin();
    ok = expect(memo.hit(1, style) && memo.hit(2, style), "a full walk keeps every entry") && ok;
    memo.sweep();

    // A walk that skips entry 2 (a removed node) drops it; a node reusing the id must not hit.
    memo.begin();
    ok = expect(memo.hit(1, style), "entry 1 still hits") && ok;
    memo.sweep();
    memo.begin();
    ok = expect(!memo.hit(2, style), "the untouched entry was swept") && ok;
    ok = expect(memo.hit(1, style), "the touched entry survived the sweep") && ok;
    memo.sweep();

    // A hit that fails (a different box) does not count as a touch: the stale entry goes.
    memo.begin();
    ok = expect(!memo.hit(1, style, 5.0F, 5.0F), "a moved box misses") && ok;
    memo.sweep();
    memo.begin();
    ok = expect(!memo.hit(1, style), "a missed, unreplaced entry was swept") && ok;

    // Many entries: the table grows past its first capacity and a sweep keeps exactly the touched
    // half, with every survivor still found afterwards.
    {
        constexpr tessera::ui::NodeId kCount = 5000;
        memo.begin();
        for (tessera::ui::NodeId id = 100; id < 100 + kCount; ++id) {
            memo.put(id, style);
        }
        memo.sweep();
        memo.begin();
        bool all_hit = true;
        for (tessera::ui::NodeId id = 100; id < 100 + kCount; ++id) {
            all_hit = (id % 2 == 0 ? memo.hit(id, style) : true) && all_hit;
        }
        ok = expect(all_hit, "every entry of a grown table hits") && ok;
        memo.sweep();
        memo.begin();
        bool halves = true;
        for (tessera::ui::NodeId id = 100; id < 100 + kCount; ++id) {
            halves = (memo.hit(id, style) == (id % 2 == 0)) && halves;
        }
        ok = expect(halves, "a sweep keeps the touched half and drops the rest") && ok;
        // The dropped ids can be put again after the rebuild.
        memo.sweep();
        memo.begin();
        memo.put(101, style);
        ok = expect(memo.hit(101, style), "a dropped id is accepted again") && ok;
    }
    // Scoped walks only (a scrolling virtual list): every walk brings new rows, none sweeps. The
    // table stays bounded by the rows of the last walks, not by every row ever shown.
    {
        constexpr tessera::ui::NodeId kRows = 40;
        constexpr tessera::ui::NodeId kWalks = 2000;
        SyncMemo scrolled;
        tessera::ui::NodeId next = 1;
        for (tessera::ui::NodeId walk = 0; walk < kWalks; ++walk) {
            scrolled.begin();
            for (tessera::ui::NodeId row = 0; row < kRows; ++row) {
                scrolled.put(next++, style);
            }
        }
        ok = expect(scrolled.capacity() <= 4 * kRows * SyncMemo::kKeptWalks,
                    "destroyed rows leave a memo that is never swept") &&
             ok;
        ok = expect(scrolled.hit(next - 1, style), "a recent row is still memoized") && ok;
        ok = expect(!scrolled.hit(1, style), "an old row is gone") && ok;
    }
    return ok ? 0 : 1;
}
