/*
 * Tessera local patch: see NodeArena.h.
 */

#include <yoga/node/NodeArena.h>
#include <yoga/node/Node.h>

#include <cstdint>
#include <map>
#include <mutex>
#include <new>
#include <set>

#include <yoga/node/NodeGroups.h>

#if defined(__linux__)
#include <sys/mman.h>
#endif

namespace facebook::yoga::detail {

namespace {

constexpr std::size_t kSmallChunkBytes = kNodeBlockBytes;
constexpr std::size_t kHugeChunkBytes = 2 * 1024 * 1024;
// The first chunks stay small; a tree that fills them gets huge ones.
constexpr std::size_t kSmallChunks = 3;

struct Slot {
  Slot* next;
};

struct Chunk {
  char* base = nullptr;
  std::size_t bytes = 0;
  std::size_t slots = 0;
  std::size_t bump = 0; // slots handed out by bumping, never yet freed
  std::size_t live = 0;
  Slot* freeList = nullptr;
  bool inPartial = false;
  bool huge = false;

  bool full() const {
    return freeList == nullptr && bump == slots;
  }
};

// The slot of index `i` in a chunk: blocks are consecutive, each holds kNodeBlockSlots slots of
// group 0 at the start of the block (the other six arrays follow at kNodeGroupStride).
char* slotAddress(const Chunk& chunk, std::size_t i) {
  return chunk.base + (i / kNodeBlockSlots) * kNodeBlockBytes + (i % kNodeBlockSlots) * kNodeLine;
}

// The node most recently handed out on this thread, until a constructor claims it.
thread_local const void* pendingSlot = nullptr;

struct Arena {
  std::mutex mutex;
  std::map<std::uintptr_t, Chunk> chunks; // by base address; node-stable
  // Bases of the chunks with a free slot, in address order: allocation always takes the lowest, so
  // live nodes pack into as few chunks as the churn allows and the others empty out and go back.
  std::set<std::uintptr_t> partial;
  std::size_t created = 0;
  std::size_t live = 0;
  std::size_t peak = 0; // the most nodes live at once since the process started or the last reset
};

// Never destroyed: a static destructor elsewhere may still free a node after this one would run.
Arena& arena() {
  static Arena* instance = new Arena;
  return *instance;
}

Chunk* openChunk(Arena& a) {
  const bool huge = a.created >= kSmallChunks;
  const std::size_t bytes = huge ? kHugeChunkBytes : kSmallChunkBytes;
  const std::size_t align = huge ? kHugeChunkBytes : kNodeBlockBytes;
  char* base = static_cast<char*>(::operator new(bytes, std::align_val_t{align}));
#if defined(__linux__) && defined(MADV_HUGEPAGE)
  if (huge) {
    (void)madvise(base, bytes, MADV_HUGEPAGE);
  }
#endif
  ++a.created;
  Chunk chunk;
  chunk.base = base;
  chunk.bytes = bytes;
  chunk.slots = bytes / kNodeBlockBytes * kNodeBlockSlots;
  chunk.huge = huge;
  Chunk& stored = a.chunks.emplace(reinterpret_cast<std::uintptr_t>(base), chunk).first->second;
  stored.inPartial = true;
  a.partial.insert(reinterpret_cast<std::uintptr_t>(base));
  return &stored;
}

void releaseChunk(Arena& a, Chunk& chunk) {
  a.partial.erase(reinterpret_cast<std::uintptr_t>(chunk.base));
  char* base = chunk.base;
  const bool huge = chunk.huge;
  a.chunks.erase(reinterpret_cast<std::uintptr_t>(base));
  ::operator delete(
      base,
      std::align_val_t{huge ? kHugeChunkBytes : kNodeBlockBytes});
}

Chunk* chunkOf(Arena& a, void* node) {
  const auto address = reinterpret_cast<std::uintptr_t>(node);
  auto it = a.chunks.upper_bound(address);
  if (it == a.chunks.begin()) {
    return nullptr;
  }
  --it;
  Chunk& chunk = it->second;
  return address < it->first + chunk.bytes ? &chunk : nullptr;
}

} // namespace

void* allocateNode(std::size_t size) {
  if (size != sizeof(Node)) {
    return ::operator new(size);
  }
  static_assert(sizeof(Node) == kNodeLine, "a Node is its hot group; the other groups are in the arena");
  Arena& a = arena();
  const std::lock_guard<std::mutex> lock(a.mutex);
  Chunk* chunk = a.partial.empty() ? openChunk(a) : &a.chunks.find(*a.partial.begin())->second;
  void* slot;
  if (chunk->freeList != nullptr) {
    slot = chunk->freeList;
    chunk->freeList = chunk->freeList->next;
  } else {
    slot = slotAddress(*chunk, chunk->bump);
    ++chunk->bump;
  }
  ++chunk->live;
  ++a.live;
  if (a.live > a.peak) {
    a.peak = a.live;
  }
  if (chunk->full()) {
    a.partial.erase(reinterpret_cast<std::uintptr_t>(chunk->base));
    chunk->inPartial = false;
  }
  pendingSlot = slot;
  return slot;
}

bool claimNodeSlot(const void* node) noexcept {
  if (pendingSlot != node) {
    return false;
  }
  pendingSlot = nullptr;
  return true;
}

void deallocateNode(void* node, std::size_t size) noexcept {
  if (node == nullptr) {
    return;
  }
  if (size != sizeof(Node)) {
    ::operator delete(node);
    return;
  }
  Arena& a = arena();
  const std::lock_guard<std::mutex> lock(a.mutex);
  Chunk* chunk = chunkOf(a, node);
  if (chunk == nullptr) {
    return; // not ours; cannot happen for a Node allocated by Node::operator new
  }
  Slot* slot = static_cast<Slot*>(node);
  slot->next = chunk->freeList;
  chunk->freeList = slot;
  --chunk->live;
  --a.live;
  if (!chunk->inPartial) {
    chunk->inPartial = true;
    a.partial.insert(reinterpret_cast<std::uintptr_t>(chunk->base));
  }
  if (chunk->live == 0 && a.chunks.size() > 1) {
    releaseChunk(a, *chunk);
  }
}

bool nodePrefersLowerSlot(const void* node) {
  Arena& a = arena();
  const std::lock_guard<std::mutex> lock(a.mutex);
  const Chunk* chunk = chunkOf(a, const_cast<void*>(node));
  if (chunk == nullptr || a.partial.empty()) {
    return false;
  }
  return *a.partial.begin() < reinterpret_cast<std::uintptr_t>(chunk->base);
}

void resetNodeArenaPeak() {
  Arena& a = arena();
  const std::lock_guard<std::mutex> lock(a.mutex);
  a.peak = a.live;
}

NodeArenaStats nodeArenaStats() {
  Arena& a = arena();
  const std::lock_guard<std::mutex> lock(a.mutex);
  NodeArenaStats stats;
  stats.chunks = a.chunks.size();
  stats.liveNodes = a.live;
  stats.peakLiveNodes = a.peak;
  for (const auto& entry : a.chunks) {
    stats.hugeChunks += entry.second.huge ? 1 : 0;
  }
  return stats;
}

} // namespace facebook::yoga::detail
