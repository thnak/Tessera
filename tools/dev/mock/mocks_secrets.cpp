// SPDX-License-Identifier: MIT
//
// Secrets a secure field filled stay out of the trace and the saved state (decisions/ADR-164): the
// arguments the compiler marks are replaced, and so is any later echo of them.

#include "mock/mocks.hpp"

#include <algorithm>

namespace tessera::dev::mock {
namespace {

constexpr std::size_t kMaxSecretValues = 64;
// Below this a secret is only matched whole: a one-digit PIN cell must not blank every digit.
constexpr std::size_t kMinSubstring = 4;

} // namespace

bool Mocks::holds_secret(std::string_view text) const {
    return std::ranges::any_of(secret_values_, [&](const std::string& value) {
        return value.size() < kMinSubstring ? text == value
                                            : text.find(value) != std::string_view::npos;
    });
}

Json Mocks::scrubbed(Json json, std::string_view with) const {
    if (secret_values_.empty()) {
        return json;
    }
    if (const auto text = json.as_string()) {
        return holds_secret(*text) ? Json::string(std::string(with)) : json;
    }
    if (Json::Array* items = json.as_array()) {
        for (Json& item : *items) {
            item = scrubbed(std::move(item), with);
        }
    } else if (Json::Object* members = json.as_object()) {
        for (Json::Member& member : *members) {
            member.second = scrubbed(std::move(member.second), with);
        }
    }
    return json;
}

Json Mocks::withhold(const ir::Service& service, std::string_view method,
                     const std::vector<eval::Value>& args, Json json) {
    const std::uint64_t mask = secrets_.secret_arguments(service.type, method);
    Json::Array* items = json.as_array();
    if (mask == 0 || items == nullptr) {
        return scrubbed(std::move(json), "<secret>");
    }
    for (std::size_t i = 0; i < args.size() && i < 64; ++i) {
        const std::string* text = args[i].as_string();
        if ((mask & (std::uint64_t{1} << i)) != 0 && text != nullptr && !text->empty() &&
            secret_values_.size() < kMaxSecretValues &&
            std::ranges::find(secret_values_, *text) == secret_values_.end()) {
            secret_values_.push_back(*text);
        }
    }
    for (std::size_t i = 0; i < items->size() && i < 64; ++i) {
        if ((mask & (std::uint64_t{1} << i)) != 0) {
            (*items)[i] = Json::string("<secret>");
        }
    }
    return scrubbed(std::move(json), "<secret>");
}

} // namespace tessera::dev::mock
