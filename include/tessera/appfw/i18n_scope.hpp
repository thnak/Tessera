// SPDX-License-Identifier: MIT
//
// The runtime locale scope for a scene subtree (issue #1613; docs/specs/i18n-v1.md section 8.1;
// docs/specs/components/InternationalizationProvider.md).
//
// A scope is set on one scene node root, shadows any outer scope for everything under it, and is
// read by components by node. With no enclosing scope the app locale (`LocaleService`) applies, so
// FR3 holds. The effective locale resolves through `LocaleTable` (including its deterministic
// fallback chain); an unsupported request records a bounded diagnostic.
//
// Invalidation is explicit and bounded:
//
//   * `set_scope` / `clear_scope` record desired configuration and mark the runtime pending;
//   * `settle()` resolves every scope ancestor-first, writes the resolved `direction` inline on a
//     scope root when it differs from the inherited direction, and marks changed direction
//     subtrees `Style | Layout | Paint | Render`;
//   * dependents registered at nodes are reclassified in attach order. Each callback returns the
//     dirty mask its own content needs (for example `LocalizedText::relocalize` reports Paint only
//     for a same-width translation and Layout for a wider one). Without a callback the classifier
//     is conservative: tag change raises `Layout | Paint | Render`, direction change the full mask.
//
// Reads (`resolve`, `text`, `format`, `format_number`, `format_date_time`) reflect the last settled
// state and allocate nothing on the steady path (formatting allocates its result as usual). Views
// returned by `resolve` stay valid until the next `set_scope`, `clear_scope` or `settle`.
//
// The provider component (packages/tessera-ui/InternationalizationProvider.tsx) is not lowered
// yet; this runtime is the engine seam it will configure.

#pragma once

#include "tessera/appfw/i18n_format.hpp"
#include "tessera/appfw/i18n_locale.hpp"
#include "tessera/appfw/i18n_service.hpp"
#include "tessera/appfw/message_format.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

// The closed `direction` prop values of InternationalizationProvider.md section 3. `Auto` follows
// the resolved locale; an unknown string parses as `Auto`.
enum class LocaleDirection : std::uint8_t {
    Auto,
    LeftToRight,
    RightToLeft,
};

[[nodiscard]] constexpr std::string_view locale_direction_name(LocaleDirection direction) noexcept {
    switch (direction) {
    case LocaleDirection::Auto:
        return "auto";
    case LocaleDirection::LeftToRight:
        return "ltr";
    case LocaleDirection::RightToLeft:
        return "rtl";
    }
    return "auto";
}

[[nodiscard]] LocaleDirection parse_locale_direction(std::string_view value) noexcept;

// What a provider sets for its subtree. An empty `locale` inherits the enclosing scope's effective
// tag (and the app locale at a top-level subtree); `direction = Auto` follows the resolved locale,
// including inheriting the enclosing direction when the locale is inherited. Explicit `ltr`/`rtl`
// overrides the locale's base direction. A request tag longer than 128 bytes is refused by
// `set_scope`.
struct LocaleScopeRequest {
    std::string locale;
    LocaleDirection direction = LocaleDirection::Auto;

    [[nodiscard]] bool operator==(const LocaleScopeRequest&) const noexcept = default;
};

// The effective locale at one node. `scoped` is false when no enclosing scope applies and this is
// the app locale (FR3).
struct LocaleScopeView {
    std::string_view requested;
    std::string_view tag;
    LocaleMatch match = LocaleMatch::Default;
    TextDirection direction = TextDirection::LeftToRight;
    bool scoped = false;

    [[nodiscard]] bool operator==(const LocaleScopeView&) const noexcept = default;
};

// Passed to a dependent classifier when the effective locale at its node changed. The views are
// valid only for the duration of the callback.
struct LocaleChange {
    std::string_view previous_tag;
    std::string_view current_tag;
    TextDirection previous_direction = TextDirection::LeftToRight;
    TextDirection current_direction = TextDirection::LeftToRight;

    [[nodiscard]] bool tag_changed() const noexcept {
        return previous_tag != current_tag;
    }
    [[nodiscard]] bool direction_changed() const noexcept {
        return previous_direction != current_direction;
    }
    [[nodiscard]] bool changed() const noexcept {
        return tag_changed() || direction_changed();
    }
};

// Conservative masks. Formatted text may change its measured box on a tag change, so text raises
// Layout too unless the caller measured otherwise; direction seeds the inherited `direction`
// style property, so it raises the full mask (docs/design/dirty-rendering.md section 3).
inline constexpr ui::Dirty kLocaleTextDirty =
    ui::Dirty::Layout | ui::Dirty::Paint | ui::Dirty::Render;
inline constexpr ui::Dirty kLocaleDirectionDirty =
    ui::Dirty::Style | ui::Dirty::Layout | ui::Dirty::Paint | ui::Dirty::Render;

