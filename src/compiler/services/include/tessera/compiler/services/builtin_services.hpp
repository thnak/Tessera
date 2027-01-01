// SPDX-License-Identifier: MIT
//
// The service interfaces the shim packages lower to (ADR-058 class B, docs/specs/router-shim-v1.md
// section 4). They are always visible to `useService<T>()`, so a project needs no
// `ui/services.json` entry for them; a manifest entry of the same name wins, which is how a project
// substitutes its own interface. Header-only like `manifest_types.hpp`, so the analysis layer links
// nothing new.
#pragma once

#include "tessera/compiler/services/manifest_types.hpp"

namespace tessera::compiler::services {

// `tessera::appfw::RouterService` (include/tessera/appfw/router_service.hpp), the `navigate` of
// the `react-router-dom` shim.
[[nodiscard]] inline const ManifestService& builtin_router_service() {
    static const ManifestService service = [] {
        ManifestService router;
        router.id = "tessera.router";
        router.name = "RouterService";
        router.cpp_type = "tessera::appfw::RouterService";
        router.header = "tessera/appfw/router_service.hpp";
        router.methods.push_back({"push", {{"path", "string"}}, "void"});
        router.methods.push_back({"replace", {{"path", "string"}}, "void"});
        router.methods.push_back({"back", {}, "void"});
        router.methods.push_back({"forward", {}, "void"});
        // `useBlocker(when)` (ADR-105): the guard on the controller and its two answers.
        router.methods.push_back({"block", {{"when", "bool"}}, "void"});
        // The keyed hold a blocker lowers to (two blockers do not release each other).
        router.methods.push_back({"set_block", {{"key", "string"}, {"when", "bool"}}, "void"});
        router.methods.push_back({"proceed", {}, "void"});
        // `<Navigator>` (ADR-152): the window's route-transition policy.
        router.methods.push_back({"set_transition",
                                  {{"effect", "string"},
                                   {"duration_ms", "int"},
                                   {"easing", "string"},
                                   {"shared_elements", "bool"}},
                                  "void"});
        router.methods.push_back(
            {"set_route_effect", {{"pattern", "string"}, {"effect", "string"}}, "void"});
        router.methods.push_back({"reset_block", {}, "void"});
        // `useSearchParams()` (ADR-105): one key of the query, in place.
        router.methods.push_back({"set_query", {{"key", "string"}, {"value", "string"}}, "void"});
        // `setSearchParams({ a, b })`: two to four keys in one call.
        router.methods.push_back(
            {"set_query2",
             {{"key1", "string"}, {"value1", "string"}, {"key2", "string"}, {"value2", "string"}},
             "void"});
        router.methods.push_back({"set_query3",
                                  {{"key1", "string"},
                                   {"value1", "string"},
                                   {"key2", "string"},
                                   {"value2", "string"},
                                   {"key3", "string"},
                                   {"value3", "string"}},
                                  "void"});
        router.methods.push_back({"set_query4",
                                  {{"key1", "string"},
                                   {"value1", "string"},
                                   {"key2", "string"},
                                   {"value2", "string"},
                                   {"key3", "string"},
                                   {"value3", "string"},
                                   {"key4", "string"},
                                   {"value4", "string"}},
                                  "void"});
        // `useLocation()` of the shim: scalar observables, fed from the controller's route.
        router.observables.push_back({"pathname", "string"});
        router.observables.push_back({"search", "string"});
        router.observables.push_back({"hash", "string"});
        // `<Routes>`: the active route's pattern, which `<Route path>` is compared with.
        router.observables.push_back({"pattern", "string"});
        // `useParams()`: `param("id")`, one string observable per route param (issue #1118).
        router.observables.push_back({"param", "string", true});
        // `blocker.state` (ADR-105): "blocked" while a request is held, else "unblocked".
        router.observables.push_back({"block_state", "string"});
        // `searchParams.get("k")`: one string observable per query key (ADR-105).
        router.observables.push_back({"query", "string", true});
        // `useSearchParams<{ page: int }>()`: the same key read as an integer.
        router.observables.push_back({"query_int", "int", true});
        return router;
    }();
    return service;
}

// `tessera::appfw::LocaleService` (include/tessera/appfw/i18n_service.hpp), the service the
// `react-i18next`/`i18next` shim lowers `useTranslation`, `t` and `changeLanguage` to
// (docs/specs/store-i18n-shims-v1.md section 4). `epoch_changed` is the locale epoch: a `t()` read
// depends on it, so a locale change repaints the text once. The member names are snake_case because
// they are the C++ names; the shim pass writes them, authors never do.
[[nodiscard]] inline const ManifestService& builtin_locale_service() {
    static const ManifestService service = [] {
        ManifestService locale;
        locale.id = "tessera.locale";
        locale.name = "LocaleService";
        locale.cpp_type = "tessera::appfw::LocaleService";
        locale.header = "tessera/appfw/i18n_service.hpp";
        locale.methods.push_back({"change_language", {{"tag", "string"}}, "void"});
        locale.observables.push_back({"epoch_changed", "int"});
        // `i18n.language` of the shim: the resolved language tag (#1107).
        locale.observables.push_back({"language_changed", "string"});
        return locale;
    }();
    return service;
}

// `tessera::appfw::LiveHub` (include/tessera/appfw/live_hub.hpp, ADR-114, docs/specs/live-v1.md
// section 8): the live connection as a TSX service. Members keep their C++ names, which is what a
// component writes: `live.publish(...)`, `useObservable(live.status)`,
// `useObservable(live.topic("orders"))`.
[[nodiscard]] inline const ManifestService& builtin_live_service() {
    static const ManifestService service = [] {
        ManifestService live;
        live.id = "tessera.live";
        live.name = "LiveHub";
        live.cpp_type = "tessera::appfw::LiveHub";
        live.header = "tessera/appfw/live_hub.hpp";
        live.methods.push_back({"connect", {}, "void"});
        live.methods.push_back({"disconnect", {}, "void"});
        live.methods.push_back({"publish", {{"topic", "string"}, {"payload", "string"}}, "void"});
        live.methods.push_back({"invalidate_on",
                                {{"topic", "string"}, {"type", "string"}, {"scope", "string"}},
                                "void"});
        live.observables.push_back({"status", "string"});
        live.observables.push_back({"connected", "bool"});
        live.observables.push_back({"failures", "int"});
        live.observables.push_back({"error", "string"});
        live.observables.push_back({"polling_reason", "string"});
        live.observables.push_back({"topic", "string", true});
        live.observables.push_back({"count", "int", true});
        return live;
    }();
    return service;
}

// `tessera::appfw::SensorHub` (include/tessera/appfw/sensor_hub.hpp, docs/specs/sensors-v1.md
// section 8): device motion and position as a TSX service. `Observable<SensorSample>` cannot bind
// in TSX, so the manifest registers the scalar cells only: the geolocation fields as `float`
// (an absent optional field — altitude, heading, speed — reads as `NaN`), `has_fix`, the refusal
// `error`, the summed `dropped_total`, and the per-kind lifecycle word as the keyed `state`.
// Motion streams (the gyroscope included) stay C++-only in this slice: TSX gets the start/stop
// verbs and the fix cells, a chart-shaped stream needs a list observable the manifest cannot yet
// type per sample. Kind names are the `sensor_name` spellings ("gyroscope", "geolocation", ...).
[[nodiscard]] inline const ManifestService& builtin_sensor_service() {
    static const ManifestService service = [] {
        ManifestService sensors;
        sensors.id = "tessera.sensors";
        sensors.name = "SensorHub";
        sensors.cpp_type = "tessera::appfw::SensorHub";
        sensors.header = "tessera/appfw/sensor_hub.hpp";
        sensors.methods.push_back({"start", {{"kind", "string"}, {"rate_hz", "double"}}, "void"});
        sensors.methods.push_back({"stop", {{"kind", "string"}}, "void"});
        sensors.methods.push_back({"request_fix", {}, "void"});
        sensors.observables.push_back({"latitude", "double"});
        sensors.observables.push_back({"longitude", "double"});
        sensors.observables.push_back({"altitude", "double"});
        sensors.observables.push_back({"accuracy", "double"});
        sensors.observables.push_back({"heading", "double"});
        sensors.observables.push_back({"speed", "double"});
        sensors.observables.push_back({"has_fix", "bool"});
        sensors.observables.push_back({"error", "string"});
        sensors.observables.push_back({"dropped_total", "int"});
        sensors.observables.push_back({"state", "string", true});
        return sensors;
    }();
    return service;
}

// `tessera::appfw::PressureDetector` (include/tessera/appfw/pressure_detector.hpp,
// docs/specs/heavy-memory-v1.md section 7): the automatic OOM detector as a TSX service.
// Registration of pressure SINKS stays composition-root C++ work (two `std::function`s over a
// service's internals, which TSX cannot express - the registry header's stated boundary); what
// TSX gets is the read half and the explicit act: the committed `level` word and the registry
// `live_bytes` total as scalar cells, and `relieve(level)` to ask at a level now. Members keep
// their C++ names (`relieve_at` is the C++ spelling; the manifest registers the TSX verb
// `relieve` against it, as the sensor manifest registers `start`/`stop` against its overloads).
[[nodiscard]] inline const ManifestService& builtin_memory_pressure_service() {
    static const ManifestService service = [] {
        ManifestService pressure;
        pressure.id = "tessera.memory_pressure";
        pressure.name = "PressureDetector";
        pressure.cpp_type = "tessera::appfw::PressureDetector";
        pressure.header = "tessera/appfw/pressure_detector.hpp";
        pressure.methods.push_back({"relieve", {{"level", "string"}}, "void"});
        pressure.observables.push_back({"level", "string"});
        pressure.observables.push_back({"live_bytes", "int"});
        return pressure;
    }();
    return service;
}

// The built-in service named `name`, or null.
[[nodiscard]] inline const ManifestService* find_builtin_service(std::string_view name) noexcept {
    const ManifestService& router = builtin_router_service();
    if (name == router.name) {
        return &router;
    }
    const ManifestService& live = builtin_live_service();
    if (name == live.name) {
        return &live;
    }
    const ManifestService& sensors = builtin_sensor_service();
    if (name == sensors.name) {
        return &sensors;
    }
    const ManifestService& locale = builtin_locale_service();
    if (name == locale.name) {
        return &locale;
    }
    const ManifestService& pressure = builtin_memory_pressure_service();
    return name == pressure.name ? &pressure : nullptr;
}

} // namespace tessera::compiler::services
