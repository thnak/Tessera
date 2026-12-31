// SPDX-License-Identifier: MIT
//
// The preview session's async effects and handler tasks (ADR-104, ADR-124,
// jsx-subset-v1-jsx.md sections 12.2 and 12.3): the session is the host of `eval::TaskRunner`,
// which walks an `async` body -- awaits, `try`, `Promise` joins -- that the evaluator treats
// as no-ops. An awaited call goes through `Options::service_request`; ordinary actions go
// through the session's own evaluator path, so prop sinks and the budget are the dispatch path's.

#include "scene_session.hpp"
#include "scene_session_slots.hpp"

#include <algorithm>
#include <span>
#include <utility>

namespace tessera::compiler::codegen::cli {
namespace {

const ir::Handler* find_handler(const ir::Component& component, const std::string& id) {
    for (const ir::Handler& handler : component.handlers) {
        if (handler.id == id) {
            return &handler;
        }
    }
    return nullptr;
}

} // namespace

void PreviewSession::start_effects() {
    if (!built_ || in_effect_drive_ || in_timer_fire_) {
        return;
    }
    const ir::Component& component = component_;
    if (effect_deps_.size() != component.effects.size()) {
        effect_deps_.assign(component.effects.size(), PreviewEffectDeps{});
    }
    // Frame 0 is the root: its scope is `scope_`, and `frames_[0].scope` points at it.
    eval::Scope& root_scope = *frames_.front().scope;
    for (std::size_t index = 0; index < component.effects.size(); ++index) {
        const ir::Effect& effect = component.effects[index];
        std::vector<eval::Value> now;
        now.reserve(effect.deps.size());
        for (const std::string& dep : effect.deps) {
            const auto found = root_scope.find(dep);
            now.push_back(found != root_scope.end() ? found->second : eval::Value::null());
        }
        PreviewEffectDeps& last = effect_deps_[index];
        if (last.values && last.values->size() == now.size() &&
            std::ranges::equal(*last.values, now, [](const eval::Value& a, const eval::Value& b) {
                return eval::identical(a, b);
            })) {
            continue;
        }
        last.values = now;
        if (!effect.async) {
            // Sync (ADR-104): the previous run's cleanup and timers end before the new body
            // runs — the generated `update_effects()` order.
            run_sync_effect_cleanup(index);
            if (++effect_runs_ > options_.max_effect_runs) {
                tasks_.fail("the effect run limit is spent");
                continue;
            }
            run_sync_effect(index);
            continue;
        }
        // A changed dependency cancels the run in flight: it never reaches its next setter.
        tasks_.cancel(scope_, &effect);
        if (++effect_runs_ > options_.max_effect_runs) {
            tasks_.fail("the effect run limit is spent");
            continue;
        }
        const ir::Handler* handler = find_handler(component_, effect.handler);
        if (handler == nullptr) {
            tasks_.fail("the effect has no handler");
            continue;
        }
        const bool was_driving = in_effect_drive_;
        in_effect_drive_ = true;
        (void)tasks_.start(eval::TaskStart{&scope_,
                                           &effect,
                                           &handler->actions,
                                           {},
                                           eval::stale_keys(component_, handler->actions)});
        in_effect_drive_ = was_driving;
    }
}

void PreviewSession::cancel_effects() {
    tasks_.cancel_all();
    // Unmount (ADR-104): sync cleanups run in reverse effect order, then every timer is
    // disarmed — the generated `unmount()`. A cleanup that sets state marks the tree dirty;
    // the caller (the destructor) lets it die with the session.
    if (built_ && !component_.effects.empty() && effect_deps_.size() == component_.effects.size()) {
        for (std::size_t index = component_.effects.size(); index-- > 0;) {
            if (!component_.effects[index].async) {
                run_sync_effect_cleanup(index);
            }
        }
    }
    for (auto& [id, slot] : timer_slots_) {
        timer_host_.disarm(slot);
    }
    (void)timers_.clear();
}

void PreviewSession::advance(std::uint64_t ms) {
    clock_.advance(static_cast<double>(ms) / 1000.0);
    // One shared budget for this call (ADR-104): every async drive and every timer firing
    // charges it (`charge_timer_firing`), so a task re-sleeping 0 forever and a
    // self-rearming 0-delay timeout alike stop at the same run limit instead of spinning
    // inside one advance. Order, mirroring `RuntimeLoop::tick()` (completions, then timers):
    // async runs resume first, then due timers fire; a timer armed DURING a firing with a
    // deadline at or before now fires in this same advance (the queue re-scans after each
    // callback), charged one by one until the budget refuses. One rebuild after everything:
    // a scripted advance observes a single consistent frame. Callbacks run with
    // `in_timer_fire_` set, so a rebuild they trigger does not start effects mid-firing.
    advance_budget_ = 0;
    const bool was_driving = in_effect_drive_;
    in_effect_drive_ = true;
    tasks_.advance(ms, [this] { return charge_timer_firing(); });
    in_effect_drive_ = was_driving;
    in_timer_fire_ = true;
    (void)timers_.fire_due(clock_.now_seconds());
    in_timer_fire_ = false;
    advance_budget_ = 0;
    if (dirty_) {
        dirty_ = false;
        rebuild();
    }
}

bool PreviewSession::task_scope_alive(const eval::Scope& scope) const {
    return std::ranges::any_of(
        frames_, [&](const SceneInstanceFrame& frame) { return frame.scope == &scope; });
}

bool PreviewSession::run_task_action(eval::Scope& scope, const ir::Action& action) {
    const auto frame = std::ranges::find(frames_, &scope, &SceneInstanceFrame::scope);
    if (frame == frames_.end() ||
        !run_actions_slice(static_cast<std::size_t>(frame - frames_.begin()), {&action, 1})) {
        return false;
    }
    dirty_ = true;
    return true;
}

std::expected<eval::Value, std::string>
PreviewSession::request_service(const std::string& target, const std::string& method,
                                const std::vector<eval::Value>& args) {
    if (const ir::Service* service = options_.host != nullptr ? service_of(target) : nullptr) {
        if (auto reply = options_.host->request(*service, method, args)) {
            pending_call_ = reply->pending;
            return std::move(reply->value);
        }
    }
    if (!options_.service_request) {
        return std::unexpected(std::string("no service request function is installed"));
    }
    return options_.service_request(target, method, args);
}

std::optional<std::expected<eval::Value, std::string>>
PreviewSession::poll_service(std::uint64_t ticket) {
    return options_.host != nullptr ? options_.host->poll(ticket) : std::nullopt;
}

} // namespace tessera::compiler::codegen::cli
