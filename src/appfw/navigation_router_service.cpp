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
      search_(scheduler, std::string()),
      hash_(scheduler, std::string()),
      pattern_(scheduler, initial_pattern(controller)),
      scheduler_(&scheduler),
      route_subscription_(controller.route().subscribe(&NavRouterService::on_route, this)) {}

void NavRouterService::on_route(void* context, const RouteSnapshot& snapshot) {
    static_cast<NavRouterService*>(context)->publish(snapshot.entry);
}

void NavRouterService::publish(const NavEntry& entry) {
    if (const RouteDef* route = controller_->table().find(entry.route_id); route != nullptr) {
        pathname_.set(path_for(*route, entry.params));
        pattern_.set(route->path);
    }
    for (auto& [key, observable] : params_) {
        observable->set(param_of(&entry, key));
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
    // policy, so there is nothing to record.
    (void)controller_->back();
    last_error_ = NavigationErrorCode::None;
}

} // namespace tessera::appfw
