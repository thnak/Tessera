// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <span>

namespace tessera::runtime {

// Best-effort "these pages are about to be read" hint for a range of process memory (issue #1859,
// ADR-147 decision 4). It is the platform arm of prefetch-on-reactivation:
// `madvise(MADV_WILLNEED)` on POSIX and `PrefetchVirtualMemory` on Windows. Both start readahead
// and return without waiting for the pages, so a caller may run this on an I/O worker.
//
// Only whole pages fully contained in `range` are advised: the range is rounded *inward*, so a
// caller never asks the kernel to touch a page that may belong to another allocation or be
// unmapped. A range smaller than one page, an empty range, an arithmetic overflow, an unsupported
// platform (Emscripten has no hint) and a refused call all answer false. False is not an error the
// caller has to handle: the prefetch is an optimisation and the pages fault in normally.
//
// `range` must point at mapped memory the caller keeps alive for the duration of the call; this
// function never dereferences it, only the address and length reach the kernel.
[[nodiscard]] bool prefetch_pages(std::span<const std::byte> range) noexcept;

} // namespace tessera::runtime
