// SPDX-License-Identifier: MIT

#include "genui_hot_reload.hpp"

#if defined(TESSERA_GENUI_HOT_RELOAD)

#include <utility>

namespace tessera::genui_spike {
namespace {

namespace ir = tessera::compiler::ir;

void add(std::string& out, std::string_view kind, const std::string& id, std::string_view detail) {
    out.append(kind);
    out.push_back(':');
    out.append(id);
    out.push_back(':');
    out.append(detail);
    out.push_back(';');
}

std::string count(std::size_t value) {
    return std::to_string(value);
}

} // namespace

std::string hook_layout(const ir::Component& component) {
    std::string out;
    add(out, "component", component.id, component.component_id);
    for (const ir::State& state : component.state) {
        add(out, "state", state.id, state.type);
    }
    for (const ir::Ref& ref : component.refs) {
        add(out, "ref", ref.id, count(ref.aliases.size()));
    }
    for (const ir::AnimatedValue& animated : component.animated_values) {
        add(out, "anim", animated.id, animated.type);
    }
    for (const ir::Effect& effect : component.effects) {
        add(out, "effect", effect.id, count(effect.deps.size()) + (effect.async ? ",async" : ""));
    }
    for (const ir::Environment& environment : component.environment) {
        add(out, "env", environment.id, environment.type);
    }
    for (const ir::Behavior& behavior : component.behaviors) {
        add(out, "behavior", behavior.id, behavior.hook);
    }
    for (const ir::Service& service : component.services) {
        add(out, "service", service.id, service.registry_id);
    }
    for (const ir::Resource& resource : component.resources) {
        add(out, "resource", resource.id,
            resource.service + "," + resource.method + "," + resource.type);
    }
    for (const ir::Observable& observable : component.observables) {
        add(out, "observable", observable.id,
            observable.service + "," + observable.member + "," + observable.type);
    }
    for (const ir::Mutation& mutation : component.mutations) {
        add(out, "mutation", mutation.id, mutation.service + "," + mutation.method);
    }
    return out;
}

std::string hook_layout(const ir::IrModule& module) {
    std::string out;
    for (const ir::Component& component : module.components) {
        out += hook_layout(component);
        out.push_back('\n');
    }
    return out;
}

HotReloader::HotReloader(Options options)
    : options_(std::move(options)) {}

HotReloader::~HotReloader() = default;

std::unique_ptr<Instance>
HotReloader::make_instance(std::shared_ptr<const CompiledUnit> unit) const {
    return std::make_unique<Instance>(std::move(unit), options_.style, options_.instance);
}

std::optional<Diagnostic> HotReloader::load(std::string_view source) {
    if (options_.package == nullptr) {
        return Diagnostic{"GENUI_HOT_RELOAD", "hot-reload", "no package sources are staged"};
    }
    auto compiled = compile(source, *options_.package, options_.compile);
    if (!compiled) {
        return compiled.error();
    }
    auto next = make_instance(*compiled);
    if (auto failed = next->build()) {
        return *failed;
    }
    unit_ = std::move(*compiled);
    instance_ = std::move(next);
    return std::nullopt;
}

std::expected<HotReloader::Report, Diagnostic> HotReloader::reload(std::string_view source) {
    if (options_.package == nullptr) {
        return std::unexpected(
            Diagnostic{"GENUI_HOT_RELOAD", "hot-reload", "no package sources are staged"});
    }
    auto compiled = compile(source, *options_.package, options_.compile);
    if (!compiled) {
        return std::unexpected(compiled.error());
    }
    const bool same_layout =
        instance_ != nullptr && hook_layout(unit_->module) == hook_layout((*compiled)->module);
    std::optional<State> carried;
    if (same_layout) {
        carried = instance_->capture();
    }
    auto next = make_instance(*compiled);
    if (carried) {
        next->restore(*carried);
    }
    // A build failure leaves the previous instance and tree in place, like every other failure.
    if (auto failed = next->build()) {
        return std::unexpected(*failed);
    }
    unit_ = std::move(*compiled);
    instance_ = std::move(next);
    return Report{carried.has_value(), !same_layout};
}

} // namespace tessera::genui_spike

#endif // TESSERA_GENUI_HOT_RELOAD
