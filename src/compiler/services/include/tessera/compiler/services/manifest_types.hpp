// SPDX-License-Identifier: MIT
//
// The data of a parsed `ui/services.json` (docs/specs/services-manifest-v1.md), with no parser and
// no dependency: the analysis layer (`tessera_react_rules`) takes these types without linking the
// JSON reader, so the Wasm designer build stays free of it.
#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::services {

struct ManifestParam {
    std::string name;
    std::string type; // an IR type spelling, e.g. `string`, `optional<int>`, `Route`
};

struct ManifestMethod {
    std::string name;
    std::vector<ManifestParam> params;
    std::string returns; // an IR type spelling or `void`
    // Issue #1524: the C++ method returns `runtime::Task<T>` and takes the run's `TaskContext`
    // first; TSX may only call it with `await`, inside `useAsyncEffect`.
    bool async = false;
    // ADR-124 decision 12: a replaced run of an idempotent method (a read) is cancelled, latest
    // wins; a non-idempotent one (the default) is never cancelled by replacement and a second start
    // while one is in flight is ignored.
    bool idempotent = false;
};

// A service-owned `Observable<T>` TSX may read in render through `useObservable(svc.name)`
// (docs/specs/services-manifest-v1.md section 2). The C++ interface exposes it as
// `tessera::appfw::Observable<T>& name()` (subscribing registers an observer, so it is not const).
struct ManifestObservable {
    std::string name;
    std::string type; // an IR value type spelling (never `void`)
    // A keyed observable is an accessor taking a string key, `Observable<T>& name(string_view)`,
    // read in TSX as `useObservable(svc.name("key"))` with a literal key (the route params of
    // `RouterService`, issue #1118). The key is part of the IR `observables` entry.
    bool keyed = false;
};

struct ManifestService {
    std::string id;   // reverse-DNS; the registry id is `service_id(id)`
    std::string name; // the TSX type name
    std::string cpp_type;
    std::string header;
    std::vector<ManifestMethod> methods;
    std::vector<ManifestObservable> observables;

    [[nodiscard]] const ManifestObservable*
    find_observable(std::string_view member) const noexcept {
        const auto found = std::ranges::find(observables, member, &ManifestObservable::name);
        return found == observables.end() ? nullptr : &*found;
    }
    [[nodiscard]] const ManifestMethod* find_method(std::string_view method) const noexcept {
        const auto found = std::ranges::find(methods, method, &ManifestMethod::name);
        return found == methods.end() ? nullptr : &*found;
    }
};

struct ServicesManifest {
    std::vector<ManifestService> services;
    // The base URLs a `fetch` URL must start with: `net.baseUrls` of tessera.json, not part of
    // ui/services.json. Set by the tools that read the project config (empty means none declared,
    // so every `fetch` is rejected); a tool that analyzes a lone source leaves it unset and the
    // base is not checked there.
    std::optional<std::vector<std::string>> fetch_bases{};

    [[nodiscard]] const ManifestService* find_name(std::string_view name) const noexcept {
        const auto found = std::ranges::find(services, name, &ManifestService::name);
        return found == services.end() ? nullptr : &*found;
    }
    [[nodiscard]] const ManifestService* find_id(std::string_view id) const noexcept {
        const auto found = std::ranges::find(services, id, &ManifestService::id);
        return found == services.end() ? nullptr : &*found;
    }
};

} // namespace tessera::compiler::services
