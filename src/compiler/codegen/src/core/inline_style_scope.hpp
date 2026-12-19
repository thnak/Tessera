// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/codegen/codegen.hpp"

// Internal seam of the codegen slice. Not installed; only src/compiler/codegen includes it.
namespace tessera::compiler::codegen::internal {

// The resolver of the generate() call active on this thread (ADR-085 slice 6): emit_node and
// emit_metadata_apply are called from many places without options threaded through every
// signature, and a thread-local scope keeps concurrent generate() calls independent.
inline thread_local const InlineStyleResolver* g_inline_style_resolver = nullptr;

[[nodiscard]] inline const InlineStyleResolver* active_inline_style_resolver() noexcept {
    return g_inline_style_resolver;
}

class InlineStyleResolverScope {
public:
    explicit InlineStyleResolverScope(const InlineStyleResolver* resolver) noexcept
        : previous_(g_inline_style_resolver) {
        g_inline_style_resolver = resolver;
    }
    ~InlineStyleResolverScope() {
        g_inline_style_resolver = previous_;
    }
    InlineStyleResolverScope(const InlineStyleResolverScope&) = delete;
    InlineStyleResolverScope& operator=(const InlineStyleResolverScope&) = delete;

private:
    const InlineStyleResolver* previous_;
};

} // namespace tessera::compiler::codegen::internal
