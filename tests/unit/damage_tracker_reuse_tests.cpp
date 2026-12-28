// SPDX-License-Identifier: MIT
//
// A full damage tracker takes a node it has not seen by reusing the entry it evicts: a virtual list
// that keeps making rows allocates nothing there. The global operator new/delete pair is replaced
// (as in tests/unit/animation_symbol_tests.cpp) to count.
//
// GCC at -O3 inlines the replaced operator new/delete pair into containers and then flags the
// free() inside our operator delete; the pair is intentionally malloc/free.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/damage_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <new>
#include <vector>

namespace {
std::size_t g_allocation_count = 0;
} // namespace

void* operator new(std::size_t size) {
    ++g_allocation_count;
    if (void* const memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}
void* operator new(std::size_t size, std::align_val_t alignment) {
    ++g_allocation_count;
    return tessera::detail::aligned_allocate(size, alignment);
}
void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}
void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}
void* operator new[](std::size_t size) {
    return ::operator new(size);
}
void operator delete(void* memory) noexcept {
    std::free(memory);
}
void operator delete[](void* memory) noexcept {
    std::free(memory);
}
void operator delete(void* memory, std::size_t) noexcept {
    std::free(memory);
}
void operator delete[](void* memory, std::size_t) noexcept {
    std::free(memory);
}

int main() {
    using tessera::rendering::DamageAccumulator;
    using tessera::ui::Dirty;
    using tessera::ui::DirtyPass;
    using tessera::ui::Node;
    using tessera::ui::layout::DamageTracker;

    DamageTracker tracker(2);
    DamageAccumulator damage(
        tessera::rendering::DamageConfig{tessera::rendering::rhi::Extent2D{200, 200}, 4});
    DirtyPass dirty;
    // Six nodes, one dirty set each, built before anything is counted.
    std::vector<std::unique_ptr<Node>> nodes;
    for (std::uint64_t id = 1; id <= 6; ++id) {
        nodes.push_back(std::make_unique<Node>(id));
        nodes.back()->set_bounds({0, static_cast<float>(id) * 10.0f, 10, 10});
        nodes.back()->mark_dirty(Dirty::Paint);
    }
    const auto track = [&](std::size_t index) {
        dirty.collect(*nodes[index], Dirty::Paint);
        damage.clear();
        const std::size_t before = g_allocation_count;
        (void)tracker.add_scene_damage(dirty, damage, 1.0f, 0.0f);
        return g_allocation_count - before;
    };
    // Fill the tracker and let the accumulator reach its working capacity.
    (void)track(0);
    (void)track(1);
    (void)track(2);
    std::size_t allocated = 0;
    for (std::size_t index = 3; index < nodes.size(); ++index) {
        allocated += track(index);
    }
    const bool newest =
        tracker.previous_bounds(6).has_value() && tracker.previous_bounds(5).has_value();
    if (allocated != 0 || tracker.entries() != 2 || !newest ||
        tracker.previous_bounds(4).has_value()) {
        tessera::testing::err() << "FAIL: allocated " << allocated << " entries "
                                << tracker.entries() << " newest " << newest << "\n";
        return 1;
    }
    return 0;
}
