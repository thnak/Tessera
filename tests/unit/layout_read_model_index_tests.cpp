// SPDX-License-Identifier: MIT
//
// LayoutReadModel keeps its boxes in tree order and an id index that is patched, not re-sorted,
// when one run of the tree changed. This replays random edits (insert a run, remove a run, move a
// run, rewrite a box) and checks every id against a reference after each publish, including ids
// that are gone, and that a publish of an unchanged tree changes no answer.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <random>
#include <unordered_set>
#include <vector>

namespace {

namespace layout = tessera::ui::layout;
using tessera::ui::Node;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition && failures++ < 10) {
        tessera::testing::err() << "FAIL: " << message << "\n";
    }
}

// The box of id `id` at revision `rev`: x encodes the id and y the revision, so a stale or
// misplaced answer is visible.
layout::LayoutBox box_of(std::uint64_t id, int rev) {
    return layout::LayoutBox{id, {static_cast<float>(id), static_cast<float>(rev), 10.0f, 10.0f}};
}

layout::LayoutResult result_of(const std::vector<std::uint64_t>& order, int rev) {
    layout::LayoutResult result;
    for (std::uint64_t id : order) {
        result.boxes.push_back(box_of(id, rev));
    }
    return result;
}

void verify(const layout::LayoutReadModel& model, const std::vector<std::uint64_t>& order, int rev,
            const std::unordered_set<std::uint64_t>& universe) {
    check(model.size() == order.size(), "size matches the published tree");
    std::unordered_set<std::uint64_t> present(order.begin(), order.end());
    for (std::uint64_t id : universe) {
        Node node(id);
        const auto info = model.find(node);
        if (present.count(id) != 0) {
            check(info.has_value(), "a published id is found");
            if (info) {
                check(info->border_box.x == static_cast<float>(id) &&
                          info->border_box.y == static_cast<float>(rev),
                      "the found box is this id's box at this revision");
            }
        } else {
            check(!info.has_value(), "an id that left the tree is not found");
        }
    }
}

void random_edits(std::uint32_t seed, std::size_t start_size, int rounds) {
    std::mt19937 rng(seed);
    std::vector<std::uint64_t> order;
    std::unordered_set<std::uint64_t> universe;
    std::uint64_t next_id = 1;
    // Ids are deliberately not in tree order: the point of the index.
    for (std::size_t i = 0; i < start_size; ++i) {
        const std::uint64_t id = (next_id++ * 7919u) % 1000003u + 1;
        order.push_back(id);
        universe.insert(id);
    }
    layout::LayoutReadModel model;
    int rev = 0;
    model.publish(result_of(order, rev), 1.0f);
    verify(model, order, rev, universe);
    for (int round = 0; round < rounds; ++round) {
        ++rev;
        const std::size_t n = order.size();
        switch (rng() % 5) {
        case 0: { // insert a run
            const std::size_t at = n == 0 ? 0 : rng() % (n + 1);
            const std::size_t count = 1 + rng() % 4;
            for (std::size_t i = 0; i < count; ++i) {
                const std::uint64_t id = (next_id++ * 7919u) % 1000003u + 1;
                if (universe.count(id) != 0 &&
                    std::find(order.begin(), order.end(), id) != order.end()) {
                    continue;
                }
                universe.insert(id);
                order.insert(order.begin() + static_cast<std::ptrdiff_t>(at), id);
            }
            break;
        }
        case 1: { // remove a run
            if (n == 0) {
                break;
            }
            const std::size_t at = rng() % n;
            const std::size_t count = std::min<std::size_t>(1 + rng() % 4, n - at);
            order.erase(order.begin() + static_cast<std::ptrdiff_t>(at),
                        order.begin() + static_cast<std::ptrdiff_t>(at + count));
            break;
        }
        case 2: { // move a node to another place
            if (n < 2) {
                break;
            }
            const std::size_t from = rng() % n;
            const std::uint64_t id = order[from];
            order.erase(order.begin() + static_cast<std::ptrdiff_t>(from));
            order.insert(order.begin() + static_cast<std::ptrdiff_t>(rng() % (order.size() + 1)),
                         id);
            break;
        }
        case 3: // same tree, new boxes
            break;
        default: { // replace the whole tree (too large a run: the rebuild path)
            std::shuffle(order.begin(), order.end(), rng);
            break;
        }
        }
        model.publish(result_of(order, rev), 1.0f);
        verify(model, order, rev, universe);
    }
}

} // namespace

int main() {
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {
        random_edits(seed, 300, 60);
    }
    random_edits(99, 0, 40);     // from an empty tree
    random_edits(100, 2000, 20); // runs far larger than the patch limit appear after a shuffle
    if (failures != 0) {
        tessera::testing::err() << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