[[nodiscard]] ui::Dirty classify_locale_change(const LocaleChange& change) noexcept;

// A component registers at mount and detaches at unmount. The node must outlive the registration.
// `classify` returns the dirty mask for a change; null selects `classify_locale_change`. A
// direction change always adds `kLocaleDirectionDirty` on top.
using LocaleDependentFn = ui::Dirty (*)(void* context, const LocaleChange& change);

// One recorded fallback of an unsupported scope request (i18n-v1.md section 1: "Unsupported locale
// -> default locale + diagnostic, never empty strings"; the chain's fallback step counts too).
// Bounded and value-shaped like the other i18n diagnostics.
struct LocaleScopeDiagnostic {
    std::string requested;
    std::string resolved;
    LocaleMatch match = LocaleMatch::Default;

    [[nodiscard]] bool operator==(const LocaleScopeDiagnostic&) const noexcept = default;
};

struct LocaleScopeDiagnostics {
    std::size_t capacity = 0;
    std::size_t dropped = 0;
    std::vector<LocaleScopeDiagnostic> entries;
};

// What one `settle()` did. `scopes` counts active scopes; `scopes_changed` counts those whose
// effective tag or direction changed; `dependents_dirtied` counts dependent nodes that received a
// non-clean mask; `app_changed` reports a change of the app locale (the host applies its root
// direction from `app_direction`).
struct LocaleScopeSettleResult {
    std::size_t scopes = 0;
    std::size_t scopes_changed = 0;
    std::size_t dependents_dirtied = 0;
    bool app_changed = false;
    TextDirection app_direction = TextDirection::LeftToRight;

    [[nodiscard]] bool changed() const noexcept {
        return scopes_changed != 0 || dependents_dirtied != 0 || app_changed;
    }
};

// One per window/app scope. The `LocaleService` must outlive it. UI thread only, like the scene.
class LocaleScopeRuntime {
public:
    static constexpr std::size_t kMaxScopes = 256;
    static constexpr std::size_t kMaxDependents = 4096;
    static constexpr std::size_t kMaxDiagnostics = 16;
    static constexpr std::size_t kMaxLocaleRequestBytes = 128;

    explicit LocaleScopeRuntime(LocaleService& service,
                                std::size_t diagnostic_capacity = kMaxDiagnostics);
    ~LocaleScopeRuntime();

    LocaleScopeRuntime(const LocaleScopeRuntime&) = delete;
    LocaleScopeRuntime& operator=(const LocaleScopeRuntime&) = delete;
    LocaleScopeRuntime(LocaleScopeRuntime&&) = delete;
    LocaleScopeRuntime& operator=(LocaleScopeRuntime&&) = delete;

    // Adds or updates the scope rooted at `root`. Returns true when the request was stored and a
    // settle is pending; false for an identical active request, capacity exhaustion, or an
    // oversized locale tag.
    bool set_scope(ui::Node& root, LocaleScopeRequest request);
    // Schedules removal of the scope at `root`; the root's inherited direction returns once
    // settled.
    bool clear_scope(ui::Node& root);

    [[nodiscard]] bool has_scope(const ui::Node& root) const noexcept;
    [[nodiscard]] std::size_t scope_count() const noexcept;
    // True when a scope change is pending or the app locale advanced since the last settle.
    [[nodiscard]] bool pending() const noexcept;

    // Resolves pending scope changes and a changed app locale, applies direction to scope roots and
    // marks dependent nodes dirty. Idempotent and allocation-free when nothing changed.
    [[nodiscard]] LocaleScopeSettleResult settle();

    // The effective locale at `node`: the nearest settled enclosing scope, else the settled app
    // locale. Allocation-free; the view is invalidated by the next scope mutation or settle.
    [[nodiscard]] LocaleScopeView resolve(const ui::Node& node) const noexcept;

    // Formatting paths bound to the subtree locale.
    [[nodiscard]] std::string_view text(const ui::Node& node, std::string_view id) const;
    [[nodiscard]] std::string format(const ui::Node& node, std::string_view id,
                                     std::span<const MessageArgument> arguments) const;
    [[nodiscard]] std::string format_number(const ui::Node& node, double value,
                                            NumberFormat format = {}) const;
    [[nodiscard]] std::expected<std::string, FormatError>
    format_date_time(const ui::Node& node, double unix_seconds, DateTimeFormat format = {}) const;

    // Dependent registration. Duplicate (node, context) updates the classifier and returns true;
    // false at the dependent cap. The node must outlive the registration: detach before destroy.
    bool attach_dependent(ui::Node& node, LocaleDependentFn classify, void* context = nullptr);
    bool detach_dependent(const ui::Node& node, void* context = nullptr);
    [[nodiscard]] std::size_t dependent_count() const noexcept;

    [[nodiscard]] LocaleScopeDiagnostics diagnostics() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::appfw
