// SPDX-License-Identifier: MIT
//
// Hook cost ledger probe (issue #1559, docs/design/hook-cost-ledger.md): prints `name=value` for
// the size of the generated component base and the allocations one `build()` makes, for a component
// that calls no hook (`Plain`) and for components that add exactly one hook each. The generated
// headers come from tests/fixtures/hook_cost/*.tsx through tessera_codegen_cli at build time, so
// the numbers are those of the code a real app compiles, not of a model of it.
//
// `scripts/check_hook_cost.py` runs this and compares the per-hook difference with
// tests/golden/perf/hook_cost.json. Deterministic: sizeof is the ABI, and the allocation count
// comes from a replaced global operator new inside one process (nothing else allocates while it
// counts).
//
// Usage: hook_cost_probe

// GCC at -O3 inlines the replaced operator new/delete pair and then flags the free() inside our
// operator delete; the pair is intentionally malloc/free (same note as alloc_per_frame_tests.cpp).
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "Animated.g.hpp"
#include "Id.g.hpp"
#include "Plain.g.hpp"
#include "Ref.g.hpp"
#include "StateBool.g.hpp"
#include "StateInt.g.hpp"
#include "StateString.g.hpp"
#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>

namespace {

bool g_counting = false;
std::size_t g_allocations = 0;

void count() {
    if (g_counting) {
        ++g_allocations;
    }
}

} // namespace

void* operator new(std::size_t size) {
    count();
    if (void* p = std::malloc(size == 0 ? 1 : size)) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new(std::size_t size, std::align_val_t alignment) {
    count();
    return tessera::detail::aligned_allocate(size, alignment);
}
void* operator new[](std::size_t size) {
    return ::operator new(size);
}
void* operator new(std::size_t size, const std::nothrow_t& /*unused*/) noexcept {
    count();
    return std::malloc(size == 0 ? 1 : size);
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete[](void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t /*unused*/) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::size_t /*unused*/) noexcept {
    std::free(p);
}
void operator delete(void* pointer, std::align_val_t /*unused*/) noexcept {
    tessera::detail::aligned_release(pointer);
}
void operator delete(void* pointer, std::size_t /*unused*/, std::align_val_t /*unused*/) noexcept {
    tessera::detail::aligned_release(pointer);
}

namespace {

#define HOOK_COST_COMPONENT(NAME)                                                                  \
    class NAME final : public hook_cost::gen::NAME##Base<NAME> {                                   \
        friend struct hook_cost::gen::NAME##Base<NAME>;                                            \
    }

HOOK_COST_COMPONENT(Plain);
HOOK_COST_COMPONENT(StateInt);
HOOK_COST_COMPONENT(StateString);
HOOK_COST_COMPONENT(StateBool);
HOOK_COST_COMPONENT(Ref);
HOOK_COST_COMPONENT(Animated);
HOOK_COST_COMPONENT(Id);

// The allocations of constructing the component and building its tree into a parent; the parent is
// made before counting starts, and the tree is released after it stops.
template<class T> void measure(const char* name) {
    tessera::ui::Node parent(1);
    g_allocations = 0;
    g_counting = true;
    T component;
    component.build(parent);
    g_counting = false;
    std::printf("%s_sizeof=%zu\n", name, sizeof(T));
    std::printf("%s_allocs=%zu\n", name, g_allocations);
}

// One uncounted build, so a process-wide table built on first use (the typed inline-style tables
// the animated opacity binding reaches) is not charged to the one hook that happens to touch it
// first.
template<class T> void warm_up() {
    tessera::ui::Node parent(1);
    T component;
    component.build(parent);
}

} // namespace

int main() {
    measure<Plain>("Plain");
    measure<StateInt>("StateInt");
    measure<StateString>("StateString");
    measure<StateBool>("StateBool");
    measure<Ref>("Ref");
    warm_up<Animated>();
    measure<Animated>("Animated");
    measure<Id>("Id");
    return 0;
}
