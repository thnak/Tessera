/*
 * Tessera local patch: see NodeArena.h.
 */

#include <yoga/node/NodeArena.h>
#include <yoga/node/Node.h>

#include <cstdint>
#include <map>
#include <mutex>
#include <new>
#include <vector>

#if defined(__linux__)
#include <sys/mman.h>
#endif

namespace facebook::yoga::detail {

namespace {

constexpr std::size_t kSmallChunkBytes = 64 * 1024;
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

constexpr std::size_t slotBytes() {
  constexpr std::size_t align = alignof(Node);
  return (sizeof(Node) + align - 1) / align * align;
}

struct Arena {
  std::mutex mutex;
  std::map<std::uintptr_t, Chunk> chunks; // by base address; node-stable
  std::vector<Chunk*> partial;            // chunks with a free slot, most recently opened last
  std::size_t created = 0;
  std::size_t live = 0;
};

// Never destroyed: a static destructor elsewhere may still free a node after this one would run.
Arena& arena() {
  static Arena* instance = new Arena;
  return *instance;
}

Chunk* openChunk(Arena& a) {
  const bool huge = a.created >= kSmallChunks;
  const std::size_t bytes = huge ? kHugeChunkBytes : kSmallChunkBytes;
  const std::size_t align = huge ? kHugeChunkBytes : alignof(std::max_align_t);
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
  chunk.slots = bytes / slotBytes();
  chunk.huge = huge;
  Chunk& stored = a.chunks.emplace(reinterpret_cast<std::uintptr_t>(base), chunk).first->second;
  stored.inPartial = true;
  a.partial.push_back(&stored);
  return &stored;
}

void releaseChunk(Arena& a, Chunk& chunk) {
  for (auto it = a.partial.begin(); it != a.partial.end(); ++it) {
    if (*it == &chunk) {
      a.partial.erase(it);
      break;
    }
  }
  char* base = chunk.base;
  const bool huge = chunk.huge;
  a.chunks.erase(reinterpret_cast<std::uintptr_t>(base));
  ::operator delete(
      base,
      std::align_val_t{huge ? kHugeChunkBytes : alignof(std::max_align_t)});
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
  Arena& a = arena();
  const std::lock_guard<std::mutex> lock(a.mutex);
  Chunk* chunk = a.partial.empty() ? openChunk(a) : a.partial.back();
  void* slot;
  if (chunk->freeList != nullptr) {
    slot = chunk->freeList;
    chunk->freeList = chunk->freeList->next;
  } else {
    slot = chunk->base + chunk->bump * slotBytes();
    ++chunk->bump;
  }
  ++chunk->live;
  ++a.live;
  if (chunk->full()) {
    a.partial.pop_back();
    chunk->inPartial = false;
  }
  return slot;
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
    a.partial.push_back(chunk);
  }
  if (chunk->live == 0 && a.chunks.size() > 1) {
    releaseChunk(a, *chunk);
  }
}

NodeArenaStats nodeArenaStats() {
  Arena& a = arena();
  const std::lock_guard<std::mutex> lock(a.mutex);
  NodeArenaStats stats;
  stats.chunks = a.chunks.size();
  stats.liveNodes = a.live;
  for (const auto& entry : a.chunks) {
    stats.hugeChunks += entry.second.huge ? 1 : 0;
  }
  return stats;
}

} // namespace facebook::yoga::detail
