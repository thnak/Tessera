// SPDX-License-Identifier: MIT

// Issue #1559 item 4: dead-hook elimination in the IR. The pass drops state cells that are
// written but never read, effects that have no observable work, mutations that are never called
// and handler records that nothing reaches, and reports the removed hooks as
// `TESSERA_HOOK_NO_EFFECT`. It is the `dead-hooks` optimize pass (ADR-097).

#pragma once

#include "tessera/compiler/ir/optimize/pass.hpp"

#include <memory>

namespace tessera::compiler::ir::optimize::internal {

[[nodiscard]] std::unique_ptr<Pass> make_dead_hooks_pass();

} // namespace tessera::compiler::ir::optimize::internal
