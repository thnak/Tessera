// SPDX-License-Identifier: MIT
//
// SyncMemo's walk bracket: `sweep` drops exactly the entries the walk did not touch, and a walk
// that touched every entry skips the scan without keeping anything stale.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/scene_style.hpp"
#include "tessera/ui/style/sync_memo.hpp"

#include <iostream>
#include <string>

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::SceneStyleTree;
using tessera::ui::style::SyncMemo;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "sync_memo: " << message << "\n";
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
    return ok ? 0 : 1;
}
