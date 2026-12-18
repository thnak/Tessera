// SPDX-License-Identifier: MIT
//
// Locale scope configuration, dependent registration and subtree reads (issue #1613).

#include "i18n_scope_internal.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::appfw {
namespace {

TextDirection explicit_direction(LocaleDirection policy, TextDirection fallback) noexcept {
    switch (policy) {
    case LocaleDirection::LeftToRight:
        return TextDirection::LeftToRight;
    case LocaleDirection::RightToLeft:
        return TextDirection::RightToLeft;
    case LocaleDirection::Auto:
        break;
    }
    return fallback;
}

} // namespace

LocaleDirection parse_locale_direction(std::string_view value) noexcept {
    if (value == "ltr") {
        return LocaleDirection::LeftToRight;
    }
    if (value == "rtl") {
        return LocaleDirection::RightToLeft;
    }
    return LocaleDirection::Auto;
}

ui::Dirty classify_locale_change(const LocaleChange& change) noexcept {
    if (change.direction_changed()) {
        return kLocaleDirectionDirty;
    }
    if (change.tag_changed()) {
        return kLocaleTextDirty;
    }
    return ui::Dirty::Clean;
}

LocaleScopeRuntime::Impl::Impl(LocaleService& service_ref, std::size_t diagnostic_capacity)
    : service(service_ref),
      app_state(current_app_state()),
      app_epoch(service_ref.epoch()),
      diagnostic_capacity(std::min(diagnostic_capacity, LocaleScopeRuntime::kMaxDiagnostics)) {
    settle_order.reserve(LocaleScopeRuntime::kMaxScopes);
}

ScopeState LocaleScopeRuntime::Impl::current_app_state() const {
    const LocaleSnapshot& snapshot = service.current();
    const LocaleResolution& resolution = service.resolution();
    ScopeState state;
    state.requested = resolution.requested;
    state.tag = snapshot.tag;
    state.match = resolution.match;
    state.direction = snapshot.direction;
    return state;
}

ScopeEntry* LocaleScopeRuntime::Impl::find_active_scope(const ui::Node* root) noexcept {
    for (ScopeEntry& entry : scopes) {
        if (entry.active && entry.root == root) {
            return &entry;
        }
    }
    return nullptr;
}

const ScopeEntry* LocaleScopeRuntime::Impl::find_active_scope(const ui::Node* root) const noexcept {
    for (const ScopeEntry& entry : scopes) {
        if (entry.active && entry.root == root) {
            return &entry;
        }
    }
    return nullptr;
}

const ScopeEntry*
LocaleScopeRuntime::Impl::find_settled_scope(const ui::Node& node) const noexcept {
    for (const ui::Node* current = &node; current != nullptr; current = current->parent()) {
        for (const ScopeEntry& entry : scopes) {
            if (entry.settled_active && entry.root == current) {
                return &entry;
            }
        }
    }
    return nullptr;
}

const ScopeEntry*
LocaleScopeRuntime::Impl::find_any_active_scope(const ui::Node& node) const noexcept {
    for (const ui::Node* current = &node; current != nullptr; current = current->parent()) {
        for (const ScopeEntry& entry : scopes) {
            if (entry.active && entry.root == current) {
                return &entry;
            }
        }
    }
    return nullptr;
}

ScopeState LocaleScopeRuntime::Impl::previous_state_above(const ui::Node& root) const {
    for (const ui::Node* current = root.parent(); current != nullptr; current = current->parent()) {
        for (const ScopeEntry& entry : scopes) {
            if (entry.settled_active && entry.root == current) {
                return entry.state;
            }
        }
    }
    return app_state;
}

ScopeState LocaleScopeRuntime::Impl::resolve_request(const LocaleScopeRequest& request,
                                                     const ScopeState& parent,
                                                     bool& unsupported) const {
    unsupported = false;
    ScopeState state;
    if (request.locale.empty()) {
        state.requested = parent.requested;
        state.tag = parent.tag;
        state.match = parent.match;
        state.direction = explicit_direction(request.direction, parent.direction);
        return state;
    }
    const LocaleResolution resolution = service.locales().resolve(request.locale);
    state.requested = resolution.requested;
    state.tag = resolution.resolved;
    state.match = resolution.match;
    state.direction = explicit_direction(request.direction, resolution.direction);
    // Fallback and default are the two steps that mean "the request itself is not supported"
    // (regional and script inheritance are the documented chain, not a miss).
    unsupported =
        resolution.match == LocaleMatch::Fallback || resolution.match == LocaleMatch::Default;
    return state;
}

void LocaleScopeRuntime::Impl::record_diagnostic(std::string_view requested,
                                                 std::string_view resolved, LocaleMatch match) {
    if (diagnostics.size() >= diagnostic_capacity) {
        ++dropped_diagnostics;
        return;
    }
    diagnostics.push_back(
        LocaleScopeDiagnostic{std::string(requested), std::string(resolved), match});
}

LocaleScopeRuntime::LocaleScopeRuntime(LocaleService& service, std::size_t diagnostic_capacity)
    : impl_(std::make_unique<Impl>(service, diagnostic_capacity)) {}

LocaleScopeRuntime::~LocaleScopeRuntime() = default;

