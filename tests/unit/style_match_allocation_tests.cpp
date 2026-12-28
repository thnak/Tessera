// SPDX-License-Identifier: MIT
//
// Restyling a node whose style the sheet has already resolved allocates nothing: the matched rules
// and the memo key live in the sheet's scratch buffers. The global operator new/delete pair is
// replaced (as in tests/unit/animation_symbol_tests.cpp) to count.
//
// GCC at -O3 inlines the replaced operator new/delete pair into containers and then flags the
// free() inside our operator delete; the pair is intentionally malloc/free.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstddef>
#include <cstdlib>
#include <new>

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
// `std::stable_sort` takes its buffer from this form. Left to the runtime it would be freed by the
// replaced `delete` below, which AddressSanitizer reports as a mismatched pair.
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    ++g_allocation_count;
    return std::malloc(size == 0 ? 1 : size);
}
void operator delete(void* memory, const std::nothrow_t&) noexcept {
    std::free(memory);
}
void* operator new[](std::size_t size, const std::nothrow_t& tag) noexcept {
    return ::operator new(size, tag);
}
void operator delete[](void* memory, const std::nothrow_t&) noexcept {
    std::free(memory);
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
    using namespace tessera::ui::style;
    const CompiledStyleSheet sheet = compile_stylesheet(
        ".row { color: red; } .row { opacity: 0.5; } * { margin: 1px; } .other { color: blue; }");
    StyleNode row;
    row.set_classes({"row"});
    const ComputedStyle first = sheet.compute(row, nullptr);

    const std::size_t before = g_allocation_count;
    bool same = true;
    for (int i = 0; i < 100; ++i) {
        same = sheet.compute(row, nullptr).equals(first) && same;
    }
    const std::size_t allocated = g_allocation_count - before;

    if (!same || allocated != 0) {
        tessera::testing::err() << "FAIL: 100 memo hits allocated " << allocated
                                << " times, same=" << same << "\n";
        return 1;
    }
    // The public list is the caller's own copy, not the scratch the next match overwrites.
    const auto matched = sheet.matched_rules(row);
    StyleNode other;
    other.set_classes({"other"});
    (void)sheet.compute(other, nullptr);
    if (matched.size() != 3) {
        tessera::testing::err() << "FAIL: matched_rules list changed under the caller\n";
        return 1;
    }
    return 0;
}
