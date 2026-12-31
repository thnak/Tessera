// SPDX-License-Identifier: MIT
//
// The navigation blocker and the query edit of `NavController` (docs/specs/navigation-v1.md
// section 4, ADR-105; issues #1528 and #1529), kept out of navigation_stack.cpp so each file is one
// responsibility.

#include "tessera/appfw/navigation_stack.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace tessera::appfw {

void NavController::set_blocking(bool blocking) {
    if (blocking_ == blocking) {
        return;
    }
    blocking_ = blocking;
    if (!blocking_ && held_.has_value()) {
        // The guard went away (the form was saved): what it held is moot.
        held_.reset();
        touch();
    }
}

void NavController::hold(Held request) {
    held_ = std::move(request);
    touch();
}

void NavController::reset_block() {
    if (held_.has_value()) {
        held_.reset();
        touch();
    }
}

std::expected<void, NavigationError> NavController::proceed() {
    if (!held_.has_value()) {
        return std::unexpected(NavigationError{NavigationErrorCode::NothingHeld, {}, 0});
    }
    Held request = std::move(*held_);
    held_.reset();
    touch();
    replaying_ = true;
    std::expected<void, NavigationError> result;
    switch (request.kind) {
    case Held::Kind::Record: {
        const auto outcome = record(std::move(request.entry), request.replace);
        if (!outcome.has_value()) {
            result = std::unexpected(outcome.error());
        }
        break;
    }
    case Held::Kind::Back:
        (void)back();
        break;
    case Held::Kind::PopTo:
        result = pop_to(request.target);
        break;
    case Held::Kind::Forward:
        (void)forward();
        break;
    }
    replaying_ = false;
    return result;
}

std::expected<void, NavigationError> NavController::set_query(std::string_view key,
                                                              std::string_view value) {
    if (entries_.empty()) {
        return std::unexpected(NavigationError{NavigationErrorCode::EmptyStack, {}, 0});
    }
    if (key.empty() || key.size() > kMaxQueryBytes || value.size() > kMaxQueryBytes) {
        return std::unexpected(
            NavigationError{NavigationErrorCode::CapacityExceeded, std::string(key), 0});
    }
    ParamMap& query = entries_.back().query;
    const auto found =
        std::ranges::find_if(query, [&](const auto& pair) { return pair.first == key; });
    if (value.empty()) {
        if (found != query.end()) {
            query.erase(found);
            touch();
        }
        return {};
    }
    if (found != query.end()) {
        if (found->second != value) {
            found->second = std::string(value);
            touch();
        }
        return {};
    }
    if (query.size() >= kMaxQueryKeys) {
        return std::unexpected(
            NavigationError{NavigationErrorCode::CapacityExceeded, std::string(key), 0});
    }
    query.emplace_back(std::string(key), std::string(value));
    touch();
    return {};
}

} // namespace tessera::appfw
