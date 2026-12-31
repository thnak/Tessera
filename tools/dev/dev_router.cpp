// SPDX-License-Identifier: MIT

#include "dev_router.hpp"
#include "tessera/compiler/ir/node.hpp"

#include <algorithm>
#include <set>

namespace tessera::dev {
namespace {

namespace appfw = tessera::appfw;

constexpr std::size_t kMaxHistory = 64;

struct Collector {
    std::set<std::string> reads; // `obs::` ids that read the active pattern
    std::vector<std::string>& out;

    void expr(const ir::Expr* value) {
        if (value == nullptr) {
            return;
        }
        if (value->kind == ir::ExprKind::Binary && value->operands.size() == 2 &&
            (value->op == "==" || value->op == "===")) {
            for (int side = 0; side < 2; ++side) {
                const ir::Expr* ref = value->operands[side].get();
                const ir::Expr* literal = value->operands[1 - side].get();
                if (ref == nullptr || literal == nullptr || ref->kind != ir::ExprKind::Ref ||
                    literal->kind != ir::ExprKind::Literal || !reads.contains(ref->id)) {
                    continue;
                }
                const auto* text = std::get_if<std::string>(&literal->literal);
                if (text != nullptr && text->starts_with('/') &&
                    std::find(out.begin(), out.end(), *text) == out.end()) {
                    out.push_back(*text);
                }
            }
        }
        for (const ir::ExprPtr& operand : value->operands) {
            expr(operand.get());
        }
    }

    // The IR tree is as deep as the source's JSX, which the front end bounds.
    void node(const ir::Node& value) {
        expr(value.condition.get());
        for (const ir::Node& child : value.children) {
            node(child);
        }
        if (value.fallback != nullptr) {
            node(*value.fallback);
        }
    }
};

} // namespace

std::vector<std::string> route_patterns(const ir::IrModule& module) {
    std::vector<std::string> out;
    for (const ir::Component& component : module.components) {
        Collector collector{{}, out};
        for (const ir::Observable& observable : component.observables) {
            if (observable.member == "pattern") {
                collector.reads.insert(observable.id);
            }
        }
        if (!collector.reads.empty()) {
            collector.node(component.root);
        }
    }
    return out;
}

void DevRouter::load(const ir::IrModule& module) {
    patterns_ = route_patterns(module);
    table_.reset();
    if (patterns_.empty()) {
        return;
    }
    appfw::RouteTableConfig config;
    for (std::size_t index = 0; index < patterns_.size(); ++index) {
        appfw::RouteDef route;
        route.id = "r" + std::to_string(index);
        route.path = patterns_[index];
        if (patterns_[index] == "/not-found" || config.not_found_route.empty()) {
            config.not_found_route = route.id;
        }
        if (patterns_[index] == "/") {
            config.initial_route = route.id;
        }
        config.routes.push_back(std::move(route));
    }
    if (config.initial_route.empty()) {
        config.initial_route = "r0";
    }
    if (auto table = appfw::RouteTable::create(std::move(config))) {
        table_ = std::move(*table);
    }
}

void DevRouter::reset(std::vector<std::string> history) {
    history_ = std::move(history);
    forward_.clear();
    if (history_.empty()) {
        history_.emplace_back("/");
    }
}

void DevRouter::push(std::string_view path) {
    // A push of the active path is ignored, the navigation module's default duplicate policy.
    if (!history_.empty() && history_.back() == path) {
        return;
    }
    if (history_.size() >= kMaxHistory) {
        history_.erase(history_.begin() + 1);
    }
    history_.emplace_back(path);
    forward_.clear();
}

void DevRouter::replace(std::string_view path) {
    history_.back() = std::string(path);
}

bool DevRouter::back() {
    if (history_.size() < 2) {
        return false;
    }
    forward_.push_back(std::move(history_.back()));
    history_.pop_back();
    return true;
}

bool DevRouter::forward() {
    if (forward_.empty()) {
        return false;
    }
    history_.push_back(std::move(forward_.back()));
    forward_.pop_back();
    return true;
}

std::string DevRouter::pathname() const {
    const std::string& location = history_.back();
    return location.substr(0, location.find_first_of("?#"));
}

std::optional<appfw::RouteMatch> DevRouter::match() const {
    if (!table_) {
        return std::nullopt;
    }
    auto found = table_->match(history_.back());
    if (!found) {
        return std::nullopt;
    }
    return std::move(*found);
}

std::string DevRouter::pattern() const {
    if (const auto found = match()) {
        return found->matched_path;
    }
    // An unknown route shows the not-found screen when the program has one.
    const bool has_not_found =
        std::find(patterns_.begin(), patterns_.end(), "/not-found") != patterns_.end();
    return has_not_found ? "/not-found" : std::string();
}

std::string DevRouter::param(std::string_view name) const {
    if (const auto found = match()) {
        if (const std::string* value = appfw::find_param(found->params, name)) {
            return *value;
        }
    }
    return {};
}

std::string DevRouter::query(std::string_view name) const {
    if (const auto found = match()) {
        if (const std::string* value = appfw::find_param(found->query, name)) {
            return *value;
        }
    }
    return {};
}

} // namespace tessera::dev
