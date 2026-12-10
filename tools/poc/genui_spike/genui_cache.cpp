// SPDX-License-Identifier: MIT

#include "genui_cache.hpp"

#include <utility>

namespace tessera::genui_spike {
namespace {

std::uint64_t fnv(std::uint64_t hash, std::string_view bytes) {
    for (const char c : bytes) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ULL;
    }
    return hash;
}

} // namespace

CacheKey make_key(std::string_view source, const Versions& versions) {
    std::uint64_t hash = 14695981039346656037ULL;
    hash = fnv(hash, versions.subset);
    hash = fnv(hash, std::string_view("\0", 1));
    hash = fnv(hash, versions.package);
    hash = fnv(hash, std::string_view("\0", 1));
    hash = fnv(hash, versions.grant);
    hash = fnv(hash, std::string_view("\0", 1));
    hash = fnv(hash, source);
    return CacheKey{hash, source.size()};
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
    for (const std::string& name : options.policy.components) {
        versions.grant += "," + name;
    }
    versions.grant += options.component.empty() ? "" : "#" + options.component;
    return make_key(source, versions);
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
