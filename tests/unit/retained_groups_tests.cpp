// SPDX-License-Identifier: MIT
//
// The cache-line groups of a retained layout node (src/ui/layout/layout_retained_groups.hpp).
//
// What is checked: (1) the layout facts - every group is one aligned 64-byte line, the auxiliary
// block is the five of them in order, and a pool slot is the 64-byte core followed by that block;
// (2) a round trip - every field written through its group reads back, writing one group never
// touches the bytes of another, and a released slot comes back with every group at its default;
// (3) behaviour - a randomized tree (seeded, so deterministic) laid out through the retained tree
// gives the boxes of the from-scratch oracle, on the first pass and after edits.

#include "layout_cold.hpp"
#include "layout_retained.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace tessera::ui::layout;
using namespace tessera::ui::layout::detail;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "retained_groups: " << message << "\n";
    }
    return condition;
}

// The groups that hold plain data are trivially copyable, so their bytes can be compared.
static_assert(std::is_trivially_copyable_v<RetainedWalk> &&
              std::is_trivially_copyable_v<RetainedBox>);

template<class T> std::vector<unsigned char> bytes_of(const T& value) {
    std::vector<unsigned char> out(sizeof(T));
    std::memcpy(out.data(), &value, sizeof(T));
    return out;
}

bool pool_round_trip() {
    bool ok = true;
    RetainedNodePool pool;
    RetainedNode* node = pool.acquire();
    const auto address = reinterpret_cast<std::uintptr_t>(node);
    const auto aux = reinterpret_cast<std::uintptr_t>(node->aux);
    ok = expect(address % 64 == 0, "the slot starts on a cache line") && ok;
    ok = expect(aux == address + 64, "the groups start on the line right behind the core") && ok;
    ok = expect(reinterpret_cast<std::uintptr_t>(&node->aux->walk) == aux &&
                    reinterpret_cast<std::uintptr_t>(&node->aux->box) == aux + 64 &&
                    reinterpret_cast<std::uintptr_t>(&node->aux->text) == aux + 128 &&
                    reinterpret_cast<std::uintptr_t>(&node->aux->style) == aux + 192 &&
                    reinterpret_cast<std::uintptr_t>(&node->aux->lists) == aux + 256,
                "one group per line, in order") &&
         ok;

    RetainedAux& a = *node->aux;
    const auto box_before = bytes_of(a.box);
    a.walk.style_digest = 7;
    a.walk.bulk_mark = 8;
    a.walk.visited = 9;
    a.walk.subtree_signature = 10;
    a.walk.desired_slot = 11;
    a.walk.order = -3;
    a.walk.grid = true;
    a.walk.text_wrap = true;
    a.walk.shape_changed = true;
    ok = expect(bytes_of(a.box) == box_before,
                "writing the walk group leaves the box group alone") &&
         ok;
    const auto walk_after = bytes_of(a.walk);

    a.box.box_valid = true;
    a.box.box_left = 1.5f;
    a.box.box_width = 2.5f;
    a.box.fit_generation = 99;
    ok = expect(bytes_of(a.walk) == walk_after,
                "writing the box group leaves the walk group alone") &&
         ok;
    a.text.text = "retained text";
    a.text.pad_left = 4.0f;
    a.lists.grid_signature = 5;
    a.lists.desired.push_back(node);
    ok = expect(a.walk.style_digest == 7 && a.walk.bulk_mark == 8 && a.walk.visited == 9 &&
                    a.walk.subtree_signature == 10 && a.walk.desired_slot == 11 &&
                    a.walk.order == -3 && a.walk.grid && a.walk.text_wrap && a.walk.shape_changed,
                "every walk field reads back") &&
         ok;
    ok = expect(a.box.box_valid && a.box.box_left == 1.5f && a.box.box_width == 2.5f &&
                    a.box.fit_generation == 99,
                "every box field reads back") &&
         ok;
    ok = expect(a.text.text == "retained text" && a.text.pad_left == 4.0f &&
                    a.lists.grid_signature == 5 && a.lists.desired.size() == 1,
                "the text and lists groups read back") &&
         ok;

    node->id = 42;
    pool.release(node);
    RetainedNode* again = pool.acquire();
    ok = expect(again == node, "a released slot is reused") && ok;
    const RetainedAux& r = *again->aux;
    ok = expect(again->id == 0 && again->first_box == RetainedNode::kNoBox &&
                    again->children.empty(),
                "the core is reset") &&
         ok;
    ok = expect(r.walk.style_digest == 0 && r.walk.visited == 0 && r.walk.order == 0 &&
                    !r.walk.grid && !r.walk.shape_changed && r.walk.desired_slot == UINT32_MAX,
                "the walk group is reset") &&
         ok;
    ok = expect(!r.box.box_valid && r.box.box_width == 0.0f && r.box.fit_generation == 0,
                "the box group is reset") &&
         ok;
    ok = expect(r.text.text.empty() && r.text.pad_left == 0.0f && r.lists.desired.empty() &&
                    r.lists.grid_signature == 0,
                "the text and lists groups are reset") &&
         ok;
    pool.release(again);
    return ok;
}

