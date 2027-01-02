// SPDX-License-Identifier: MIT

#include "tessera/appfw/router_service.hpp"

namespace tessera::appfw {
namespace {

bool is_unreserved(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
           c == '.' || c == '_' || c == '~';
}

void append_encoded(std::string& out, std::string_view value) {
    constexpr std::string_view kHex = "0123456789ABCDEF";
    for (const char c : value) {
        if (is_unreserved(c)) {
            out += c;
        } else {
            const auto byte = static_cast<unsigned char>(c);
            out += '%';
            out += kHex[byte >> 4];
            out += kHex[byte & 0x0F];
        }
    }
}

// Reverse routing: the path a route pattern and its params stand for. An optional param without a
// value drops its segment; a wildcard is not carried by an entry, so it drops too.
std::string path_for(const RouteDef& route, const ParamMap& params) {
    std::string path;
    std::string_view rest = route.path;
    while (!rest.empty()) {
        const std::size_t slash = rest.find('/', 1);
        const std::string_view segment =
            rest.substr(1, slash == std::string_view::npos ? std::string_view::npos : slash - 1);
        rest = slash == std::string_view::npos ? std::string_view{} : rest.substr(slash);
        if (segment == "*") {
            continue;
        }
        if (!segment.empty() && segment.front() == ':') {
            std::string_view name = segment.substr(1);
            if (!name.empty() && name.back() == '?') {
                name.remove_suffix(1);
            }
            if (const std::string* value = find_param(params, name); value != nullptr) {
                path += '/';
                append_encoded(path, *value);
            }
            continue;
        }
        path += '/';
        path += segment;
    }
    return path.empty() ? "/" : path;
}

std::string param_of(const NavEntry* entry, std::string_view key) {
    const std::string* value = entry == nullptr ? nullptr : find_param(entry->params, key);
    return value == nullptr ? std::string() : *value;
}

std::string query_of(const NavEntry* entry, std::string_view key) {
    const std::string* value = entry == nullptr ? nullptr : find_param(entry->query, key);
    return value == nullptr ? std::string() : *value;
}

// A decimal integer that fits an int, else 0: the typed read of a query value.
int int_of(const std::string& text) noexcept {
    std::size_t at = 0;
    const bool negative = !text.empty() && text[0] == '-';
    if (negative) {
        at = 1;
    }
    if (at >= text.size()) {
        return 0;
    }
    long long value = 0;
    for (; at < text.size(); ++at) {
        if (text[at] < '0' || text[at] > '9') {
            return 0;
        }
        value = value * 10 + (text[at] - '0');
        if (value > 2147483647LL) {
            return 0;
        }
    }
    return static_cast<int>(negative ? -value : value);
}

// `?a=b&c=d` in entry order, or empty: react-router's `location.search`.
std::string search_of(const NavEntry& entry) {
    std::string search;
    for (const auto& [key, value] : entry.query) {
        search += search.empty() ? '?' : '&';
        append_encoded(search, key);
        search += '=';
        append_encoded(search, value);
    }
    return search;
}

std::string initial_pattern(const NavController& controller) {
    const NavEntry* entry = controller.active();
    const RouteDef* route = entry == nullptr ? nullptr : controller.table().find(entry->route_id);
    return route == nullptr ? std::string() : route->path;
}

std::string initial_path(const NavController& controller) {
    const NavEntry* entry = controller.active();
    const RouteDef* route = entry == nullptr ? nullptr : controller.table().find(entry->route_id);
    return route == nullptr ? std::string("/") : path_for(*route, entry->params);
}

} // namespace

NavRouterService::NavRouterService(NavController& controller, ui::UpdateScheduler& scheduler)
    : controller_(&controller),
      pathname_(scheduler, initial_path(controller)),
      search_(scheduler,
              controller.active() == nullptr ? std::string() : search_of(*controller.active())),
      hash_(scheduler, std::string()),
      pattern_(scheduler, initial_pattern(controller)),
      block_state_(scheduler, "unblocked"),
      scheduler_(&scheduler),
      route_subscription_(controller.route().subscribe(&NavRouterService::on_route, this)) {}

namespace {

ui::animation::ViewTransitionEffect effect_named(std::string_view effect) noexcept {
    using Effect = ui::animation::ViewTransitionEffect;
    if (effect == "circle-reveal") {
        return Effect::CircleReveal;
    }
    if (effect == "wipe") {
        return Effect::Wipe;
    }
    return effect == "slide" ? Effect::Slide : Effect::Crossfade;
}

} // namespace

void NavRouterService::set_route_effect(std::string_view pattern, std::string_view effect) {
    route_effects_.insert_or_assign(std::string(pattern), std::string(effect));
}

void NavRouterService::set_transition(std::string_view effect, int duration_ms,
                                      std::string_view easing, bool shared_elements) {
    namespace anim = ui::animation;
    if (effect == "none") {
        transition_active_ = false;
        controller_->set_transition_hook(nullptr, nullptr);
        return;
    }
    anim::ViewTransitionSpec spec;
    spec.effect = effect_named(effect);
    spec.duration_ms = duration_ms < 0 ? 0.0F : static_cast<float>(duration_ms);
    if (!easing.empty()) {
        const anim::EasingParseResult parsed = anim::parse_easing(easing);
        if (parsed.ok) {
            spec.easing = parsed.easing;
        }
    }
    // The controller ANDs its own and the route's opt-outs into the hook's flag; the Navigator's
    // opt-out joins them here.
    spec.shared_elements = shared_elements;
    transition_spec_ = spec;
    transition_active_ = true;
    controller_->set_transition_hook(&NavRouterService::on_transition, this);
}

void NavRouterService::on_transition(void* context, const NavEntry* from, const NavEntry& to,
                                     NavTransitionKind kind, bool shared_elements) {
    auto* self = static_cast<NavRouterService*>(context);
    if (self->transitions_ == nullptr) {
        return;
    }
    ui::animation::ViewTransitionSpec spec = self->transition_spec_;
    spec.shared_elements = spec.shared_elements && shared_elements;
    spec.reverse = kind == NavTransitionKind::Pop;
    // A pop takes the effect of the route it leaves: a screen goes out with the effect it came in.
    const NavEntry* const owner = kind == NavTransitionKind::Pop && from != nullptr ? from : &to;
    if (const RouteDef* route = self->controller_->table().find(owner->route_id);
        route != nullptr) {
        if (const auto found = self->route_effects_.find(route->path);
            found != self->route_effects_.end()) {
            if (found->second == "none") {
                return;
            }
            spec.effect = effect_named(found->second);
        }
    }
    // The route observables already scheduled the component updates; the host runs them between the
    // old capture and the new one (NavViewTransitionBridge does the same for a C++ app).
    self->transitions_->start([] {}, spec);
}

void NavRouterService::on_route(void* context, const RouteSnapshot& snapshot) {
    auto* self = static_cast<NavRouterService*>(context);
    self->publish(snapshot.entry);
    self->block_state_.set(snapshot.blocked ? "blocked" : "unblocked");
}

void NavRouterService::publish(const NavEntry& entry) {
    if (const RouteDef* route = controller_->table().find(entry.route_id); route != nullptr) {
        pathname_.set(path_for(*route, entry.params));
        pattern_.set(route->path);
    }
    for (auto& [key, observable] : params_) {
        observable->set(param_of(&entry, key));
    }
    search_.set(search_of(entry));
    for (auto& [key, observable] : queries_) {
        observable->set(query_of(&entry, key));
    }
    for (auto& [key, observable] : int_queries_) {
        observable->set(int_of(query_of(&entry, key)));
    }
}

Observable<int>& NavRouterService::query_int(std::string_view key) {
    auto found = int_queries_.find(key);
    if (found == int_queries_.end()) {
        found = int_queries_
                    .emplace(std::string(key),
                             std::make_unique<Observable<int>>(
                                 *scheduler_, int_of(query_of(controller_->active(), key))))
                    .first;
    }
    return *found->second;
}

Observable<std::string>& NavRouterService::query(std::string_view key) {
    auto found = queries_.find(key);
    if (found == queries_.end()) {
        found =
            queries_
                .emplace(std::string(key), std::make_unique<Observable<std::string>>(
                                               *scheduler_, query_of(controller_->active(), key)))
                .first;
    }
    return *found->second;
}

void NavRouterService::note(const std::expected<void, NavigationError>& result) noexcept {
    last_error_ = result ? NavigationErrorCode::None : result.error().code;
}

void NavRouterService::block(bool when) {
    manual_block_ = when;
    apply_blocking();
}

void NavRouterService::set_block(std::string_view key, bool when) {
    if (when) {
        block_keys_.emplace(key);
    } else if (const auto found = block_keys_.find(key); found != block_keys_.end()) {
        block_keys_.erase(found);
    }
    apply_blocking();
}

void NavRouterService::proceed() {
    note(controller_->proceed());
}

void NavRouterService::reset_block() {
    controller_->reset_block();
}

void NavRouterService::set_query(std::string_view key, std::string_view value) {
    note(controller_->set_query(key, value));
}

void NavRouterService::set_query2(std::string_view key1, std::string_view value1,
                                  std::string_view key2, std::string_view value2) {
    set_query(key1, value1);
    const NavigationErrorCode first = last_error_;
    set_query(key2, value2);
    if (first != NavigationErrorCode::None) {
        last_error_ = first;
    }
}

void NavRouterService::set_query3(std::string_view key1, std::string_view value1,
                                  std::string_view key2, std::string_view value2,
                                  std::string_view key3, std::string_view value3) {
    set_query2(key1, value1, key2, value2);
    const NavigationErrorCode first = last_error_;
    set_query(key3, value3);
    if (first != NavigationErrorCode::None) {
        last_error_ = first;
    }
}

void NavRouterService::set_query4(std::string_view key1, std::string_view value1,
                                  std::string_view key2, std::string_view value2,
                                  std::string_view key3, std::string_view value3,
                                  std::string_view key4, std::string_view value4) {
    set_query3(key1, value1, key2, value2, key3, value3);
    const NavigationErrorCode first = last_error_;
    set_query(key4, value4);
    if (first != NavigationErrorCode::None) {
        last_error_ = first;
    }
}

Observable<std::string>& NavRouterService::param(std::string_view key) {
    auto found = params_.find(key);
    if (found == params_.end()) {
        found =
            params_
                .emplace(std::string(key), std::make_unique<Observable<std::string>>(
                                               *scheduler_, param_of(controller_->active(), key)))
                .first;
    }
    return *found->second;
}

void NavRouterService::push(std::string_view path) {
    const auto result = controller_->push(path);
    last_error_ = result ? NavigationErrorCode::None : result.error().code;
}

void NavRouterService::replace(std::string_view path) {
    const auto result = controller_->replace(path);
    last_error_ = result ? NavigationErrorCode::None : result.error().code;
}

void NavRouterService::back() {
    // `back()` never fails: at-root and empty are reported outcomes, and the host applies its exit
    // policy. Only a held back (ADR-105) is recorded.
    const BackResult result = controller_->back();
    last_error_ = result.outcome == BackOutcome::Blocked ? NavigationErrorCode::Blocked
                                                         : NavigationErrorCode::None;
}

void NavRouterService::forward() {
    last_error_ = controller_->forward() == ForwardOutcome::Blocked ? NavigationErrorCode::Blocked
                                                                    : NavigationErrorCode::None;
}

} // namespace tessera::appfw
