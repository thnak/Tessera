// SPDX-License-Identifier: MIT
//
// SlotIndex (the style tree's node to slot table, ADR-089): random inserts, overwrites and erases
// against a reference map, including the backward-shift deletion that keeps probe runs intact and
// the "erase only while it still maps to this slot" rule that guards a reused address.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::style::SlotIndex;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "slot_index: " << message << "\n";
    }
    return condition;
}

struct Lcg {
    std::uint64_t state = 0x2545F4914F6CDD1Dull;
    std::uint32_t next(std::uint32_t bound) {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<std::uint32_t>((state >> 33) % bound);
    }
};

bool matches_reference(const SlotIndex& index, const std::vector<std::unique_ptr<Node>>& nodes,
                       const std::unordered_map<const Node*, std::size_t>& reference) {
    for (const auto& node : nodes) {
        const auto found = reference.find(node.get());
        const std::size_t want = found == reference.end() ? SlotIndex::kNone : found->second;
        if (index.get(node.get()) != want) {
            return false;
        }
    }
    return true;
}

bool random_operations_match_a_reference() {
    constexpr std::size_t kNodes = 3000;
    std::vector<std::unique_ptr<Node>> nodes;
    for (std::size_t i = 0; i < kNodes; ++i) {
        nodes.push_back(std::make_unique<Node>(static_cast<tessera::ui::NodeId>(i + 1)));
    }
    SlotIndex index;
    std::unordered_map<const Node*, std::size_t> reference;
    Lcg rng;
    for (int step = 0; step < 40000; ++step) {
        const Node* node = nodes[rng.next(kNodes)].get();
        const std::uint32_t op = rng.next(10);
        if (op < 5) {
            const std::size_t slot = rng.next(1000000);
            index.set(node, slot);
            reference[node] = slot;
        } else if (op < 8) {
            const auto found = reference.find(node);
            // The right slot erases; a stale slot must leave the entry alone.
            if (found != reference.end() && rng.next(2) == 0) {
                index.erase_if(node, found->second + 1);
            } else if (found != reference.end()) {
                index.erase_if(node, found->second);
                reference.erase(found);
            } else {
                index.erase_if(node, 7);
            }
        } else if (index.get(node) !=
                   (reference.count(node) != 0 ? reference[node] : SlotIndex::kNone)) {
            return expect(false, "a lookup disagrees with the reference");
        }
        if (step % 4000 == 0 && !matches_reference(index, nodes, reference)) {
            return expect(false, "the table drifted from the reference");
        }
    }
    return expect(matches_reference(index, nodes, reference), "final state matches");
}

bool reserve_then_fill_and_drain() {
    constexpr std::size_t kNodes = 5000;
    std::vector<std::unique_ptr<Node>> nodes;
    for (std::size_t i = 0; i < kNodes; ++i) {
        nodes.push_back(std::make_unique<Node>(static_cast<tessera::ui::NodeId>(i + 1)));
    }
    SlotIndex index;
    index.reserve(kNodes);
    for (std::size_t i = 0; i < kNodes; ++i) {
        index.set(nodes[i].get(), i);
    }
    for (std::size_t i = 0; i < kNodes; ++i) {
        if (!expect(index.get(nodes[i].get()) == i, "every key is found after the fill")) {
            return false;
        }
    }
    for (std::size_t i = 0; i < kNodes; i += 2) {
        index.erase_if(nodes[i].get(), i);
    }
    for (std::size_t i = 0; i < kNodes; ++i) {
        const std::size_t want = i % 2 == 0 ? SlotIndex::kNone : i;
        if (!expect(index.get(nodes[i].get()) == want, "erasing half leaves the other half")) {
            return false;
        }
    }
    return expect(SlotIndex{}.get(nodes[0].get()) == SlotIndex::kNone,
                  "an empty table finds nothing");
}

} // namespace

int main() {
    bool ok = true;
    ok = random_operations_match_a_reference() && ok;
    ok = reserve_then_fill_and_drain() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "slot_index: ok\n";
    return 0;
}
