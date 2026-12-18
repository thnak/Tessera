// SPDX-License-Identifier: MIT
//
// Shared state of `LocaleScopeRuntime` (issue #1613). Private to `src/appfw`; split out so the
// configuration/read half (`i18n_scope.cpp`) and the settle half (`i18n_scope_settle.cpp`) stay
// under the source-size limit.

#pragma once

#include "tessera/appfw/i18n_scope.hpp"
#include "tessera/appfw/i18n_service.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tessera::appfw {

// One resolved effective locale. `requested` is the request that served the tag (empty when the
// tag was inherited), so `resolve()` and the fallback diagnostic can explain the outcome.
struct ScopeState {
    std::string requested;
    std::string tag;
    LocaleMatch match = LocaleMatch::Default;
    TextDirection direction = TextDirection::LeftToRight;
};

struct ScopeEntry {
    ui::Node* root = nullptr;
    LocaleScopeRequest request;
    // Last settled effective state; valid when `settled_once` is true.
    ScopeState state;
    bool active = true;
    // True while the entry is visible to `resolve`: a new scope becomes visible at its first
    // settle, and a cleared scope stays visible until the settle that removes it.
    bool settled_active = false;
    bool settled_once = false;
    bool diagnostic_recorded = false;

    // Inline `direction` ownership: the runtime remembers a pre-existing declaration so clearing
    // or falling back to inheritance restores it instead of dropping the author's value.
    bool owns_inline_direction = false;
    bool saved_had_inline = false;
    std::string saved_inline_direction;

    // Settle scratch, kept in the entry so a settle allocates nothing for an unchanged scope.
    ScopeState old_state;
    ScopeState next_state;
    bool next_unsupported = false;
};

struct DependentEntry {
    ui::Node* node = nullptr;
    LocaleDependentFn classify = nullptr;
    void* context = nullptr;
    std::string last_tag;
    TextDirection last_direction = TextDirection::LeftToRight;
};

struct LocaleScopeRuntime::Impl {
    Impl(LocaleService& service, std::size_t diagnostic_capacity);

    LocaleService& service;
    std::vector<ScopeEntry> scopes;
    std::vector<DependentEntry> dependents;
    std::vector<std::size_t> settle_order;
    ScopeState app_state;
    std::uint64_t app_epoch = 0;
    bool pending = false;

    std::vector<LocaleScopeDiagnostic> diagnostics;
    std::size_t diagnostic_capacity = 0;
    std::size_t dropped_diagnostics = 0;

    [[nodiscard]] ScopeState current_app_state() const;
    [[nodiscard]] ScopeEntry* find_active_scope(const ui::Node* root) noexcept;
    [[nodiscard]] const ScopeEntry* find_active_scope(const ui::Node* root) const noexcept;
    // Nearest active scope with a settled state at or above `node`; skips a newly added scope until
    // its first settle, so a read before settle sees the enclosing scope's previous state.
    [[nodiscard]] const ScopeEntry* find_settled_scope(const ui::Node& node) const noexcept;
    // Nearest active scope at or above `node` after a settle (all active entries are settled).
    [[nodiscard]] const ScopeEntry* find_any_active_scope(const ui::Node& node) const noexcept;
    // The state a new scope at `root` replaces: the nearest settled scope strictly above it, else
    // the previous app state.
    [[nodiscard]] ScopeState previous_state_above(const ui::Node& root) const;
    [[nodiscard]] ScopeState resolve_request(const LocaleScopeRequest& request,
                                             const ScopeState& parent, bool& unsupported) const;
    void record_diagnostic(std::string_view requested, std::string_view resolved,
                           LocaleMatch match);

    [[nodiscard]] TextDirection inherited_direction(const ui::Node& root) const noexcept;
    void resolve_scopes(const ScopeState& new_app, LocaleScopeSettleResult& result);
    void apply_scope_directions();
    void restore_cleared_scopes();
    void invalidate_dependents(LocaleScopeSettleResult& result);
    [[nodiscard]] LocaleScopeSettleResult settle_scopes();
};

} // namespace tessera::appfw
