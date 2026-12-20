// SPDX-License-Identifier: MIT

#include "genui_cache.hpp"

#include <string>
#include <utility>

namespace tessera::genui_spike {
namespace {

namespace automation = tessera::ui::automation;

// Length-prefixed, so `"ab" + "c"` and `"a" + "bc"` cannot hash alike.
void append_field(std::string& out, std::string_view bytes) {
    out += std::to_string(bytes.size());
    out.push_back(':');
    out.append(bytes);
}

} // namespace

CacheKey make_key(std::string_view source, std::string_view stylesheet, const UnitSources* units,
                  const Versions& versions) {
    std::string canonical;
    canonical.reserve(source.size() + stylesheet.size() + 128);
    append_field(canonical, versions.subset);
    append_field(canonical, versions.package);
    append_field(canonical, versions.grant);
    append_field(canonical, source);
    append_field(canonical, stylesheet);
    // The host's resolvable origin set. Sorted paths make the order independent of staging order.
    const std::vector<std::string> paths =
        units != nullptr ? units->paths() : std::vector<std::string>{};
    append_field(canonical, std::to_string(paths.size()));
    for (const std::string& path : paths) {
        append_field(canonical, path);
        const std::string* text = units->find(path);
        append_field(canonical, text != nullptr ? std::string_view(*text) : std::string_view());
    }
    return CacheKey{automation::sha256(canonical), source.size()};
}

CacheKey make_key(std::string_view source, const Versions& versions) {
    return make_key(source, {}, nullptr, versions);
}

std::shared_ptr<const CompiledUnit> CompileCache::find(const CacheKey& key) {
    const auto found = entries_.find(key);
    if (found == entries_.end()) {
        ++misses_;
        return nullptr;
    }
    ++hits_;
    recency_.splice(recency_.begin(), recency_, found->second.order);
    return found->second.unit;
}

void CompileCache::put(const CacheKey& key, std::shared_ptr<const CompiledUnit> unit,
                       std::size_t cost_bytes) {
    if (const auto found = entries_.find(key); found != entries_.end()) {
        bytes_ -= found->second.cost;
        recency_.erase(found->second.order);
        entries_.erase(found);
    }
    recency_.push_front(key);
    entries_[key] = Entry{std::move(unit), cost_bytes, recency_.begin()};
    bytes_ += cost_bytes;
    // The newest entry stays even when it alone is over budget; everything older goes first.
    while (bytes_ > budget_ && recency_.size() > 1) {
        const CacheKey victim = recency_.back();
        const auto found = entries_.find(victim);
        bytes_ -= found->second.cost;
        entries_.erase(found);
        recency_.pop_back();
        ++evictions_;
    }
}

void StateCache::evict_to_budget() {
    while (bytes_ > budget_ && recency_.size() > 1) {
        const std::string victim = recency_.back();
        const auto found = entries_.find(victim);
        bytes_ -= found->second.cost;
        entries_.erase(found);
        recency_.pop_back();
        ++evictions_;
    }
}

void StateCache::put(const std::string& instance, const CacheKey& key, State state) {
    erase(instance);
    recency_.push_front(instance);
    const std::size_t cost = state.bytes() + instance.size();
    entries_.emplace(instance, Entry{key, std::move(state), cost, recency_.begin()});
    bytes_ += cost;
    evict_to_budget();
}

std::optional<State> StateCache::take(const std::string& instance, const CacheKey& key) {
    const auto found = entries_.find(instance);
    if (found == entries_.end()) {
        return std::nullopt;
    }
    const bool matches = found->second.key == key;
    std::optional<State> state;
    if (matches) {
        state = std::move(found->second.state);
    }
    erase(instance); // a state for other code is dropped, never applied
    return state;
}

void StateCache::erase(const std::string& instance) {
    const auto found = entries_.find(instance);
    if (found == entries_.end()) {
        return;
    }
    bytes_ -= found->second.cost;
    recency_.erase(found->second.order);
    entries_.erase(found);
}

std::size_t estimate_unit_bytes(const CompiledUnit& unit) {
    // Nodes dominate; strings and expression trees ride on them. The benchmark measures the real
    // heap.
    return unit.ir_nodes * sizeof(compiler::ir::Node) * 3 + unit.source_bytes * 8;
}

CacheKey Host::key_for(std::string_view source, const CompileOptions& options) {
    Versions versions;
    versions.grant = options.policy.allow_package ? "package" : "no-package";
    versions.grant += options.policy.allow_units ? ",units" : ",no-units";
    versions.grant += options.profile == TrustProfile::Untrusted ? ",untrusted" : ",trusted";
    for (const std::string& name : options.policy.components) {
        versions.grant += "," + name;
    }
    versions.grant += options.component.empty() ? "" : "#" + options.component;
    // The graph and stylesheet caps are part of the key: a unit that compiled under a loose cap
    // must not be served from the cache when the host reloads it under a strict one.
    versions.grant += ",graph=" + std::to_string(options.limits.max_unit_files) + "/" +
                      std::to_string(options.limits.max_unit_graph_bytes) + "/" +
                      std::to_string(options.limits.max_stylesheet_bytes);
    return make_key(source, options.stylesheet, options.units, versions);
}

std::unique_ptr<Instance> Host::wake(const std::string& instance_id, std::string_view source,
                                     const CompileOptions& compile_options,
                                     const Instance::Options& instance_options,
                                     WakeReport& report) {
    const CacheKey key = key_for(source, compile_options);
    std::shared_ptr<const CompiledUnit> unit = compiled_.find(key);
    report.compile_hit = unit != nullptr;
    if (unit == nullptr) {
        ++compiles_;
        auto compiled = compile(source, package_, compile_options);
        if (!compiled) {
            report.error = std::move(compiled.error());
            return nullptr;
        }
        unit = std::move(*compiled);
        compiled_.put(key, unit, estimate_unit_bytes(*unit));
    }
    auto instance = std::make_unique<Instance>(unit, style_, instance_options);
    if (auto state = states_.take(instance_id, key)) {
        instance->restore(*state);
        report.state_restored = true;
    }
    if (auto failed = instance->build()) {
        report.error = std::move(failed);
        return nullptr;
    }
    return instance;
}

void Host::sleep(const std::string& instance_id, const CacheKey& key,
                 std::unique_ptr<Instance> instance) {
    states_.put(instance_id, key, instance->capture());
    instance.reset();
}

} // namespace tessera::genui_spike
