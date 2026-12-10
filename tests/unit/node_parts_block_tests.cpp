// SPDX-License-Identifier: MIT

// The block behind `Node::parts_` (include/tessera/ui/scene/node_parts.hpp): one allocation of
// 64-byte slots, the identity slot always and four more stored on first use. Storing a slot
// reallocates the block and moves the others, so every insertion order is checked: each stored
// value must survive each later insertion, absent slots must read as defaults, and the block must
// be as large as its mask says.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node_parts.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace {

using tessera::ui::NodeDecor;
using tessera::ui::NodeMetadata;
using tessera::ui::NodeParts;
using tessera::ui::NodePlacement;
using tessera::ui::NodeScroll;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "node_parts_block: " << message << "\n";
    }
    return condition;
}

// Stores slot `which` (0 decor, 1 placement, 2 scroll, 3 attachments) and writes a value into it.
void store(NodeParts*& parts, int which) {
    switch (which) {
    case 0:
        NodeParts::ensure<NodeDecor>(parts).automation_id = 77;
        break;
    case 1:
        (void)NodeParts::ensure<NodePlacement>(parts).set_z_index(5);
        break;
    case 2:
        NodeParts::ensure<NodeScroll>(parts).set_content_size(30.0f, 40.0f);
        break;
    default:
        (void)NodeParts::ensure<NodeMetadata>(parts).set_aria("aria-label", "x");
        break;
    }
}

bool holds(const NodeParts& parts, int which) {
    switch (which) {
    case 0:
        return parts.find<NodeDecor>() != nullptr && parts.peek<NodeDecor>().automation_id == 77;
    case 1:
        return parts.find<NodePlacement>() != nullptr && parts.peek<NodePlacement>().z_index() == 5;
    case 2:
        return parts.find<NodeScroll>() != nullptr &&
               parts.peek<NodeScroll>().content_width() == 30.0f &&
               parts.peek<NodeScroll>().content_height() == 40.0f;
    default:
        return parts.find<NodeMetadata>() != nullptr &&
               parts.peek<NodeMetadata>().aria_attributes().size() == 1 &&
               parts.peek<NodeMetadata>().aria_attributes()[0].value == "x";
    }
}

bool every_insertion_order_keeps_every_value() {
    std::array<int, 4> order{0, 1, 2, 3};
    do {
        NodeParts* parts = NodeParts::create(42, 7);
        for (std::size_t step = 0; step < order.size(); ++step) {
            store(parts, order[step]);
            if (!expect(parts->identity().id == 42 && parts->identity().serial == 7,
                        "the identity survives a store")) {
                return false;
            }
            for (std::size_t seen = 0; seen <= step; ++seen) {
                if (!expect(holds(*parts, order[seen]), "a stored slot keeps its value")) {
                    return false;
                }
            }
            for (std::size_t later = step + 1; later < order.size(); ++later) {
                if (!expect(!holds(*parts, order[later]), "a slot not yet stored is absent")) {
                    return false;
                }
            }
            if (!expect(NodeParts::block_bytes(parts->identity().slots) ==
                            NodeParts::kSlotBytes * (step + 2),
                        "the block is one line per stored slot plus the identity")) {
                return false;
            }
        }
        NodeParts::destroy(parts);
    } while (std::next_permutation(order.begin(), order.end()));
    return true;
}

bool absent_slots_read_as_defaults() {
    NodeParts* parts = NodeParts::create(1, 1);
    const bool ok =
        expect(parts->find<NodeDecor>() == nullptr, "no decor yet") &&
        expect(parts->peek<NodeDecor>().role.empty(), "default decor has no role") &&
        expect(parts->peek<NodePlacement>().z_index() == 0, "default z-index is 0") &&
        expect(parts->peek<NodeScroll>().content_width() == 0.0f, "default scroll") &&
        expect(parts->peek<NodeMetadata>().aria_attributes().empty(), "default attach") &&
        expect(NodeParts::block_bytes(parts->identity().slots) == NodeParts::kSlotBytes,
               "a fresh block is the identity line");
    NodeParts::destroy(parts);
    return ok;
}

bool slots_are_cache_line_aligned() {
    NodeParts* parts = NodeParts::create(1, 1);
    (void)NodeParts::ensure<NodeScroll>(parts);
    (void)NodeParts::ensure<NodeDecor>(parts);
    (void)NodeParts::ensure<NodeMetadata>(parts);
    const auto base = reinterpret_cast<std::uintptr_t>(parts);
    const bool ok = expect(base % NodeParts::kSlotBytes == 0, "the block starts on a line") &&
                    expect((reinterpret_cast<std::uintptr_t>(parts->find<NodeDecor>()) - base) %
                                   NodeParts::kSlotBytes ==
                               0,
                           "decor starts on a line") &&
                    expect((reinterpret_cast<std::uintptr_t>(parts->find<NodeScroll>()) - base) %
                                   NodeParts::kSlotBytes ==
                               0,
                           "scroll starts on a line") &&
                    expect((reinterpret_cast<std::uintptr_t>(parts->find<NodeMetadata>()) - base) %
                                   NodeParts::kSlotBytes ==
                               0,
                           "attachments start on a line");
    NodeParts::destroy(parts);
    return ok;
}

} // namespace

int main() {
    if (!every_insertion_order_keeps_every_value()) {
        return 1;
    }
    if (!absent_slots_read_as_defaults()) {
        return 2;
    }
    if (!slots_are_cache_line_aligned()) {
        return 3;
    }
    return 0;
}
