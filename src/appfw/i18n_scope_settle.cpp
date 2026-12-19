// SPDX-License-Identifier: MIT
//
// Settlement of locale scopes and dependent invalidation (issue #1613). Effective locales resolve
// ancestor-first; direction is applied to scope roots; dependent nodes are marked dirty with the
// mask their classifier returns.

#include "i18n_scope_internal.hpp"
#include "tessera/foundation/value/typed_print.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::appfw {
namespace {

bool same_locale_state(const ScopeState& left, const ScopeState& right) noexcept {
    return left.tag == right.tag && left.direction == right.direction;
}

std::size_t node_depth(const ui::Node& node) noexcept {
    std::size_t depth = 0;
    for (const ui::Node* current = node.parent(); current != nullptr; current = current->parent()) {
        ++depth;
    }
    return depth;
}

bool read_inline_direction(const ui::Node& root, std::string& value) {
    for (const ui::Node::InlineStyleDeclaration& declaration : root.inline_style()) {
        if (declaration.name() == "direction") {
            if (declaration.is_typed()) {
                value = ui::style::inline_value_text(declaration.typed());
            } else {
                value.assign(declaration.value());
            }
            return true;
        }
    }
    return false;
}

} // namespace

TextDirection LocaleScopeRuntime::Impl::inherited_direction(const ui::Node& root) const noexcept {
    for (const ui::Node* current = root.parent(); current != nullptr; current = current->parent()) {
        const ScopeEntry* ancestor = find_active_scope(current);
        if (ancestor != nullptr) {
            return ancestor->state.direction;
        }
    }
    return app_state.direction;
}

void LocaleScopeRuntime::Impl::resolve_scopes(const ScopeState& new_app,
                                              LocaleScopeSettleResult& result) {
    // Capture every active scope's previous effective state before overwriting any of them, so a
    // newly added scope compares against what its subtree showed before the scope existed.
    settle_order.clear();
    for (std::size_t index = 0; index < scopes.size(); ++index) {
        ScopeEntry& entry = scopes[index];
        if (!entry.active) {
            continue;
        }
        ++result.scopes;
        entry.old_state = entry.settled_once ? entry.state : previous_state_above(*entry.root);
        settle_order.push_back(index);
    }
    // Ancestor-first: a parent scope's `next_state` must be resolved before its descendants inherit
    // from it. A stable sort keeps registration order among equal depths.
    std::ranges::stable_sort(settle_order, [&](std::size_t left, std::size_t right) {
        return node_depth(*scopes[left].root) < node_depth(*scopes[right].root);
    });

    for (const std::size_t index : settle_order) {
        ScopeEntry& entry = scopes[index];
        ScopeState parent = new_app;
        for (const ui::Node* current = entry.root->parent(); current != nullptr;
             current = current->parent()) {
            const ScopeEntry* ancestor = find_active_scope(current);
            if (ancestor != nullptr) {
                parent = ancestor->next_state;
                break;
            }
        }
        bool unsupported = false;
        entry.next_state = resolve_request(entry.request, parent, unsupported);
        entry.next_unsupported = unsupported;
    }

    for (ScopeEntry& entry : scopes) {
        if (!entry.active) {
            continue;
        }
        if (!same_locale_state(entry.old_state, entry.next_state)) {
            ++result.scopes_changed;
        }
        entry.state = std::move(entry.next_state);
        entry.settled_active = true;
        entry.settled_once = true;
        if (entry.next_unsupported) {
            if (!entry.diagnostic_recorded) {
                record_diagnostic(entry.request.locale, entry.state.tag, entry.state.match);
                entry.diagnostic_recorded = true;
            }
        } else {
            entry.diagnostic_recorded = false;
        }
    }
}