std::uint64_t g_state = 0x9E3779B97F4A7C15ull;
std::uint32_t next(std::uint32_t bound) {
    g_state = g_state * 6364136223846793005ull + 1442695040888963407ull;
    return static_cast<std::uint32_t>(g_state >> 33) % bound;
}

ComputedStyle style(std::initializer_list<std::pair<const char*, std::string>> values) {
    ComputedStyle result;
    for (const auto& [property, value] : values) {
        result.set(property, value);
    }
    return result;
}

LayoutInput random_tree(std::uint64_t& id, int depth) {
    LayoutInput node;
    node.id = id++;
    const bool leaf = depth == 0 || next(4) == 0;
    if (leaf && next(2) == 0) {
        node.style = style({{"width", std::to_string(20 + next(60)) + "px"}});
        node.set_text(std::string(1 + next(40), 'a' + static_cast<char>(next(20))));
        return node;
    }
    node.style = style({{"display", "flex"},
                        {"flex-direction", next(2) == 0 ? "row" : "column"},
                        {"padding", std::to_string(next(8)) + "px"},
                        {"width", std::to_string(60 + next(200)) + "px"}});
    if (leaf) {
        node.style.set("height", std::to_string(10 + next(40)) + "px");
        return node;
    }
    const std::uint32_t kids = 1 + next(5);
    for (std::uint32_t i = 0; i < kids; ++i) {
        node.children.push_back(random_tree(id, depth - 1));
    }
    return node;
}

bool same_boxes(const LayoutResult& a, const LayoutResult& b, const char* what) {
    if (a.boxes.size() != b.boxes.size()) {
        tessera::testing::err() << "retained_groups: " << what << ": box count\n";
        return false;
    }
    for (std::size_t i = 0; i < a.boxes.size(); ++i) {
        const LayoutBox& l = a.boxes[i];
        const LayoutBox& r = b.boxes[i];
        if (l.id != r.id || std::abs(l.bounds.x - r.bounds.x) > 0.01f ||
            std::abs(l.bounds.y - r.bounds.y) > 0.01f ||
            std::abs(l.bounds.width - r.bounds.width) > 0.01f ||
            std::abs(l.bounds.height - r.bounds.height) > 0.01f) {
            tessera::testing::err()
                << "retained_groups: " << what << ": box " << i << " id " << l.id << "\n";
            return false;
        }
    }
    return true;
}

bool randomized_trees() {
    bool ok = true;
    const LayoutViewport viewport{600.0f, 400.0f};
    const auto measurer = std::make_shared<tessera::ui::text::StubTextMeasurer>();
    tessera::ui::text::TextMeasureCache cache(measurer, 64);
    for (int round = 0; round < 40; ++round) {
        RetainedTree tree;
        std::uint64_t id = 1;
        LayoutInput root = random_tree(id, 4);
        for (int edit = 0; edit < 4; ++edit) {
            const LayoutResult retained = tree.layout(root, viewport, cache);
            const LayoutResult cold = layout_cold(root, viewport, viewport.width, viewport.height,
                                                  cache, /*as_grid_item=*/false);
            ok = same_boxes(retained, cold, "random tree") && ok;
            // An edit: a fresh child under the root, or a changed width on the first child.
            if (next(2) == 0) {
                root.children.push_back(random_tree(id, 2));
            } else if (!root.children.empty()) {
                root.children.front().style.set("width", std::to_string(40 + next(120)) + "px");
            }
        }
    }
    return ok;
}

} // namespace

int main() {
    bool ok = pool_round_trip();
    ok = randomized_trees() && ok;
    if (ok) {
        tessera::testing::out() << "retained_groups: ok (walk " << sizeof(RetainedWalk) << ", box "
                                << sizeof(RetainedBox) << ", text " << sizeof(RetainedText)
                                << ", style " << sizeof(RetainedStyle) << ", lists "
                                << sizeof(RetainedLists) << ", aux " << sizeof(RetainedAux)
                                << ")\n";
    }
    return ok ? 0 : 1;
}
