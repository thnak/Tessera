// SPDX-License-Identifier: MIT

#pragma once

#include "genui_compile.hpp"
#include "genui_instance.hpp"
#include "tessera/ui/automation/sha256.hpp"

#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace tessera::genui_spike {

// A content key (ADR-122 decision 9, ADR-141 section 4): the hash of the unit's source text, its
// stylesheet, the unit sources the host can resolve imports through, and the versions the lowered
// IR depends on. SHA-256 (the in-tree implementation automation ids already use) because the text
// is attacker-chosen: a collision would serve one unit's compiled IR to another.
struct CacheKey {
    ui::automation::Sha256Digest hash;
    std::size_t length = 0;
    [[nodiscard]] bool operator==(const CacheKey&) const = default;
    [[nodiscard]] bool operator<(const CacheKey& other) const noexcept {
        if (!(hash == other.hash)) {
            return hash.bytes < other.hash.bytes;
        }
        return length < other.length;
    }
};

struct Versions {
    std::string subset = "jsx-subset-v1";
    std::string package = "tessera-ui@0.1.0";
    std::string grant; // a hash or version of the granted manifest and policy
};

// The single-source form (an empty stylesheet and no importable units). The overload covers the
// whole graph: the entry source, the stylesheet text, and every unit source the host can resolve
// an import through, in sorted path order. Hashing the whole staged set is conservative (an edit
// to an unused unit also invalidates) and is what lets the key be computed before parsing.
[[nodiscard]] CacheKey make_key(std::string_view source, const Versions& versions);
[[nodiscard]] CacheKey make_key(std::string_view source, std::string_view stylesheet,
                                const UnitSources* units, const Versions& versions);

// An immutable-IR cache bounded by bytes, least recently used out first.
class CompileCache {
public:
    explicit CompileCache(std::size_t budget_bytes)
        : budget_(budget_bytes) {}
    [[nodiscard]] std::shared_ptr<const CompiledUnit> find(const CacheKey& key);
    void put(const CacheKey& key, std::shared_ptr<const CompiledUnit> unit, std::size_t cost_bytes);
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    [[nodiscard]] std::size_t bytes() const noexcept {
        return bytes_;
    }
    [[nodiscard]] std::size_t hits() const noexcept {
        return hits_;
    }
    [[nodiscard]] std::size_t misses() const noexcept {
        return misses_;
    }
    [[nodiscard]] std::size_t evictions() const noexcept {
        return evictions_;
    }

private:
    struct Entry {
        std::shared_ptr<const CompiledUnit> unit;
        std::size_t cost = 0;
        std::list<CacheKey>::iterator order;
    };
    std::size_t budget_;
    std::size_t bytes_ = 0;
    std::size_t hits_ = 0;
    std::size_t misses_ = 0;
    std::size_t evictions_ = 0;
    std::map<CacheKey, Entry> entries_;
    std::list<CacheKey> recency_; // front is the most recent
};

// Per-instance evaluator state, keyed by the instance id and the source key it was captured
// against: a state captured for other code is never applied (a changed source has a new hash).
class StateCache {
public:
    explicit StateCache(std::size_t budget_bytes)
        : budget_(budget_bytes) {}
    void put(const std::string& instance, const CacheKey& key, State state);
    // Removes and returns the state when it was captured against `key`; drops a stale one.
    [[nodiscard]] std::optional<State> take(const std::string& instance, const CacheKey& key);
    void erase(const std::string& instance);
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    [[nodiscard]] std::size_t bytes() const noexcept {
        return bytes_;
    }
    [[nodiscard]] std::size_t evictions() const noexcept {
        return evictions_;
    }

private:
    struct Entry {
        CacheKey key;
        State state;
        std::size_t cost = 0;
        std::list<std::string>::iterator order;
    };
    void evict_to_budget();
    std::size_t budget_;
    std::size_t bytes_ = 0;
    std::size_t evictions_ = 0;
    std::unordered_map<std::string, Entry> entries_;
    std::list<std::string> recency_;
};

// What one wake did, so a test can assert "no parse, analyze or lower happened".
struct WakeReport {
    bool compile_hit = false;
    bool state_restored = false;
    std::optional<Diagnostic> error;
};

// The prototype of the GenUiHost's cache path (ADR-122 decisions 8 and 9): wake an instance from
// the caches, put it to sleep into them.
class Host {
public:
    Host(const PackageSources& package, std::shared_ptr<const HostStyle> style,
         CompileCache& compiled, StateCache& states)
        : package_(package),
          style_(std::move(style)),
          compiled_(compiled),
          states_(states) {}

    // Compiles (or finds) the unit for `source`, restores the instance's cached state when it
    // matches that source, builds the tree. Null on failure, with `report.error` set.
    [[nodiscard]] std::unique_ptr<Instance> wake(const std::string& instance_id,
                                                 std::string_view source,
                                                 const CompileOptions& compile_options,
                                                 const Instance::Options& instance_options,
                                                 WakeReport& report);
    // Captures the state into the state cache and drops the instance (scene and scope).
    void sleep(const std::string& instance_id, const CacheKey& key,
               std::unique_ptr<Instance> instance);

    [[nodiscard]] static CacheKey key_for(std::string_view source, const CompileOptions& options);
    [[nodiscard]] std::size_t compile_count() const noexcept {
        return compiles_;
    }

private:
    const PackageSources& package_;
    std::shared_ptr<const HostStyle> style_;
    CompileCache& compiled_;
    StateCache& states_;
    std::size_t compiles_ = 0;
};

// An estimate of the bytes an IR module holds (nodes plus strings), used for the cache's cost.
[[nodiscard]] std::size_t estimate_unit_bytes(const CompiledUnit& unit);

} // namespace tessera::genui_spike