bool LocaleScopeRuntime::set_scope(ui::Node& root, LocaleScopeRequest request) {
    if (request.locale.size() > kMaxLocaleRequestBytes) {
        return false;
    }
    Impl& impl = *impl_;
    ScopeEntry* existing = impl.find_active_scope(&root);
    if (existing != nullptr) {
        if (existing->request == request) {
            return false;
        }
        if (existing->request.locale != request.locale) {
            existing->diagnostic_recorded = false;
        }
        existing->request = std::move(request);
        impl.pending = true;
        return true;
    }
    std::size_t active_count = 0;
    for (const ScopeEntry& entry : impl.scopes) {
        active_count += entry.active ? 1U : 0U;
    }
    if (active_count >= kMaxScopes) {
        return false;
    }
    // Reuse an inactive tombstone for the same root (a clear immediately followed by a set before
    // the next settle), preserving its inline-direction bookkeeping.
    ScopeEntry* recycled = nullptr;
    for (ScopeEntry& entry : impl.scopes) {
        if (!entry.active && entry.root == &root) {
            recycled = &entry;
            break;
        }
    }
    if (recycled != nullptr) {
        // Keep the previous settled state visible until the next settle, exactly as the cleared
        // entry did: reads and the old state a settle compares against stay consistent.
        recycled->request = std::move(request);
        recycled->active = true;
        recycled->diagnostic_recorded = false;
    } else {
        ScopeEntry entry;
        entry.root = &root;
        entry.request = std::move(request);
        impl.scopes.push_back(std::move(entry));
    }
    impl.pending = true;
    return true;
}

bool LocaleScopeRuntime::clear_scope(ui::Node& root) {
    Impl& impl = *impl_;
    ScopeEntry* entry = impl.find_active_scope(&root);
    if (entry == nullptr) {
        return false;
    }
    entry->active = false;
    impl.pending = true;
    return true;
}

bool LocaleScopeRuntime::has_scope(const ui::Node& root) const noexcept {
    return impl_->find_active_scope(&root) != nullptr;
}

std::size_t LocaleScopeRuntime::scope_count() const noexcept {
    std::size_t count = 0;
    for (const ScopeEntry& entry : impl_->scopes) {
        count += entry.active ? 1U : 0U;
    }
    return count;
}

bool LocaleScopeRuntime::pending() const noexcept {
    return impl_->pending || impl_->service.epoch() != impl_->app_epoch;
}

LocaleScopeView LocaleScopeRuntime::resolve(const ui::Node& node) const noexcept {
    const Impl& impl = *impl_;
    if (const ScopeEntry* entry = impl.find_settled_scope(node); entry != nullptr) {
        return LocaleScopeView{.requested = entry->state.requested,
                               .tag = entry->state.tag,
                               .match = entry->state.match,
                               .direction = entry->state.direction,
                               .scoped = true};
    }
    return LocaleScopeView{.requested = impl.app_state.requested,
                           .tag = impl.app_state.tag,
                           .match = impl.app_state.match,
                           .direction = impl.app_state.direction,
                           .scoped = false};
}

std::string_view LocaleScopeRuntime::text(const ui::Node& node, std::string_view id) const {
    const LocaleScopeView view = resolve(node);
    return impl_->service.catalog().text(id, view.tag);
}

std::string LocaleScopeRuntime::format(const ui::Node& node, std::string_view id,
                                       std::span<const MessageArgument> arguments) const {
    const LocaleScopeView view = resolve(node);
    return impl_->service.catalog().format(id, view.tag, arguments);
}

std::string LocaleScopeRuntime::format_number(const ui::Node& node, double value,
                                              NumberFormat format) const {
    const LocaleScopeView view = resolve(node);
    return ::tessera::appfw::format_number(value, view.tag, format);
}

std::expected<std::string, FormatError>
LocaleScopeRuntime::format_date_time(const ui::Node& node, double unix_seconds,
                                     DateTimeFormat format) const {
    const LocaleScopeView view = resolve(node);
    return ::tessera::appfw::format_date_time(unix_seconds, view.tag, format);
}

bool LocaleScopeRuntime::attach_dependent(ui::Node& node, LocaleDependentFn classify,
                                          void* context) {
    Impl& impl = *impl_;
    for (DependentEntry& entry : impl.dependents) {
        if (entry.node == &node && entry.context == context) {
            entry.classify = classify;
            return true;
        }
    }
    if (impl.dependents.size() >= kMaxDependents) {
        return false;
    }
    const LocaleScopeView view = resolve(node);
    DependentEntry entry;
    entry.node = &node;
    entry.classify = classify;
    entry.context = context;
    entry.last_tag = std::string(view.tag);
    entry.last_direction = view.direction;
    impl.dependents.push_back(std::move(entry));
    return true;
}

bool LocaleScopeRuntime::detach_dependent(const ui::Node& node, void* context) {
    Impl& impl = *impl_;
    const auto found = std::ranges::find_if(impl.dependents, [&](const DependentEntry& entry) {
        return entry.node == &node && entry.context == context;
    });
    if (found == impl.dependents.end()) {
        return false;
    }
    impl.dependents.erase(found);
    return true;
}

std::size_t LocaleScopeRuntime::dependent_count() const noexcept {
    return impl_->dependents.size();
}

LocaleScopeDiagnostics LocaleScopeRuntime::diagnostics() const {
    LocaleScopeDiagnostics result;
    result.capacity = impl_->diagnostic_capacity;
    result.dropped = impl_->dropped_diagnostics;
    result.entries = impl_->diagnostics;
    return result;
}

} // namespace tessera::appfw
