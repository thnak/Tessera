// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/responsive/size_class.hpp"
#include "tessera/ui/style/query/media_query.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::responsive {

// One component's environment-value consumer: the generated `set_environment_<name>()` the host
// calls when a value changes. A plain function pointer plus a context, so the set allocates nothing
// per push and the generated base needs no virtual surface (ADR-024: no JS runtime, no RTTI).
struct EnvironmentConsumer {
    using Fn = void (*)(void* context, std::string_view value);

    // The provider this consumer reads (`breakpoint`, `theme`), so a push for one provider never
    // reaches a consumer of another.
    std::string_view provider;
    Fn set = nullptr;
    void* context = nullptr;
};

// A `useMediaQuery` consumer: it evaluates its own parsed query against the host's media context.
struct EnvironmentMediaConsumer {
    using Fn = void (*)(void* context, const style::MediaContext& media);
    Fn set = nullptr;
    void* context = nullptr;
};

// The per-window set of environment consumers (docs/specs/jsx-subset-v1.md section 7.1, issue
// #692). Generated components register at mount and unregister at unmount; the host pushes a new
// value after every size or theme change.
//
// **Why a side table and not a `Node` field.** An environment value is a component's, not a node's,
// and a component is not a scene node: the generated base owns the field and the setter. The set is
// the host's, so it dies with the window, exactly like `LayoutObserverSet`.
//
// **Header-only on purpose.** The preview's session and every canvas test target compile the
// session sources directly rather than linking a library, so an out-of-line definition would need
// `tessera_responsive` on a dozen link lines. The set is a vector of three-word records, so
// inlining it costs nothing and keeps the dependency graph honest.
//
// UI thread only, like everything it is called from.
class EnvironmentSet {
public:
    EnvironmentSet() = default;
    EnvironmentSet(const EnvironmentSet&) = delete;
    EnvironmentSet& operator=(const EnvironmentSet&) = delete;

    void reserve(std::size_t consumers) {
        consumers_.reserve(consumers);
    }

    // Registers `consumer` (idempotent on the same `context` + `provider`). The consumer must
    // outlive its registration: a generated component detaches in `unmount()`.
    void attach(const EnvironmentConsumer& consumer) {
        for (const EnvironmentConsumer& existing : consumers_) {
            if (existing.context == consumer.context && existing.provider == consumer.provider) {
                return; // idempotent: a rebuild that re-attaches the same component is a no-op
            }
        }
        consumers_.push_back(consumer);
        // A component mounted after the host pushed starts at the value in force, not at the
        // field's initial one.
        for (const auto& [provider, value] : values_) {
            if (provider == consumer.provider && consumer.set != nullptr) {
                consumer.set(consumer.context, value);
            }
        }
    }

    void attach(const EnvironmentMediaConsumer& consumer) {
        for (const EnvironmentMediaConsumer& existing : media_consumers_) {
            if (existing.context == consumer.context && existing.set == consumer.set) {
                return;
            }
        }
        media_consumers_.push_back(consumer);
        if (media_ && consumer.set != nullptr) {
            consumer.set(consumer.context, *media_);
        }
    }

    // Every registration of one component.
    void detach_all(const void* context) {
        std::erase_if(consumers_,
                      [context](const EnvironmentConsumer& c) { return c.context == context; });
        std::erase_if(media_consumers_, [context](const EnvironmentMediaConsumer& c) {
            return c.context == context;
        });
    }

    // The media context changed (size, scheme, reduced motion, fold): every query re-evaluates.
    void push_media(const style::MediaContext& media) {
        media_ = media;
        for (const EnvironmentMediaConsumer& consumer : media_consumers_) {
            if (consumer.set != nullptr) {
                consumer.set(consumer.context, *media_);
            }
        }
    }

    void detach(const EnvironmentConsumer& consumer) {
        consumers_.erase(std::remove_if(consumers_.begin(), consumers_.end(),
                                        [&](const EnvironmentConsumer& existing) {
                                            return existing.context == consumer.context &&
                                                   existing.provider == consumer.provider;
                                        }),
                         consumers_.end());
    }

    // The host's answer to a **writable** environment hook (`useThemeState`'s `setTheme`,
    // jsx-subset-v1.md section 7.1). A generated component that reads a writable value lowers
    // `setX(v)` to a request on its attached set, because a component never writes the value the
    // host owns: the host validates `v` and, if it accepts, pushes the new value back through
    // `push`. The request carries the provider (`theme`) and the requested value; the host installs
    // it (`AppHost::environment_values().set_request(...)`). A null request means no host is
    // attached, and a request is a no-op rather than a dropped call, mirroring an unset service.
    using RequestFn = void (*)(void* context, std::string_view provider, std::string_view value);
    void set_request(RequestFn request, void* context) {
        request_ = request;
        request_context_ = context;
    }

    // Asks the host to make `value` the active value of `provider`. Returns false when no host
    // installed a request handler (an unattached window) or the host rejected the value (an unknown
    // theme id). Never re-enters `push` synchronously in a way a caller could observe as an
    // imbalance: the host decides whether a push follows.
    bool request(std::string_view provider, std::string_view value) const {
        if (request_ == nullptr) {
            return false;
        }
        request_(request_context_, provider, value);
        return true;
    }

    // Pushes `value` to every consumer of `provider`, in attach (mount) order. A consumer whose
    // generated setter is equality-gated turns an unchanged value into a no-op, so a resize that
    // stays inside one class costs one string comparison per consumer and no re-render.
    std::size_t push(std::string_view provider, std::string_view value) {
        retain(provider, value);
        std::size_t pushed = 0;
        for (const EnvironmentConsumer& consumer : consumers_) {
            if (consumer.provider != provider || consumer.set == nullptr) {
                continue;
            }
            consumer.set(consumer.context, value);
            ++pushed;
        }
        return pushed;
    }

    [[nodiscard]] std::size_t size() const {
        return consumers_.size();
    }
    [[nodiscard]] std::size_t size_of(std::string_view provider) const {
        return static_cast<std::size_t>(
            std::count_if(consumers_.begin(), consumers_.end(),
                          [&](const EnvironmentConsumer& c) { return c.provider == provider; }));
    }

private:
    void retain(std::string_view provider, std::string_view value) {
        for (auto& entry : values_) {
            if (entry.first == provider) {
                entry.second = value;
                return;
            }
        }
        values_.emplace_back(std::string(provider), std::string(value));
    }

    std::vector<std::pair<std::string, std::string>> values_; // the last push per provider
    std::optional<style::MediaContext> media_;
    std::vector<EnvironmentMediaConsumer> media_consumers_;
    std::vector<EnvironmentConsumer> consumers_; // attach order
    RequestFn request_ = nullptr;
    void* request_context_ = nullptr;
};

// A component's registration in a set it joined through its scheduler: leaving the scene (or being
// destroyed) takes its consumers out, whichever of the component and the window dies first.
class EnvironmentRegistration {
public:
    EnvironmentRegistration() = default;
    EnvironmentRegistration(const EnvironmentRegistration&) = delete;
    EnvironmentRegistration& operator=(const EnvironmentRegistration&) = delete;
    ~EnvironmentRegistration() {
        reset();
    }

    void bind(const std::shared_ptr<EnvironmentSet>& set, const void* context) {
        reset();
        set_ = set;
        context_ = context;
    }
    void reset() {
        if (const std::shared_ptr<EnvironmentSet> set = set_.lock()) {
            set->detach_all(context_);
        }
        set_.reset();
    }

private:
    std::weak_ptr<EnvironmentSet> set_;
    const void* context_ = nullptr;
};

} // namespace tessera::ui::responsive
