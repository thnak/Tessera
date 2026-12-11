// SPDX-License-Identifier: MIT
//
// The cache-line groups of a yoga::Node (third_party/yoga/yoga/node/NodeGroups.h, patch 16 slice
// 2): the node is seven aligned 64-byte groups, group 0 at the node address and the others at a
// constant distance from it, in the same 64 KB block. Checked here: the sizes (the repo gate), the
// address math for thousands of nodes (aligned, inside the block, never overlapping), that a slot
// reused after a free starts from defaults in every group, and that a node outside the arena is
// refused.

#include "tessera/testing/err_stream.hpp"
#include <tessera/detail/cache_line.hpp>

#include <cstdint>
#include <cstring>
#include <set>
#include <stdexcept>
#include <vector>

#include <yoga/Yoga.h>
#include <yoga/node/Node.h>
#include <yoga/node/NodeArena.h>

namespace {

using namespace facebook::yoga;

// MSVC iterator-debugging builds use 128-byte lines (NodeGroups.h, kNodeLine); the one-cache-line
// budget is a release-layout guarantee, checked by every other build.
#if !(defined(_MSC_VER) && defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0)
TESSERA_CACHE_LINE_SLAB_GROUP(NodeHotGroup);
TESSERA_CACHE_LINE_SLAB_GROUP(NodeFlexGroup);
TESSERA_CACHE_LINE_SLAB_GROUP(NodeEdgesGroup);
TESSERA_CACHE_LINE_SLAB_GROUP(NodeRareGroup);
TESSERA_CACHE_LINE_SLAB_GROUP(NodeBoxGroup);
TESSERA_CACHE_LINE_SLAB_GROUP(NodeCacheGroup);
TESSERA_CACHE_LINE_SLAB_GROUP(NodeConfigGroup);
static_assert(detail::kNodeBytes == 448, "seven lines per node, never eight");
#endif
static_assert(sizeof(Node) == detail::kNodeLine, "a Node is its hot group");
static_assert(detail::kNodeBlockSlots * detail::kNodeBytes <= detail::kNodeBlockBytes);

bool g_ok = true;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "yoga_node_groups: " << message << "\n";
        g_ok = false;
    }
}

template<class G> char* group_address(Node* node) {
    return reinterpret_cast<char*>(&nodeGroup<G>(node));
}

void address_math() {
    constexpr std::size_t kCount = 20000;
    std::vector<Node*> nodes;
    nodes.reserve(kCount);
    for (std::size_t i = 0; i < kCount; ++i) {
        nodes.push_back(resolveRef(YGNodeNew()));
    }
    std::set<std::uintptr_t> lines;
    bool aligned = true;
    bool same_block = true;
    bool arithmetic = true;
    bool in_range = true;
    for (Node* node : nodes) {
        const auto base = reinterpret_cast<std::uintptr_t>(node);
        const std::uintptr_t block = base & ~(detail::kNodeBlockBytes - 1);
        in_range = in_range && (base - block) / detail::kNodeLine < detail::kNodeBlockSlots;
        const char* addresses[] = {
            group_address<NodeHotGroup>(node),   group_address<NodeFlexGroup>(node),
            group_address<NodeEdgesGroup>(node), group_address<NodeRareGroup>(node),
            group_address<NodeBoxGroup>(node),   group_address<NodeCacheGroup>(node),
            group_address<NodeConfigGroup>(node)};
        for (std::size_t k = 0; k < detail::kNodeGroupCount; ++k) {
            const auto address = reinterpret_cast<std::uintptr_t>(addresses[k]);
            aligned = aligned && address % 64 == 0;
            same_block = same_block && (address & ~(detail::kNodeBlockBytes - 1)) == block;
            arithmetic = arithmetic && address == base + k * detail::kNodeGroupStride;
            lines.insert(address);
        }
    }
    expect(aligned, "every group of every node is on a cache line");
    expect(same_block, "every group is in the 64 KB block of its node");
    expect(arithmetic, "group k is at node + k * stride, no table");
    expect(in_range, "the node is a slot of the block's first array");
    expect(lines.size() == kCount * detail::kNodeGroupCount, "no two groups share a line");
    expect(group_address<NodeHotGroup>(nodes[0]) == reinterpret_cast<char*>(nodes[0]),
           "group 0 is the node address (the YGNodeRef is its identity)");
    // Group 0 is really the node's own memory: a write through the group is what the node reads.
    nodeGroup<NodeHotGroup>(nodes[0]).dirty.noAbsoluteBelow = true;
    expect(nodes[0]->noAbsoluteBelow(), "hot group aliasing");
    for (Node* node : nodes) {
        YGNodeFree(node);
    }
}