void LocaleScopeRuntime::Impl::apply_scope_directions() {
    for (ScopeEntry& entry : scopes) {
        if (!entry.active) {
            continue;
        }
        const bool want_inline = entry.state.direction != inherited_direction(*entry.root);
        if (want_inline) {
            if (!entry.owns_inline_direction) {
                std::string previous;
                entry.saved_had_inline = read_inline_direction(*entry.root, previous);
                entry.saved_inline_direction = std::move(previous);
                entry.owns_inline_direction = true;
            }
            (void)entry.root->set_inline_style(ui::style::PropertyId::Direction,
                                               text_direction_name(entry.state.direction));
        } else if (entry.owns_inline_direction) {
            if (entry.saved_had_inline) {
                (void)entry.root->set_inline_style(ui::style::PropertyId::Direction,
                                                   entry.saved_inline_direction);
            } else {
                (void)entry.root->remove_inline_style("direction");
            }
            entry.owns_inline_direction = false;
            entry.saved_had_inline = false;
            entry.saved_inline_direction.clear();
        }
        if (entry.old_state.direction != entry.state.direction) {
            entry.root->mark_subtree_dirty(kLocaleDirectionDirty);
        }
    }
}

void LocaleScopeRuntime::Impl::restore_cleared_scopes() {
    for (ScopeEntry& entry : scopes) {
        if (entry.active) {
            continue;
        }
        entry.settled_active = false;
        if (entry.owns_inline_direction) {
            if (entry.saved_had_inline) {
                (void)entry.root->set_inline_style(ui::style::PropertyId::Direction,
                                                   entry.saved_inline_direction);
            } else {
                (void)entry.root->remove_inline_style("direction");
            }
            entry.owns_inline_direction = false;
            entry.saved_had_inline = false;
            entry.saved_inline_direction.clear();
        }
        const TextDirection fallback = inherited_direction(*entry.root);
        const TextDirection previous = entry.settled_once ? entry.state.direction : fallback;
        if (previous != fallback) {
            entry.root->mark_subtree_dirty(kLocaleDirectionDirty);
        }
    }
    std::erase_if(scopes, [](const ScopeEntry& entry) { return !entry.active; });
}

void LocaleScopeRuntime::Impl::invalidate_dependents(LocaleScopeSettleResult& result) {
    for (DependentEntry& dependent : dependents) {
        const ScopeEntry* scope = find_any_active_scope(*dependent.node);
        const ScopeState& current = scope != nullptr ? scope->state : app_state;
        const LocaleChange change{.previous_tag = dependent.last_tag,
                                  .current_tag = current.tag,
                                  .previous_direction = dependent.last_direction,
                                  .current_direction = current.direction};
        if (!change.changed()) {
            continue;
        }
        ui::Dirty mask = dependent.classify != nullptr
                             ? dependent.classify(dependent.context, change)
                             : classify_locale_change(change);
        // Direction is inherited style on the whole subtree; never let a classifier under-report
        // it on the node it is attached to.
        if (change.direction_changed()) {
            mask |= kLocaleDirectionDirty;
        }
        if (mask != ui::Dirty::Clean) {
            dependent.node->mark_dirty(mask);
            ++result.dependents_dirtied;
        }
        dependent.last_tag = current.tag;
        dependent.last_direction = current.direction;
    }
}

LocaleScopeSettleResult LocaleScopeRuntime::Impl::settle_scopes() {
    if (!pending && service.epoch() == app_epoch) {
        // A request that resolves to the same tag and direction does not advance the epoch; keep
        // the diagnostic view's requested/match current without dirtying anything.
        const LocaleResolution& resolution = service.resolution();
        if (app_state.requested != resolution.requested || app_state.match != resolution.match) {
            app_state.requested = resolution.requested;
            app_state.match = resolution.match;
        }
        LocaleScopeSettleResult idle;
        for (const ScopeEntry& entry : scopes) {
            idle.scopes += entry.active ? 1U : 0U;
        }
        return idle;
    }

    ScopeState new_app = current_app_state();
    LocaleScopeSettleResult result;
    result.app_changed = app_state.tag != new_app.tag || app_state.direction != new_app.direction;
    result.app_direction = new_app.direction;

    resolve_scopes(new_app, result);
    app_state = std::move(new_app);
    apply_scope_directions();
    restore_cleared_scopes();
    invalidate_dependents(result);

    pending = false;
    app_epoch = service.epoch();
    return result;
}

LocaleScopeSettleResult LocaleScopeRuntime::settle() {
    return impl_->settle_scopes();
}

} // namespace tessera::appfw
