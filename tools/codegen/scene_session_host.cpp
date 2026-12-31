// SPDX-License-Identifier: MIT
//
// The session's half of the host seam (scene_host.hpp): service calls go to the host, `useStorage`
// cells are written to it, and the cells of component instances are captured and seeded.

#include "scene_persist.hpp"
#include "scene_session.hpp"

#include <algorithm>
#include <utility>

namespace tessera::compiler::codegen::cli {
namespace {

const ir::Service* find_service(const ir::Component& component, std::string_view id) {
    for (const ir::Service& service : component.services) {
        if (service.id == id) {
            return &service;
        }
    }
    return nullptr;
}

} // namespace

void PreviewSession::attach_host() {
    // Field-array actions arrive here too (ADR-165), host or not.
    evaluator_.set_service_call_sink(&PreviewSession::on_service_call, this);
    if (options_.host != nullptr) {
        router_.set_link_handler([this](tessera::ui::Node&, std::string_view href) {
            options_.host->open_link(href);
            dirty_ = true;
        });
    }
}

void PreviewSession::on_service_call(void* context, const std::string& target,
                                     const std::string& method,
                                     const std::vector<eval::Value>& args) {
    auto& self = *static_cast<PreviewSession*>(context);
    if (target.starts_with("array::")) { // ADR-165: the evaluator reports them as host actions
        self.field_arrays_.queue(self.running_frame_, target, method, args);
        self.dirty_ = true;
        return;
    }
    const ir::Service* service = self.options_.host != nullptr ? self.service_of(target) : nullptr;
    if (service != nullptr && self.options_.host->call(*service, method, args)) {
        self.dirty_ = true;
    }
}

// The running frame's component names the service; a task that resumed later may run under
// another frame, so the other components are the fallback.
const ir::Service* PreviewSession::service_of(const std::string& target) const {
    const ir::Service* service = nullptr;
    if (running_frame_ < frames_.size()) {
        service = find_service(*frames_[running_frame_].component, target);
    }
    for (std::size_t index = 0; service == nullptr && index < module_.components.size(); ++index) {
        service = find_service(module_.components[index], target);
    }
    return service;
}

bool PreviewSession::is_native(const std::string& handler_id, std::size_t frame) const {
    if (options_.host == nullptr || !handler_id.starts_with("bind::")) {
        return false;
    }
    const ir::Component& owner = *frames_[frame].component;
    return std::ranges::any_of(module_.bindings, [&](const ir::Binding& binding) {
        return binding.id == handler_id && !binding.preview &&
               (binding.component == owner.name || binding.component == owner.id);
    });
}

bool PreviewSession::run_native(const std::string& handler_id, std::size_t frame,
                                const std::vector<eval::Value>& args) {
    if (!is_native(handler_id, frame)) {
        return false;
    }
    if (options_.host->native(frames_[frame].component->name,
                              std::string_view(handler_id).substr(6), args)) {
        ran_.push_back(handler_id);
        dirty_ = true;
    } else {
        unrun_.push_back(handler_id);
    }
    return true;
}

bool PreviewSession::resume_pending() {
    const bool was_driving = in_effect_drive_;
    in_effect_drive_ = true;
    const bool ran = tasks_.poll();
    in_effect_drive_ = was_driving;
    if (dirty_) {
        dirty_ = false;
        rebuild();
    }
    return ran;
}

// Seeds the instance scopes from the carried cells by the P4 rule, before the first build.
void PreviewSession::seed_instances() {
    if (options_.carried_instances == nullptr) {
        return;
    }
    std::vector<std::string> live;
    live.reserve(module_.components.size());
    for (const ir::Component& component : module_.components) {
        live.push_back(component.component_id);
    }
    for (const CarriedInstance& instance : *options_.carried_instances) {
        if (instance.state.cells.empty()) {
            continue;
        }
        const std::string& id = instance.state.cells.front().key.component_id;
        const auto owner =
            std::find_if(module_.components.begin(), module_.components.end(),
                         [&](const ir::Component& c) { return c.component_id == id; });
        eval::Scope scope;
        if (owner != module_.components.end()) {
            const StateCarryReport report = apply_state(*owner, instance.state, live, scope);
            carry_report_.carried += report.carried;
            carry_report_.dropped_cell += report.dropped_cell;
            carry_report_.dropped_type += report.dropped_type;
        } else {
            carry_report_.dropped_component += instance.state.cells.size();
        }
        for (const CarriedCell& cell : instance.state.cells) {
            if (!scope.contains(cell.key.cell_id)) {
                dropped_cells_.push_back(instance.path + " " + cell.key.cell_id);
            }
        }
        instance_scopes_[instance.path] = std::move(scope);
    }
}

std::vector<CarriedInstance> PreviewSession::capture_instances() const {
    std::vector<CarriedInstance> out;
    for (const SceneInstanceFrame& frame : frames_) {
        if (frame.key.empty() || frame.component == nullptr || frame.scope == nullptr) {
            continue;
        }
        CarriedState state = capture_state(*frame.component, *frame.scope);
        if (!state.cells.empty()) {
            out.push_back({frame.key, std::move(state)});
        }
    }
    return out;
}

void PreviewSession::track_persisted() {
    persisted_.clear();
    if (options_.host == nullptr) {
        return;
    }
    for (const SceneInstanceFrame& frame : frames_) {
        for (const ir::State& state : frame.component->state) {
            if (state.persist_key.empty()) {
                continue;
            }
            const auto found = frame.scope->find(state.id);
            if (found == frame.scope->end()) {
                continue;
            }
            if (auto text = encode_persisted(found->second, state.persist_json)) {
                persisted_.push_back({frame.scope, state.id, state.persist_key, std::move(*text),
                                      state.persist_json});
            }
        }
    }
}

void PreviewSession::flush_persisted() {
    for (Persisted& cell : persisted_) {
        const auto found = cell.scope->find(cell.cell);
        if (found == cell.scope->end()) {
            continue;
        }
        auto text = encode_persisted(found->second, cell.json);
        if (text && *text != cell.text) {
            cell.text = *text;
            options_.host->store(cell.key, std::move(*text));
        }
    }
}

} // namespace tessera::compiler::codegen::cli