void dirty_a_node(Node* node) {
    YGNodeRef n = node;
    YGNodeStyleSetFlexDirection(n, YGFlexDirectionRow);
    YGNodeStyleSetWidth(n, 33.5f);
    YGNodeStyleSetMargin(n, YGEdgeLeft, 7.0f);
    YGNodeStyleSetPadding(n, YGEdgeTop, 7.0f);
    YGNodeStyleSetPosition(n, YGEdgeBottom, 7.0f);
    YGNodeStyleSetGap(n, YGGutterRow, 7.0f);
    node->setMeasureFunc([](YGNodeConstRef, float, YGMeasureMode, float, YGMeasureMode) {
        return YGSize{1.0f, 1.0f};
    });
    int token = 0;
    node->setContext(&token);
    node->setLayoutMargin(9.0f, PhysicalEdge::Left);
    node->setLayoutDimension(9.0f, Dimension::Width);
    node->setLayoutComputedFlexBasis(FloatOptional{9.0f});
    node->setLineIndex(9);
    node->processDimensions();
    auto layout = node->getLayout();
    for (uint32_t i = 0; i < LayoutResults::MaxCachedMeasurements; ++i) {
        layout.cachedMeasurementForWrite(i).availableWidth = 9.0f;
    }
    layout.setNextCachedMeasurementsIndex(9);
    layout.setConfigVersion(9);
    layout.cachedLayout().computedWidth = 9.0f;
    node->setSawInexactCall(true);
    node->setDirty(false);
}

bool is_default(Node* node, YGNodeRef reference) {
    Node* ref = resolveRef(reference);
    auto layout = node->getLayout();
    auto fresh = ref->getLayout();
    bool ok = true;
    const auto check = [&ok](bool condition, const char* what) {
        if (!condition) {
            tessera::testing::err() << "yoga_node_groups: not default: " << what << "\n";
            ok = false;
        }
    };
    check(node->style() == ref->style(), "style");
    check(!node->hasMeasureFunc(), "measure");
    check(node->getContext() == nullptr, "context");
    check(node->getNodeType() == NodeType::Default, "node type");
    check(node->isDirty() && node->getHasNewLayout() && node->styleChanged() &&
              node->childListChanged(),
          "dirty flags");
    check(!node->sawInexactCall() && !node->noAbsoluteBelow(), "inexact, absolute");
    check(node->getChildCount() == 0 && node->getOwner() == nullptr, "links");
    check(node->getContentsChildrenCount() == 0, "contents count");
    check(node->getLineIndex() == 0, "line index");
    check(node->getProcessedDimension(Dimension::Width).isUndefined(), "resolved size");
    check(layout.computedFlexBasis().isUndefined() && layout.computedFlexBasisGeneration() == 0,
          "flex basis");
    check(layout.generationCount() == 0 && layout.configVersion() == 0 &&
              layout.nextCachedMeasurementsIndex() == 0,
          "stamp");
    check(layout.margin(PhysicalEdge::Left) == 0.0f, "box margin");
    check(layout.cachedLayout().computedWidth == fresh.cachedLayout().computedWidth,
          "cached layout");
    check(layout.cachedMeasurement(15).availableWidth == fresh.cachedMeasurement(15).availableWidth,
          "overflow block");
    check(layout.direction() == fresh.direction() && !layout.hadOverflow(), "direction");
    check(layout.dimension(Dimension::Width) == fresh.dimension(Dimension::Width) ||
              (layout.dimension(Dimension::Width) != layout.dimension(Dimension::Width) &&
               fresh.dimension(Dimension::Width) != fresh.dimension(Dimension::Width)),
          "dimension (NaN is undefined)");
    return ok;
}

void slot_reuse() {
    YGNodeRef reference = YGNodeNew();
    Node* node = resolveRef(YGNodeNew());
    dirty_a_node(node);
    char* address = reinterpret_cast<char*>(node);
    YGNodeFree(node);
    // Poison groups 1 to 6 of the dead slot (group 0's first word is the arena's free-list link),
    // so a group the new node failed to construct would show it.
    for (std::size_t k = 1; k < detail::kNodeGroupCount; ++k) {
        std::memset(address + k * detail::kNodeGroupStride, 0xAB, detail::kNodeLine);
    }
    Node* reused = resolveRef(YGNodeNew());
    expect(reinterpret_cast<char*>(reused) == address, "a freed slot is the next one handed out");
    expect(is_default(reused, reference), "a reused slot starts from defaults in every group");
    YGNodeFree(reused);

    // reset() also returns every group to its defaults, in place.
    Node* again = resolveRef(YGNodeNew());
    dirty_a_node(again);
    again->reset();
    expect(is_default(again, reference), "reset restores every group in place");
    YGNodeFree(again);
    YGNodeFree(reference);
}

void outside_the_arena_is_refused() {
    bool refused = false;
    try {
        Node on_the_stack;
        (void)on_the_stack;
    } catch (const std::logic_error&) {
        refused = true;
    }
    expect(refused, "a Node outside the arena is refused with a message");
}

} // namespace

int main() {
    address_math();
    slot_reuse();
    outside_the_arena_is_refused();
    return g_ok ? 0 : 1;
}
