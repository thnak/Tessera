// SPDX-License-Identifier: MIT
//
// The async effects and handler tasks of a sandbox instance (ADR-104, ADR-124,
// docs/specs/jsx-subset-v1-jsx.md sections 12.2 and 12.3): the instance is the host of
// `eval::TaskRunner`, which walks an `async` body the evaluator treats as no-ops. An awaited
// call goes through the service channel (grant, per-frame budget, call log).

#include "genui_instance.hpp"

#include <algorithm>

namespace tessera::genui_spike {
namespace {

const compiler::ir::Handler* find_handler(const compiler::ir::Component& component,
                                          const std::string& id) {
    const auto found = std::ranges::find(component.handlers, id, &compiler::ir::Handler::id);
    return found == component.handlers.end() ? nullptr : &*found;
}

} // namespace

void Instance::start_effects() {
    const compiler::ir::Component& component = unit_->selected();
    if (effect_deps_.size() != component.effects.size()) {
        effect_deps_.assign(component.effects.size(), std::nullopt);
    }
    for (std::size_t index = 0; index < component.effects.size(); ++index) {
        const compiler::ir::Effect& effect = component.effects[index];
        if (!effect.async) {
            continue;
        }
        std::vector<eval::Value> now;
        for (const std::string& dep : effect.deps) {
            const auto found = scope_.find(dep);
            now.push_back(found != scope_.end() ? found->second : eval::Value::null());
        }
        const auto& last = effect_deps_[index];
        if (last && last->size() == now.size() &&
            std::ranges::equal(*last, now, [](const eval::Value& a, const eval::Value& b) {
                return eval::identical(a, b);
            })) {
            continue;
        }
        effect_deps_[index] = std::move(now);
        // A changed dependency cancels the run in flight: the runner drops it, so it never
        // reaches its next setter.
        tasks_.cancel(scope_, &effect);
        if (++effect_runs_ > options_.limits.max_effect_runs) {
            tasks_.fail("the effect run limit is spent");
            continue;
        }
        const compiler::ir::Handler* handler = find_handler(component, effect.handler);
        if (handler == nullptr) {
            tasks_.fail("the effect has no handler");
            continue;
        }
        (void)tasks_.start(eval::TaskStart{&scope_,
                                           &effect,
                                           &handler->actions,
                                           {},
                                           eval::stale_keys(component, handler->actions)});
    }
}

void Instance::cancel_effects() {
    tasks_.cancel_all();
}

void Instance::advance(std::uint64_t ms) {
    tasks_.advance(ms, [] { return true; });
}

bool Instance::task_scope_alive(const eval::Scope& scope) const {
    return &scope == &scope_ || std::ranges::any_of(frames_, [&](const cli::SceneInstanceFrame& f) {
        return f.scope == &scope;
    });
}

bool Instance::run_task_action(eval::Scope& scope, const compiler::ir::Action& action) {
    const auto frame = std::ranges::find(frames_, &scope, &cli::SceneInstanceFrame::scope);
    const std::size_t index =
        frame != frames_.end() ? static_cast<std::size_t>(frame - frames_.begin()) : 0;
    if (!run_actions(index, {&action, 1}, &scope)) {
        return false;
    }
    dirty_ = true;
    return true;
}

std::expected<eval::Value, std::string>
Instance::request_service(const std::string& target, const std::string& method,
                          const std::vector<eval::Value>& args) {
    if (options_.channel == nullptr) {
        return std::unexpected(std::string("no service channel is installed"));
    }
    return options_.channel->request(*this, target, method, args);
}

} // namespace tessera::genui_spike
