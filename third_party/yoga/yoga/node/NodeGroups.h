/*
 * Tessera local patch (sixteenth, slice 2): the cache-line groups of a yoga::Node.
 *
 * A node is seven 64-byte groups, placed by access pattern, not one 448-byte object:
 *
 *   group 0  NodeHotGroup    at the node address (YGNodeRef): tree links, computed position and size,
 *                            dirty flags. What a visit of a clean child reads: one line.
 *   group 1  NodeFlexGroup   what the flex loop reads for a child it does visit: flex and size style,
 *                            resolved size, flex basis scratch, the cache stamp.
 *   group 2  NodeEdgesGroup  margin, padding, border style handles.
 *   group 3  NodeRareGroup   callbacks, the lazy measurement block, position insets and gaps.
 *   group 4  NodeBoxGroup    the box results: measured size, margin, border, padding, direction.
 *   group 5  NodeCacheGroup  the layout cache entries.
 *   group 6  NodeConfigGroup the style value pool, context, config, node type, contents count.
 *
 * Address math. Nodes live in 64 KB blocks aligned to 64 KB (NodeArena.cpp). A block holds
 * kNodeBlockSlots slots of each group in seven parallel arrays, group k's array starting k *
 * kNodeGroupStride bytes after group 0's, so the slot of node n in group k is
 *
 *   n + k * kNodeGroupStride          (a compile-time constant offset, no table, no lookup)
 *
 * for every node, because a node's slot index is the same in every array. A block is
 * 146 * 7 * 64 = 65 408 bytes, leaving 128 unused. Nodes exist only in the arena: the constructor
 * refuses an address the arena did not just hand out.
 */

#pragma once

#include <cstddef>

#include <yoga/node/role/NodeCallbacks.h>
#include <yoga/node/role/NodeContext.h>
#include <yoga/node/role/NodeDirtyState.h>
#include <yoga/node/role/NodeFlexState.h>
#include <yoga/node/role/NodeLayoutBox.h>
#include <yoga/node/role/NodeLayoutResult.h>
#include <yoga/node/role/NodeMeasureCache.h>
#include <yoga/node/role/NodeMeasureOverflow.h>
#include <yoga/node/role/NodeMeasureStamp.h>
#include <yoga/node/role/NodeResolvedSize.h>
#include <yoga/node/role/NodeTreeLinks.h>
#include <yoga/style/StyleValuePool.h>
#include <yoga/style/role/NodeStyleBox.h>
#include <yoga/style/role/NodeStyleFlex.h>
#include <yoga/style/role/NodeStyleInsets.h>
#include <yoga/style/role/NodeStyleSize.h>

namespace facebook::yoga {

namespace detail {

// One group's line. MSVC builds with iterator debugging (Debug: _ITERATOR_DEBUG_LEVEL 2) add a proxy
// pointer to every std::vector, which pushes NodeTreeLinks to 40 bytes and the hot group past 64;
// those builds use 128-byte lines (twice the node memory, debug only). Every other build, and every
// release build, keeps the one-cache-line layout this file is about.
#if defined(_MSC_VER) && defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL != 0
inline constexpr std::size_t kNodeLine = 128;
#else
inline constexpr std::size_t kNodeLine = 64;
#endif
inline constexpr std::size_t kNodeGroupCount = 7;
inline constexpr std::size_t kNodeBlockBytes = 64 * 1024;
inline constexpr std::size_t kNodeBlockSlots = kNodeBlockBytes / (kNodeGroupCount * kNodeLine);
inline constexpr std::size_t kNodeGroupStride = kNodeBlockSlots * kNodeLine;
// What one node costs in the arena: its seven lines.
inline constexpr std::size_t kNodeBytes = kNodeGroupCount * kNodeLine;

} // namespace detail

// MSVC C4324 ("structure was padded due to alignment specifier") describes the intent here: a group
// that uses 54 of its 64 bytes is padded to the line on purpose (the repo's TESSERA_CACHE_LINE_BEGIN
// does the same; yoga does not include repo headers, so the pragma is spelled out).
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4324)
#endif

struct alignas(detail::kNodeLine) NodeHotGroup {
  static constexpr std::size_t kIndex = 0;
  NodeTreeLinks links;
  NodeLayoutResult result;
  NodeDirtyState dirty;
};

struct alignas(detail::kNodeLine) NodeFlexGroup {
  static constexpr std::size_t kIndex = 1;
  NodeStyleFlex flex;
  NodeStyleSize size;
  NodeResolvedSize resolved;
  NodeFlexState flexState;
  NodeMeasureStamp stamp;
};

struct alignas(detail::kNodeLine) NodeEdgesGroup {
  static constexpr std::size_t kIndex = 2;
  NodeStyleBox box;
};

struct alignas(detail::kNodeLine) NodeRareGroup {
  static constexpr std::size_t kIndex = 3;
  NodeCallbacks callbacks;
  NodeMeasureOverflow overflow;
  NodeStyleInsets insets;
};

struct alignas(detail::kNodeLine) NodeBoxGroup {
  static constexpr std::size_t kIndex = 4;
  NodeLayoutBox box;
};

struct alignas(detail::kNodeLine) NodeCacheGroup {
  static constexpr std::size_t kIndex = 5;
  NodeMeasureCache cache;
};

struct alignas(detail::kNodeLine) NodeConfigGroup {
  static constexpr std::size_t kIndex = 6;
  StyleValuePool pool;
  NodeContext ctx;
};

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

static_assert(sizeof(NodeHotGroup) == detail::kNodeLine && sizeof(NodeFlexGroup) == detail::kNodeLine &&
              sizeof(NodeEdgesGroup) == detail::kNodeLine && sizeof(NodeRareGroup) == detail::kNodeLine &&
              sizeof(NodeBoxGroup) == detail::kNodeLine && sizeof(NodeCacheGroup) == detail::kNodeLine &&
              sizeof(NodeConfigGroup) == detail::kNodeLine, "a node group is exactly one line");
static_assert(detail::kNodeBlockSlots * detail::kNodeBytes <= detail::kNodeBlockBytes,
              "the seven arrays of a block fit it");

// Group `G` of the node whose group 0 is at `hot`.
template <class G>
inline G& nodeGroup(void* hot) {
  return *reinterpret_cast<G*>(static_cast<char*>(hot) + G::kIndex * detail::kNodeGroupStride);
}

} // namespace facebook::yoga
