# SPDX-License-Identifier: MIT
#
# ADR-050 layer 1: `tessera_appfw_core`. AF1 (issue #173) starts the library with the service
# registry and the service state machine; AF3 (issue #175) adds `Application`, the app lifecycle
# state machine and the ordered lifecycle dispatch. `TaskScope`, timers, `Observable` and the native
# surface host land in AF2-AF7 and are added to this target as they arrive.

add_library(tessera_appfw_core STATIC
    application.cpp
    async_effect_host.cpp
    application_lifecycle_sink.cpp
    background.cpp
    background_job_fake.cpp
    background_job_host.cpp
    lifecycle_script.cpp
    saved_state.cpp
    service_bridge.cpp
    service_context.cpp
    service_runner.cpp
    service_runner_restart.cpp
    service_runner_sequence.cpp
    # ADR-138 section 9.2 (issue #1788): composition-root glue routing P4 Unload to stop_service.
    service_pressure_bridge.cpp
    task_scope.cpp
    timer_host.cpp
    window_registry.cpp
    service_thread.cpp
    # Heavy-service budgets and the pressure registry (docs/specs/heavy-memory-v1.md sections
    # 4, 5, 7). Core, not a module: every heavy service is built on the core service contract, and
    # the composition root hands a `PressureRegistry` to services the way it hands a
    # `CompletionQueue`. No layer-0 dependency beyond `tessera_runtime`.
    heavy_budget.cpp
    pressure_recovery.cpp
    pressure_registry.cpp
    # Automatic OOM/pressure detection (heavy-memory-v1 sections 4.3, 7): the detector that
    # escalates levels from OS hints, budget refusals and allocation failures and asks the
    # registry to relieve. Core, like the types it drives; its diagnostics collaborators are
    # borrowed pointers into `tessera_diagnostics`, linked PRIVATE below (the Logger/Metrics
    # symbols this TU emits through - the same private-link shape the secret-store suite uses
    # for its fake sink, so a headless core consumer pulls no diagnostics code unless it asks).
    pressure_detector.cpp
    # GPU memory-pressure inputs (heavy-memory-v1 section 7, issue #1790): declared GpuBytes +
    # RHI DeviceMemoryStats threshold with driver heap budgets as corroboration only.
    pressure_detector_gpu.cpp
    # Progress/stall watchdog (heavy-memory-v1 section 7's tail): the suspected -> cancel ->
    # abandoned ladder for heavy work that stops making progress. Core for the same reason as
    # the detector, over the same PRIVATE diagnostics edge below.
    progress_watchdog.cpp
    # Three-class memory declaration + cross-service admission (heavy-memory-v1 section 4.4):
    # essential/reclaimable/transient admission at service open, before any byte is allocated.
    # Core for the same reason; same PRIVATE diagnostics edge.
    memory_admission.cpp
    # The user-chosen path rule (docs/specs/platform-shell-v1.md section 8; issue #1247). It lives
    # in core rather than the shell module so Storage's plain-file entry points enforce the same
    # rule without linking the shell module (ADR-050 section 1: sibling modules do not depend on
    # each other).
    shell_path.cpp)

target_include_directories(tessera_appfw_core PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_core PUBLIC cxx_std_23)

# Layer 1 depends on layer 0 only (ADR-050 section 1). `tessera_runtime` provides the clock, the
# completion queue, cancellation and `Task`. The lifecycle's platform surface is the normalized
# `hal::WindowEventType` enumerator and the header-only `app::LifecycleSink` seam, so no HAL library
# is linked: a headless app-framework build stays free of a window backend (and its platform libs).
# `tessera_hal_caps` is the capability registry (ADR-119): a registration may declare required
# capabilities, which `ServiceRunner::add` checks. It links no window or GPU backend.
target_link_libraries(tessera_appfw_core
    PUBLIC tessera_runtime tessera_hal_caps
    # Issue #1790: the detector reads rhi::DeviceMemoryStats; tessera_rhi is the header-only
    # layer-0 contract (no GPU backend linked).
    PRIVATE tessera_rhi
    # PRIVATE: `pressure_detector.cpp` emits through the diagnostics Logger/Metrics seams
    # (heavy-memory-v1 section 4.3). PRIVATE so a headless core consumer that supplies neither
    # collaborator links no diagnostics code; a composition root that wants the published line
    # links `tessera_diagnostics` itself, as the app driver does for its offscreen reporter.
    PRIVATE tessera_diagnostics
    # PRIVATE for the same reason the capture/sensor modules state at their own link lines:
    # `Observable<T>` is a header-only template over `ui::UpdateScheduler`, whose attach/detach
    # symbols live in `tessera_scene`. The core stays free of the scene library for every
    # consumer that does not construct a `PressureDetector`; a consumer that does (the app
    # driver, and this TU's own tests) links `tessera_scene` itself, as the observable suite
    # already does for the same reason.
    PRIVATE tessera_scene)

# Layered application config (issue #1898, docs/specs/config-v1.md). Its own module: an app that
# does not adopt it links no JSON reader and no watcher thread.
add_library(tessera_appfw_config STATIC
    config.cpp
    config_environment.cpp
    config_source.cpp)
target_include_directories(tessera_appfw_config PUBLIC
    ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_appfw_config PUBLIC cxx_std_23)
# tessera_scene: `Observable<T>` attaches to the UpdateScheduler; tessera_hal_filesystem and
# tessera_hal_filewatch are the OS seams (the latter also reads the persisted environment).
target_link_libraries(tessera_appfw_config
    PUBLIC tessera_runtime tessera_hal_filesystem tessera_hal_filewatch tessera_scene
    PRIVATE tessera_harness tessera_diagnostics)

# Dev-only host override (issue #1899, docs/specs/host-override-v1.md). Not a runtime switch: with
# the option off (the default, and forced off by the release presets) this code is in no build.
if (TESSERA_BUILD_HOST_OVERRIDE)
    add_library(tessera_appfw_host_override STATIC
        host_override.cpp
        host_override_banner.cpp
        host_override_rules.cpp)
    target_include_directories(tessera_appfw_host_override PUBLIC
        ${PROJECT_SOURCE_DIR}/include)
    target_compile_features(tessera_appfw_host_override PUBLIC cxx_std_23)
    # An application guards its wiring with this.
    target_compile_definitions(tessera_appfw_host_override PUBLIC TESSERA_HOST_OVERRIDE=1)
    target_link_libraries(tessera_appfw_host_override
        PUBLIC tessera_appfw_config tessera_appfw_net tessera_appfw_secret tessera_scene
        PRIVATE tessera_harness tessera_diagnostics)
endif ()

# ADR-050 layer 1 module: `tessera_appfw_storage` (AF7, issue #179). It is a separate static library
# because ADR-050 section 1 rule 2 makes the layer split an enforced build boundary: an app that does
# not adopt storage links none of it, and the module's dependency on the HAL file-system seam cannot
# leak into `tessera_appfw_core`.
#

# The only target this module needs beyond layer 0 is `tessera_hal_filesystem`, which is the
# platform seam the write sequence calls (`fsync`/`FlushFileBuffers`, `rename`/`MoveFileEx`). It does
# not link a window backend, so a headless storage build (and its contract tests) stays free of X11,
# Wayland and Win32 window libraries.
add_library(tessera_appfw_storage STATIC
    pipeline_cache_host.cpp
    pipeline_cache_store.cpp
    pipeline_prewarm.cpp
    # Latest-wins coalescing for settings-style writes (issue #1859, ADR-147 decision 5).
    settings_coalescer.cpp
    storage.cpp
    storage_atomic.cpp
    storage_cache.cpp
    storage_cancel.cpp
    storage_cache_maintenance.cpp
    storage_envelope.cpp
    storage_file.cpp
    storage_migration.cpp
    storage_settings.cpp
    storage_stream.cpp
    state_storage.cpp
    # The in-tree `hal::FileSystem` double (issue #454). It lives in the module for the same reason
    # `net_fake.cpp` lives in `tessera_appfw_net`: it fakes the module's *seam*, so an app's own test
    # and the storage contract suite use one definition of "what the file system did" instead of one
    # per test file. It is a plain class with no test-only dependency, so building it here costs a
    # shipping app nothing it does not already link.
    filesystem_fake.cpp)

target_include_directories(tessera_appfw_storage PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_storage PUBLIC cxx_std_23)

# Layer 1 module rule (ADR-050 section 1): the module may depend on `appfw_core`, layer 0 and the
# HAL. It must not reach into the UI layer.
# `tessera_harness` is PUBLIC: `state_record_codec.hpp` parses JSON in a header generated code
# includes (ADR-154).
target_link_libraries(tessera_appfw_storage
    PUBLIC tessera_appfw_core tessera_harness
    PRIVATE tessera_hal_filesystem tessera_rhi)

# The ICU MessageFormat engine alone (parser, formatter, plural rules, CLDR subset tables). It is a
# leaf library: standard C++ only, no service contract, no text stack, no clock. The designer's
# preview (`tools/codegen`, also built for Wasm) links it to show default-locale text instead of
# the message id (#1105, #1120) without pulling `tessera_appfw_core` and the runtime into the module.
add_library(tessera_message_format STATIC
    message_format.cpp
    message_format_apply.cpp
    message_format_compact.cpp
    message_format_datetime.cpp
    message_format_number.cpp
    plural_rules.cpp)

target_include_directories(tessera_message_format PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_message_format PUBLIC cxx_std_23)

# ADR-050 layer 1 module: `tessera_appfw_i18n` (AF8, issue #195; locale scopes, issue #1613). A
# separate static library for the same reason as storage: an app that does not adopt i18n links none
# of it. It depends on `tessera_appfw_core` for the service contract and `Observable<T>`, and on
# `tessera_text` for the measurement seam the locale-change dirty classification measures through -
# not on `tessera_layout`: a module must not reach into the layout layer (ADR-050 section 1), and
# the classification only needs `TextMeasureCache`, which is the text module's. `tessera_text` also
# pulls `tessera_style` and `tessera_scene`, which is what a `ComputedStyle`-derived `TextStyle` and
# the per-subtree scope's node walk need; the module itself names no layout type.
add_library(tessera_appfw_i18n STATIC
    i18n_catalog.cpp
    i18n_catalog_json.cpp
    i18n_format.cpp
    i18n_locale.cpp
    i18n_scope.cpp
    i18n_scope_settle.cpp
    i18n_service.cpp
    i18n_text.cpp)

target_include_directories(tessera_appfw_i18n PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_i18n PUBLIC cxx_std_23)

target_link_libraries(tessera_appfw_i18n
    PUBLIC tessera_appfw_core tessera_text tessera_message_format tessera_style_stylesheet)

# ADR-050 layer 1 module: `tessera_appfw_navigation` (issue #196). A separate static library for the
# same reason as storage and i18n: an app that does not adopt navigation links none of it.
#
# Dependencies, and why each is the narrowest one:
#   * `tessera_appfw_core` for `Observable<T>` (AF4's frame-boundary route value) and the service
#     contract. ADR-050 section 1 puts the route observable in the same layer as `Observable`, so this is
#     the module's only required sibling.
#   * `tessera_harness` for the JSON codec the restore snapshot is written in. It is a *leaf* library that
#     links nothing from the project (see `src/harness/CMakeLists.txt`), so depending on it does not reach
#     into the UI layer; the alternative was a second JSON parser inside layer 1, and `src/ui/style`
#     already links the same library for the same reason (the theme asset). It is PRIVATE because no
#     public header of this module names a harness type: `navigation_restore.hpp` exposes only the
#     module's own `std::string`-based shape.
#   * `tessera_appfw_storage` for the atomic write the restore snapshot persists through. It is PUBLIC
#     because `NavRestoreStore` takes a `Storage&` in its constructor, and a caller must be able to name
#     the type it passes.
#
# Deliberately *not* linked: `tessera_scene`. The `ui::UpdateScheduler` the CLI needs is a header-only
# dependency of the class layout (`Observable<T>` holds an `UpdateTicket`), and `Observable` already
# declares it; linking the scene library would pull the whole scene graph into an app that only wants to
# route. The observable's teardown does call `UpdateScheduler::detach`, so the final link needs the
# symbol from whichever target the app already has - `tessera_appfw_core`'s `Observable` tests link
# `tessera_scene` for exactly that reason, and this module's test target does too.
add_library(tessera_appfw_navigation STATIC
    navigation_codec.cpp
    navigation_deep_link.cpp
    navigation_match.cpp
    navigation_restore_decode.cpp
    navigation_restore_encode.cpp
    navigation_restore_store.cpp
    navigation_route.cpp
    navigation_router_service.cpp
    navigation_stack.cpp
    navigation_guard.cpp)

target_include_directories(tessera_appfw_navigation PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_navigation PUBLIC cxx_std_23)

target_link_libraries(tessera_appfw_navigation
    PUBLIC tessera_appfw_core tessera_appfw_storage
    # ADR-152: `NavRouterService::set_transition` parses the Navigator's easing string.
    PRIVATE tessera_harness tessera_easing)

# ADR-050 layer 1 module: `tessera_appfw_net` (issue #197, docs/specs/networking-v1.md, ADR-052). A
# separate static library for the same reason as storage, i18n and navigation: an app that does not
# adopt networking links none of it, and nothing here pulls a socket into `tessera_appfw_core`.
#
# Dependencies, and why each is the narrowest one:
#   * `tessera_appfw_core` for the service contract and the layer-1 build boundary. It is PUBLIC
#     because a caller names the module's types next to a service.
#   * `tessera_runtime` for the four layer-0 seams the module is handed rather than inventing:
#     `CompletionQueue` (where a result is delivered), `IoTaskExecutor` (where a blocking attempt
#     runs, so the UI thread never does), `TimerQueue` (where the per-attempt deadline lives, so a
#     retry/backoff deadline is a timer and not a sleep) and `Clock` (`ManualClock` in tests).
#     `tessera_appfw_core` already links it PUBLIC, so naming it is documentation as much as
#     configuration.
#
# Deliberately *not* linked, and this is the whole point of the transport seam: no WinHTTP, no
# `winhttp.lib`, no libcurl, no OpenSSL, no platform TLS library. `net_transport.hpp` is the only
# place a back end plugs in, and every one of them needs `docs/specs/dependencies.md` entries first
# (ADR-052 item 5). The build therefore has no new dependency and the Wasm lane compiles this module
# unchanged - there is no POSIX header and no socket call anywhere in it.
add_library(tessera_appfw_net STATIC
    # The WinHTTP back end's mapping and URL rules (issue #835). Pure: no Windows header, so it builds
    # and its tests run on every lane - which is the only way the Linux lane can notice a regression in
    # the error-kind table that section 3 item 6 is about.
    net_winhttp_map.cpp
    net_client.cpp
    net_client_hop.cpp
    net_client_impl.cpp
    net_fake.cpp
    net_redirect.cpp
    net_state.cpp
    net_types.cpp
    net_url.cpp
    net_url_resolve.cpp
    # The typed data layer (ADR-108): queries and mutations over HttpService + DataStore, and the
    # interceptor wrapper (Accept-Language, Bearer, single-flight 401 refresh).
    query_client.cpp
    query_mutation.cpp
    query_mutation_port.cpp
    http_interceptors.cpp
    # The TSX `fetch` shim's host and typed decoding (ADR-075 section 2).
    fetch_host.cpp
    # The opt-in cookie jar and its HttpService wrapper (ADR-112); nothing uses it unless wrapped.
    cookie_jar.cpp
    # The libcurl back end's error table (issue #836): pure, so every lane tests it.
    net_curl_map.cpp)

if (WIN32)
    # The code cross-check: `static_assert`s that the mapping's constants match `winhttp.h`. It has no
    # symbols, so it contributes a compile and nothing else.
    target_sources(tessera_appfw_net PRIVATE windows/net_winhttp_codes_check.cpp
                                             windows/net_winhttp.cpp)
    # WinHTTP is an OS library (docs/specs/dependencies.md): no new third-party row. PUBLIC, because
    # this is a static library and whoever links it needs the import library too.
    target_link_libraries(tessera_appfw_net PUBLIC winhttp)
    target_compile_definitions(tessera_appfw_net PUBLIC TESSERA_NET_HAS_WINHTTP=1)
    set(TESSERA_NET_REAL_BACKEND ON)
endif ()

# The Linux back end (issue #836, ADR-052): libcurl's multi interface. The SYSTEM libcurl, so TLS and
# the trust store are the distro's and arrive with its security updates (ADR-052 item 5); nothing is
# vendored. Linked only into this module, so an app that does not use `net` links none of it. When no
# libcurl is found the back end is simply not built and the seam reports `unsupported` through
# `available()`; that is a status line, not an error.
if (UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
    option(TESSERA_NET_CURL "Build the libcurl NetTransport (Linux, system libcurl)" ON)
    if (TESSERA_NET_CURL)
        find_package(CURL QUIET)
        if (CURL_FOUND)
            target_sources(tessera_appfw_net PRIVATE curl/net_curl.cpp)
            target_link_libraries(tessera_appfw_net PUBLIC CURL::libcurl)
            target_compile_definitions(tessera_appfw_net PUBLIC TESSERA_NET_HAS_CURL=1)
            set(TESSERA_NET_REAL_BACKEND ON)
        else ()
            message(STATUS "Tessera: libcurl not found; the Linux net back end is not built")
        endif ()
    endif ()
endif ()

target_include_directories(tessera_appfw_net PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_net PUBLIC cxx_std_23)

# `tessera_harness` is PUBLIC: `fetch_host.hpp` decodes JSON in a header generated code includes.
target_link_libraries(tessera_appfw_net
    PUBLIC tessera_appfw_core tessera_runtime tessera_harness)

# Network images (#1300, docs/design/network-images.md): the `RemoteImageSource` a network `Image`
# binds to. It joins net (the fetch), storage (the disk cache) and the image codec's header probe, so
# it is its own target: an app without network images links none of it. The paint seam it implements
# is a header (include/tessera/ui/paint/remote_image.hpp), so nothing here links the UI.
add_library(tessera_appfw_net_image STATIC
    net_image_entry.cpp
    net_image_fetch.cpp
    # The lazily built stack an app host installs (the window device owns one): nothing is created
    # until the first network image, so an app without one starts no thread and opens no socket.
    net_image_host.cpp
    net_image_loader.cpp)
target_include_directories(tessera_appfw_net_image PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_appfw_net_image PUBLIC cxx_std_23)
target_link_libraries(tessera_appfw_net_image
    PUBLIC tessera_appfw_net tessera_appfw_storage tessera_image
    PRIVATE tessera_hal_filesystem)

# Progressive media over the HTTP service (issue #1303): ranged block requests behind the media
# engine's byte-source seam. Its own library, so an app without network video links none of it.
add_library(tessera_appfw_media STATIC
    http_media_blocks.cpp
    http_media_source.cpp)
target_include_directories(tessera_appfw_media PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_appfw_media PUBLIC cxx_std_23)
target_link_libraries(tessera_appfw_media
    PUBLIC tessera_media tessera_appfw_net tessera_runtime)

# ADR-050 layer 1 module: `tessera_appfw_live` (issue #1535, ADR-112). The live connection service:
# a transport seam (no socket anywhere in it), two wire dialects, reconnect/polling, topic observables
# and invalidation into `QueryClient`. A separate library so an app without live data links none of
# it. `Observable` (appfw_core) needs the scene's `UpdateScheduler` at the final link, as for
# navigation. The JSON codec is the harness leaf library, PRIVATE like navigation's.
add_library(tessera_appfw_live STATIC
    live_codec.cpp
    live_fake.cpp
    live_hub.cpp
    live_service.cpp
    signalr_negotiate.cpp
    websocket_frame.cpp
    websocket_handshake.cpp)

target_include_directories(tessera_appfw_live PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_live PUBLIC cxx_std_23)

target_link_libraries(tessera_appfw_live
    PUBLIC tessera_appfw_net tessera_appfw_core tessera_runtime
    PRIVATE tessera_harness)

# ADR-050 layer 1 module: `tessera_appfw_shell` (issue #450, docs/specs/platform-shell-v1.md,
# ADR-030). A separate static library for the same reason as storage, i18n, navigation and net: an
# app that does not adopt the shell links none of it.
#
# Dependencies, and why each is the narrowest one:
#   * `tessera_appfw_core` for the layer-1 build boundary and the service contract. It is PUBLIC
#     because a caller names the module's types next to a service.
#   * `tessera_runtime` for the three layer-0 seams the module is handed rather than inventing:
#     `CompletionQueue` (where a result is delivered), `CancellationToken` (how an operation is
#     cancelled) and `Clock` (`ManualClock` in tests, which is what makes `FakeShell` deterministic).
#     `tessera_appfw_core` already links it PUBLIC, so naming it is documentation as much as
#     configuration.
#
# Deliberately *not* linked, and this is the whole point of the backend seam: no `user32`, no
# `comdlg32`, no `ole32`, no `shell32`, no `shlobj`. `shell_backend.hpp` is the only place a platform
# plugs in, and the Win32 back end is a separate target (`tessera_appfw_shell_win32`) that only a
# Windows build links. The headless contract suite therefore compiles and runs on every lane,
# including lavapipe and the Wasm lane, with no platform library anywhere in it.
add_library(tessera_appfw_shell STATIC
    shell.cpp
    shell_fake.cpp
    shell_impl.cpp
    shell_impl_requests.cpp
    shell_url.cpp)

target_include_directories(tessera_appfw_shell PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_shell PUBLIC cxx_std_23)

target_link_libraries(tessera_appfw_shell
    PUBLIC tessera_appfw_core tessera_runtime)

# `LinkRouter` (issue #542, ADR-059 group B): what an `a href` does. It joins two optional modules,
# so it is its own target and an app that links neither navigation nor the shell links none of it.
add_library(tessera_appfw_link STATIC
    link_router.cpp)

target_include_directories(tessera_appfw_link PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_link PUBLIC cxx_std_23)

target_link_libraries(tessera_appfw_link
    PUBLIC tessera_appfw_navigation tessera_appfw_shell)

# The Win32 back end (issue #450, section 1's Windows column). It is its own target so the platform
# libraries are linked only where they exist, and so a Linux or Wasm build never sees a `windows.h`.
# It depends on the module for the seam types and on `tessera_hal_platform` for the process
# clipboard that already exists (the HAL seam is where the `OpenClipboard` retry budget lives, and
# this back end must not grow a second copy of it).
if (WIN32)
    add_library(tessera_appfw_shell_win32 STATIC
        ${PROJECT_SOURCE_DIR}/src/platform/windows/shell_win32.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/windows/shell_win32_dialogs.cpp)

    target_include_directories(tessera_appfw_shell_win32 PUBLIC
        ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/src/platform/windows)

    target_compile_features(tessera_appfw_shell_win32 PUBLIC cxx_std_23)

    target_link_libraries(tessera_appfw_shell_win32
        PUBLIC tessera_appfw_shell
        PRIVATE tessera_hal_platform comdlg32 ole32 shell32 user32)
endif()

# The Linux and Wasm OpenUrl back ends (issue #1123). Both are pure C++ over an injected launcher or
# opener, so they build and are tested on every non-Windows lane; the only platform call is
# `posix_spawnp` (Linux) or the `tessera_js_open_url` import (Emscripten, host/library_tessera_web.js).
if (UNIX AND NOT APPLE AND NOT ANDROID AND NOT EMSCRIPTEN)
    add_library(tessera_appfw_shell_linux STATIC
        ${PROJECT_SOURCE_DIR}/src/platform/linux/shell_linux.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/linux/portal_open_uri.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/linux/portal_file_chooser.cpp
        ${PROJECT_SOURCE_DIR}/src/platform/linux/portal_file_chooser_wire.cpp)
    target_include_directories(tessera_appfw_shell_linux PUBLIC
        ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/src/platform/linux)
    target_compile_features(tessera_appfw_shell_linux PUBLIC cxx_std_23)
    target_link_libraries(tessera_appfw_shell_linux PUBLIC tessera_appfw_shell tessera_dbus)
endif()

add_library(tessera_appfw_shell_web STATIC
    ${PROJECT_SOURCE_DIR}/src/platform/web/shell_web.cpp)
target_include_directories(tessera_appfw_shell_web PUBLIC
    ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/src/platform/web)
target_compile_features(tessera_appfw_shell_web PUBLIC cxx_std_23)
target_link_libraries(tessera_appfw_shell_web PUBLIC tessera_appfw_shell)

# The Android OpenUrl back end (issue #1129): pure C++ over an injected launcher, so it builds and is
# tested on every lane with no NDK. The JNI launcher is `android/app/src/main/cpp/open_url_bridge.cpp`,
# compiled only into the APK's native library.
add_library(tessera_appfw_shell_android STATIC
    ${PROJECT_SOURCE_DIR}/src/platform/android/shell_android.cpp)
target_include_directories(tessera_appfw_shell_android PUBLIC
    ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/src/platform/android)
target_compile_features(tessera_appfw_shell_android PUBLIC cxx_std_23)
target_link_libraries(tessera_appfw_shell_android PUBLIC tessera_appfw_shell)

# ADR-050 layer 1 module: `tessera_appfw_permission` (issue #451, docs/specs/permissions-v1.md). A
# separate static library for the same reason as storage, i18n, navigation, net and shell: an app that
# does not ask the user for anything links none of it.
#
# Dependencies, and why each is the narrowest one:
#   * `tessera_appfw_core` for the layer-1 build boundary and the service contract. It is PUBLIC
#     because a caller names the module's types next to a service.
#   * `tessera_runtime` for the three layer-0 seams the module is handed rather than inventing:
#     `CompletionQueue` (where an answer is delivered), `CancellationToken` (how a request is
#     cancelled) and `Clock` (`ManualClock` in tests, which is what makes `FakePermissionBackend`
#     deterministic). `tessera_appfw_core` already links it PUBLIC, so naming it is documentation as
#     much as configuration.
#
# Deliberately *not* linked, and this is the whole point of the backend seam: no Android NDK
# `ActivityCompat`, no `AVFoundation`, no `Windows.Security.Authorization`, no macOS
# `AVCaptureDevice`. `permission.hpp` is the only place a platform plugs in. The contract suite
# therefore compiles and runs on every lane, including lavapipe and the Wasm lane, with no platform
# library anywhere in it. No per-platform back end ships in this slice: the fake is what an app, a
# headless run and the studio panel (#448) use (spec section 11).
add_library(tessera_appfw_permission STATIC
    permission_fake.cpp
    permission_service.cpp
    # The coroutine half of the service (the `runtime::Task` wrapper and its awaiter). Its own TU
    # because `permission_service.cpp` is at its file-size budget and the split is along the line the
    # code already had: the state machine and its rules, then the async shape.
    permission_service_task.cpp)

target_include_directories(tessera_appfw_permission PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_permission PUBLIC cxx_std_23)

target_link_libraries(tessera_appfw_permission
    PUBLIC tessera_appfw_core tessera_runtime)

# ADR-050 layer 1 module: `tessera_appfw_sensor` (docs/specs/sensors-v1.md). A separate static
# library for the same reason as permission, shell and notification: an app that reads no sensor
# links none of it. Policy over a `SensorBackend` seam; no platform back end ships in this slice,
# the fake is the in-tree one. It links only layer 0 (`tessera_runtime`, for the clock the fake
# stamps from) and layer 1's core boundary, exactly like permission: `permission.hpp` is the only
# place a platform plugs in there, and `sensor.hpp` is the only place one plugs in here.
add_library(tessera_appfw_sensor STATIC
    sensor_fake.cpp
    sensor_hub.cpp
    sensor_hub_face.cpp
    sensor_ring.cpp)

target_include_directories(tessera_appfw_sensor PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_sensor PUBLIC cxx_std_23)

# The hub (slice 2) gates geolocation through the permission module's service, so the sensor
# library links it PUBLIC (a caller names `PermissionService*` in the hub ctor and must link what
# it names). A composition with no location permission passes null and never consults it.
target_link_libraries(tessera_appfw_sensor
    PUBLIC tessera_appfw_core tessera_runtime tessera_appfw_permission)

# ADR-050 layer 1 module: `tessera_appfw_capture` (design compute-dataflow S2, docs/specs/
# media-capture-v1.md). A separate static library for the same reason as permission, i18n,
# navigation, net and shell: an app that does not capture links none of it.
#
# Dependencies, and why each is the narrowest one:
#   * `tessera_appfw_core` for the layer-1 build boundary and the service contract. It is PUBLIC
#     because a caller names the module's types next to a service.
#   * `tessera_runtime` for the layer-0 seams the module is handed rather than inventing:
#     `CompletionQueue` (where a result is delivered), `Clock` (`ManualClock` in tests, which is
#     what makes `FakeCaptureDevice` deterministic) and `Task` (the service coroutines).
#     `tessera_appfw_core` already links it PUBLIC, so naming it is documentation as much as
#     configuration.
#   * `tessera_appfw_permission` for the `PermissionService::status()` gate: the pipeline never
#     opens hardware before `Granted` (media-capture-v1 section 7; design 9.1 rule 4). It is
#     PUBLIC because `capture_pipeline.hpp` names `PermissionService*` in its constructor.
#   * `tessera_scene` is deliberately NOT linked here: `Observable<T>` is a header-only template
#     over the scene module's `UpdateScheduler`, and linking the scene library would pull the
#     whole scene graph into an app that only wants to capture. As with navigation and live, the
#     observable's teardown calls `UpdateScheduler::detach`, so the final link needs the symbol
#     from whichever target the app already has - this module's test target links `tessera_scene`
#     for exactly that reason, and so does every app that renders.
#
# Deliberately *not* linked, and this is the whole point of the backend seam: no Media
# Foundation, no V4L2/PipeWire, no CUDA/TensorRT, no Vulkan external import. `capture_backend.hpp`
# is the only place a platform source plugs in and `capture_stage.hpp` is the only place a
# compute library plugs in - both are plain C++ interfaces with no vendor type anywhere. The CPU
# stage is the test oracle; a real source (S5/S8) and a user stage (S7) are separate targets
# that plug into the same seam. The interim compute thread is a member `std::thread` joined in
# stop() (capture_pipeline_thread.cpp); S1's `ServiceThread` replaces it without touching the
# seam.
add_library(tessera_appfw_capture STATIC
    capture_fake.cpp
    capture_pipeline.cpp
    capture_pipeline_step.cpp
    capture_pipeline_thread.cpp
    capture_pool.cpp
    capture_pressure_host.cpp
    capture_stage.cpp
    media_capture_service.cpp
    media_capture_service_state.cpp)

target_include_directories(tessera_appfw_capture PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_capture PUBLIC cxx_std_23)

target_link_libraries(tessera_appfw_capture
    PUBLIC tessera_appfw_core tessera_runtime tessera_appfw_permission)

# ADR-050 layer 1 module: `tessera_appfw_notification` (issue #452, docs/specs/notifications-v1.md).
# Policy (consent, channels, deduplication, cold/hot activation) over a `NotificationBackend` seam;
# the fake is in this library, the platform back ends are the two below it. It sits on the permission
# and navigation modules because consent and activation routing are theirs.
add_library(tessera_appfw_notification STATIC
    notification_fake.cpp
    notification_service.cpp)

target_include_directories(tessera_appfw_notification PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_notification PUBLIC cxx_std_23)

target_link_libraries(tessera_appfw_notification
    PUBLIC tessera_appfw_permission tessera_appfw_navigation)

# Issue #1036: the OS back ends, one library each so an app links only what it posts through. The
# freedesktop one names only the D-Bus transport seam, so it builds and is tested off Linux too; it
# owns a thread, which is why the Wasm build leaves it out.
if (NOT EMSCRIPTEN)
    find_package(Threads REQUIRED)
    add_library(tessera_appfw_notification_freedesktop STATIC
        notification_freedesktop.cpp
        notification_freedesktop_bus.cpp)
    target_include_directories(tessera_appfw_notification_freedesktop PUBLIC
        ${PROJECT_SOURCE_DIR}/include)
    target_compile_features(tessera_appfw_notification_freedesktop PUBLIC cxx_std_23)
    target_link_libraries(tessera_appfw_notification_freedesktop
        PUBLIC tessera_appfw_notification tessera_dbus tessera_runtime
        PRIVATE Threads::Threads)
endif()
if (WIN32)
    add_library(tessera_appfw_notification_win32 STATIC notification_win32.cpp)
    target_include_directories(tessera_appfw_notification_win32 PUBLIC
        ${PROJECT_SOURCE_DIR}/include)
    target_compile_features(tessera_appfw_notification_win32 PUBLIC cxx_std_23)
    target_link_libraries(tessera_appfw_notification_win32
        PUBLIC tessera_appfw_notification
        PRIVATE shell32 user32)
endif()

# ADR-078 (Proposed) spike: the secret store seam, its async front end and the in-memory test double.
# No platform back end is built here; the ADR decides which ones ship and when. It needs only the
# layer-0 executor and cancellation seams.
add_library(tessera_appfw_secret STATIC
    secret_store.cpp
    secret_service_bus.cpp
    secret_store_fake.cpp
    secret_store_secretservice.cpp
    secret_store_wincred.cpp)

target_include_directories(tessera_appfw_secret PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_appfw_secret PUBLIC cxx_std_23)

# The Secret Service back end speaks D-Bus through the in-tree client (no libsecret, ADR-012).
target_link_libraries(tessera_appfw_secret
    PUBLIC tessera_appfw_core tessera_runtime tessera_dbus)
if (WIN32)
    target_link_libraries(tessera_appfw_secret PRIVATE advapi32)
endif()

if (TESSERA_BUILD_TESTS)
    enable_testing()

    # The secret store contract suite (ADR-078 spike, issue #841): ManualIoExecutor, the fake
    # keystore, a memory log sink for the redaction checks. No thread, no clock, no OS keystore.
    add_executable(appfw_secret_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_secret_tests.cpp)
    target_link_libraries(appfw_secret_tests PRIVATE tessera_appfw_secret tessera_runtime
        tessera_diagnostics)
    add_test(NAME appfw_secret COMMAND appfw_secret_tests)

    # The Secret Service back end against a scripted in-process service (ADR-078, issue #841).
    add_executable(appfw_secret_service_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_secret_service_tests.cpp)
    target_include_directories(appfw_secret_service_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_secret_service_tests PRIVATE tessera_appfw_secret tessera_runtime)
    add_test(NAME appfw_secret_service COMMAND appfw_secret_service_tests)
    if (UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
        # The real UNIX-socket transport and SASL against a real session bus with no Secret Service
        # on it: the "Unavailable" path end to end. Skips (77) without a bus; wrapped in
        # dbus-run-session when installed so a headless lane still has one.
        add_executable(appfw_secret_service_bus_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/appfw_secret_service_bus_tests.cpp)
        target_link_libraries(appfw_secret_service_bus_tests PRIVATE tessera_appfw_secret)
        find_program(TESSERA_DBUS_RUN_SESSION dbus-run-session)
        if (TESSERA_DBUS_RUN_SESSION)
            add_test(NAME appfw_secret_service_bus
                COMMAND ${TESSERA_DBUS_RUN_SESSION} -- $<TARGET_FILE:appfw_secret_service_bus_tests>)
        else()
            add_test(NAME appfw_secret_service_bus COMMAND appfw_secret_service_bus_tests)
        endif()
        set_tests_properties(appfw_secret_service_bus PROPERTIES SKIP_RETURN_CODE 77)
    endif()
    if (WIN32)
        # Real Credential Manager round trip (unique key, erased after). Windows only.
        add_executable(appfw_secret_wincred_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/appfw_secret_wincred_tests.cpp)
        target_link_libraries(appfw_secret_wincred_tests PRIVATE tessera_appfw_secret)
        add_test(NAME appfw_secret_wincred COMMAND appfw_secret_wincred_tests)
    endif()

    # The AF1 tests (ADR-050 section 4): deterministic, driven by `ManualClock` and the completion
    # queue, with no wall clock, no sleeps and no network.
    # Issue #1898: the layered config (hand-driven clock, executor, watcher and file system) and
    # the native watcher against a real directory under the build tree.
    add_executable(appfw_config_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_config_tests.cpp)
    target_link_libraries(appfw_config_tests PRIVATE tessera_appfw_config tessera_appfw_storage
                                                     tessera_diagnostics)
    add_test(NAME appfw_config COMMAND appfw_config_tests)

    add_executable(appfw_config_environment_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_config_environment_tests.cpp)
    target_link_libraries(appfw_config_environment_tests PRIVATE tessera_appfw_config
        tessera_diagnostics)
    add_test(NAME appfw_config_environment COMMAND appfw_config_environment_tests)

    add_executable(hal_file_watcher_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/hal_file_watcher_tests.cpp)
    target_link_libraries(hal_file_watcher_tests PRIVATE tessera_hal_filewatch)
    add_test(NAME hal_file_watcher COMMAND hal_file_watcher_tests)

    if (TARGET tessera_appfw_host_override)
        add_executable(appfw_host_override_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/appfw_host_override_tests.cpp)
        target_link_libraries(appfw_host_override_tests PRIVATE tessera_appfw_host_override
            tessera_appfw_storage tessera_app tessera_diagnostics)
        add_test(NAME appfw_host_override COMMAND appfw_host_override_tests)
    endif()

    add_executable(appfw_service_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_service_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_service_context_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_service_runner_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_service_restart_tests.cpp)
    target_link_libraries(appfw_service_tests PRIVATE tessera_appfw_core)
    add_test(NAME appfw_service COMMAND appfw_service_tests)

    # ADR-050 section 3.1 item 6: `Application::require_services` gates `launch()` on the services the
    # generated components require.
    add_executable(appfw_service_requirements_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_service_requirements_tests.cpp)
    target_link_libraries(appfw_service_requirements_tests PRIVATE tessera_appfw_core)
    add_test(NAME appfw_service_requirements COMMAND appfw_service_requirements_tests)

    # AF4 (issue #176, ADR-050 section 6): `Observable<T>` is a header-only template over the scene
    # module's `UpdateScheduler`, so this target links `tessera_scene` directly. The allocation test
    # is a separate TU on purpose: it replaces global `operator new`, which would count the other
    # tests' setup too.
    add_executable(appfw_observable_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_observable_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_observable_subscription_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_observable_allocation.cpp)
    target_include_directories(appfw_observable_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_observable_tests PRIVATE tessera_scene)

    # appfw_observable_allocation.cpp replaces the global operator new/delete to count allocations;
    # see the helper's comment.
    tessera_allow_allocator_override(appfw_observable_tests)

    add_test(NAME appfw_observable COMMAND appfw_observable_tests)
    # The AF3 tests (issue #175, ADR-050 section 2): the state table of section 2 row by row, the
    # ordered-event vector a transition produces, the termination gate and `Defer`, and the
    # lifecycle script replayed through the same state machine every platform lane runs.
    add_executable(appfw_lifecycle_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_lifecycle_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_lifecycle_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_application_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_lifecycle_script_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_lifecycle_seam_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_window_registry_tests.cpp)
    target_include_directories(appfw_lifecycle_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    # `tessera_scene` for the `UpdateScheduler` the pressure-detector seam constructs (the
    # observable suite's reason); `tessera_diagnostics` for the detector's borrowed seams.
    target_link_libraries(appfw_lifecycle_tests PRIVATE tessera_appfw_core tessera_scene
                                                        tessera_diagnostics)
    target_compile_definitions(appfw_lifecycle_tests PRIVATE
        TESSERA_LIFECYCLE_SCRIPT_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/lifecycle")
    add_test(NAME appfw_lifecycle COMMAND appfw_lifecycle_tests)

    # ADR-142 landing 4: the observable bridge delivering drained process `SystemEvent`s to
    # app/services at the tick boundary. Deterministic: ManualPlatform + scripted LoopClient + an
    # UpdateScheduler flush, no OS window or clock sleep.
    add_executable(system_event_bridge_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/system_event_bridge_tests.cpp)
    target_link_libraries(system_event_bridge_tests PRIVATE
        tessera_appfw_core tessera_scene tessera_hal_platform tessera_runtime)
    add_test(NAME system_event_bridge COMMAND system_event_bridge_tests)

    # AF7 (issue #179, ADR-050 section 8 row `storage`): the storage contract suite. It is
    # deterministic end to end - `ManualIoExecutor` for the executor seam, a fake `FileSystem` that
    # records the step order and can be made to fail at any single step, and a scratch directory
    # under this build tree for the one real-file test. No thread, no sleep, no wall clock, and no
    # `%TEMP%` path.
    add_executable(appfw_storage_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_storage_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_storage_atomic_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_storage_cancel_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_storage_corruption_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_storage_executor_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_storage_migration_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_storage_cache_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_storage_stream_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_storage_file_tests.cpp)
    target_include_directories(appfw_storage_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_storage_tests PRIVATE tessera_appfw_storage tessera_runtime)
    target_compile_definitions(appfw_storage_tests PRIVATE
        TESSERA_STORAGE_SCRATCH_DIR="${PROJECT_BINARY_DIR}/storage-scratch")
    add_test(NAME appfw_storage COMMAND appfw_storage_tests)
    # Issue #1859 / ADR-147 decision 2: in-flight cancellation through the HAL file system. The
    # fake blocks until a cancellation callback fires (or a ManualClock deadline expires); the
    # native chunk-fallback cases run against the scratch directory.
    add_executable(appfw_storage_inflight_cancel_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_storage_inflight_cancel_tests.cpp)
    target_link_libraries(appfw_storage_inflight_cancel_tests PRIVATE
        tessera_appfw_storage tessera_runtime)
    target_compile_definitions(appfw_storage_inflight_cancel_tests PRIVATE
        TESSERA_STORAGE_SCRATCH_DIR="${PROJECT_BINARY_DIR}/storage-scratch")
    add_test(NAME appfw_storage_inflight_cancel
        COMMAND appfw_storage_inflight_cancel_tests)
    # Issue #1859 / ADR-147 decision 5: latest-wins coalescing for settings-style writes.
    add_executable(settings_coalescer_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/settings_coalescer_tests.cpp)
    target_link_libraries(settings_coalescer_tests PRIVATE
        tessera_appfw_storage tessera_runtime)
    add_test(NAME settings_coalescer COMMAND settings_coalescer_tests)
    # ADR-144 pipeline cache persistence behind the shared CacheStore (issue #1860).
    add_executable(appfw_pipeline_cache_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_pipeline_cache_tests.cpp)
    target_link_libraries(appfw_pipeline_cache_tests PRIVATE
        tessera_appfw_storage tessera_rhi_null tessera_runtime)
    add_test(NAME appfw_pipeline_cache COMMAND appfw_pipeline_cache_tests)
    # ADR-145 (issue #1860): app-side cache lifecycle (slow read, cold fallbacks, restart load,
    # teardown without wait_idle) and the post-first-frame pre-warm scheduler.
    add_executable(appfw_pipeline_cache_host_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/pipeline_cache_host_tests.cpp)
    target_link_libraries(appfw_pipeline_cache_host_tests PRIVATE
        tessera_appfw_storage tessera_rhi_null tessera_runtime)
    add_test(NAME appfw_pipeline_cache_host COMMAND appfw_pipeline_cache_host_tests)
    add_executable(appfw_pipeline_prewarm_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/pipeline_prewarm_tests.cpp)
    target_link_libraries(appfw_pipeline_prewarm_tests PRIVATE
        tessera_appfw_storage tessera_rhi_null tessera_runtime)
    tessera_allow_allocator_override(appfw_pipeline_prewarm_tests)
    add_test(NAME appfw_pipeline_prewarm COMMAND appfw_pipeline_prewarm_tests)
    # Issue #1227: the zustand persist adapter over Storage (fake disk, manual executor and flush).
    add_executable(appfw_persist_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_persist_tests.cpp)
    target_include_directories(appfw_persist_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_persist_tests PRIVATE
        tessera_appfw_storage tessera_scene tessera_runtime)
    add_test(NAME appfw_persist COMMAND appfw_persist_tests)
    # AF2 (issue #174, ADR-050 section 5 item 1): `TaskScope`'s structured cancellation. The
    # acceptance here is the roadmap row's "closing a scope cancels and drains"; the timer wake
    # source it also names is layer 0 and is tested by `runtime_timer` in `src/runtime`.
    add_executable(appfw_task_scope_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_task_scope_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_task_scope_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_task_scope_suspension_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_task_scope_cancel_tests.cpp)
    target_include_directories(appfw_task_scope_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_task_scope_tests PRIVATE tessera_appfw_core)
    add_test(NAME appfw_task_scope COMMAND appfw_task_scope_tests)
    # ADR-104 (issue #1526): `TimerHost`, the timers an effect starts, on the injected clock and the
    # loop's timer queue.
    add_executable(appfw_timer_host_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/timer_host_tests.cpp)
    target_link_libraries(appfw_timer_host_tests PRIVATE tessera_appfw_core)
    add_test(NAME appfw_timer_host COMMAND appfw_timer_host_tests)
    # ADR-104 decision 2 (issue #1524): `AsyncEffectHost`, the effect runs of `useAsyncEffect` as
    # tasks under a lent `TaskScope`.
    add_executable(appfw_async_effect_host_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/async_effect_host_tests.cpp)
    target_link_libraries(appfw_async_effect_host_tests PRIVATE tessera_appfw_core)
    add_test(NAME appfw_async_effect_host COMMAND appfw_async_effect_host_tests)
    # Issue #453: the in-process background policy (checkpoint, timer pause, scope cancel).
    add_executable(appfw_background_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_background_tests.cpp)
    target_include_directories(appfw_background_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_background_tests PRIVATE tessera_appfw_core)
    add_test(NAME appfw_background COMMAND appfw_background_tests)
    # Issue #1043: OS-scheduled job contract, fake scheduler and the headless host.
    add_executable(appfw_background_job_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_background_job_tests.cpp)
    target_include_directories(appfw_background_job_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_background_job_tests PRIVATE tessera_appfw_core)
    add_test(NAME appfw_background_job COMMAND appfw_background_job_tests)

    # AF8 (issue #195, docs/specs/i18n-v1.md): locale negotiation, the compiled message catalog, the
    # locale service's change signal, and the locale-change dirty classification. The relayout
    # assertion links `tessera_layout` because it drives the *real* text measure callback with the
    # same text cache, so what it asserts is the box layout will produce, not a mock of it.
    add_executable(appfw_i18n_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_i18n_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_i18n_locale_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_i18n_catalog_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_i18n_service_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_i18n_relayout_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_i18n_layout_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_i18n_format_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_i18n_data_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_i18n_json_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_i18n_scope_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_i18n_scope_format_tests.cpp)
    target_include_directories(appfw_i18n_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_i18n_tests PRIVATE tessera_appfw_i18n tessera_layout)
    add_test(NAME appfw_i18n COMMAND appfw_i18n_tests)

    # Navigation (issue #196, docs/specs/navigation-v1.md): the four acceptance groups, one TU each, so a
    # failure names route, back, deep-link or restore. It links `tessera_scene` for `UpdateScheduler`,
    # which `Observable<T>` attaches a ticket to and calls `detach` on in its destructor - the same reason
    # the AF4 observable target links it. Everything else is deterministic: the route table is explicit
    # data, the deep links are strings, and a restore runs on `ManualIoExecutor` against an in-memory file
    # system, so no test in the suite reads a clock, an OS, a network or a real file.
    add_executable(appfw_navigation_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_navigation_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_navigation_route_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_navigation_back_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_navigation_deep_link_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_navigation_restore_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_navigation_transition_tests.cpp)
    target_include_directories(appfw_navigation_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_navigation_tests PRIVATE
        tessera_appfw_navigation tessera_scene tessera_runtime)
    add_test(NAME appfw_navigation COMMAND appfw_navigation_tests)

    # The router shim's service (docs/specs/router-shim-v1.md, issue #549): `navigate` over the real
    # controller, so route match, params, back and a deep link are asserted through the service the
    # TSX shim lowers to.
    add_executable(appfw_router_service_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_router_service_tests.cpp)
    target_include_directories(appfw_router_service_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_router_service_tests PRIVATE
        tessera_appfw_navigation tessera_scene tessera_runtime)
    add_test(NAME appfw_router_service COMMAND appfw_router_service_tests)

    # The blocker, the query and the unload guard (ADR-105, issues #1528 and #1529): over the real
    # controller and service, deterministic like the suites above.
    add_executable(appfw_navigation_guard_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_navigation_guard_tests.cpp)
    target_include_directories(appfw_navigation_guard_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_navigation_guard_tests PRIVATE
        tessera_appfw_navigation tessera_scene tessera_runtime)
    add_test(NAME appfw_navigation_guard COMMAND appfw_navigation_guard_tests)

    # Networking (issue #197, docs/specs/networking-v1.md): the contract suite of section 5, one TU
    # per acceptance group so a failure names the group. Deterministic end to end - `ManualClock` for
    # every instant, `ManualIoExecutor` for the I/O stage, `FakeNet` for the network, a hand-fired
    # `TimerQueue` for the deadline and a hand-drained `CompletionQueue` for delivery - so no test
    # opens a socket, reads a wall clock, sleeps or starts a thread. It links `tessera_runtime` for
    # `RuntimeLoop` (the "a pending request idles with zero presents" case drives the real loop) and
    # nothing else: there is no platform network library anywhere in this target.
    # The loopback lane's server (issue #882, networking-v1 section 5). It is built always, not only
    # in the opt-in lane: it depends on nothing but sockets, so building it costs a few milliseconds
    # and its own tests run in normal CI. The lane gate is on the tests that drive a REAL back end,
    # which is what needs a listening socket and a thread.
    add_executable(appfw_loopback_server_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_loopback_server_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/support/loopback_server.cpp)
    target_include_directories(appfw_loopback_server_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_features(appfw_loopback_server_tests PRIVATE cxx_std_23)
    if (WIN32)
        # Winsock is the one platform library this helper needs; elsewhere the BSD sockets are in libc.
        target_link_libraries(appfw_loopback_server_tests PRIVATE ws2_32)
    endif ()
    add_test(NAME appfw_loopback_server COMMAND appfw_loopback_server_tests)

    add_executable(appfw_data_layer_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_data_layer_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_data_layer_query_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_data_layer_mutation_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_data_layer_interceptor_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_data_layer_port_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_data_layer_fetch_tests.cpp)
    target_include_directories(appfw_data_layer_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_data_layer_tests PRIVATE tessera_appfw_net tessera_runtime)
    add_test(NAME appfw_data_layer COMMAND appfw_data_layer_tests)

    add_executable(appfw_live_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_live_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_live_codec_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_live_service_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_live_cookie_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_live_hub_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_live_websocket_tests.cpp)
    target_include_directories(appfw_live_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_live_tests PRIVATE
        tessera_appfw_live tessera_appfw_net tessera_scene tessera_runtime)
    add_test(NAME appfw_live COMMAND appfw_live_tests)

    add_executable(appfw_net_winhttp_map_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_winhttp_map_tests.cpp)
    target_link_libraries(appfw_net_winhttp_map_tests PRIVATE tessera_appfw_net)
    add_test(NAME appfw_net_winhttp_map COMMAND appfw_net_winhttp_map_tests)

    add_executable(appfw_net_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_state_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_error_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_redirect_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_thread_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_request_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_http_service_tests.cpp)
    target_include_directories(appfw_net_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_net_tests PRIVATE tessera_appfw_net tessera_runtime)
    add_test(NAME appfw_net COMMAND appfw_net_tests)

    # Network images (#1300): FakeNet behind a real NetClient, FakeFileSystem behind a CacheStore,
    # ManualClock for every deadline. One binary per half so a failure names the rule.
    add_executable(appfw_net_image_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_image_tests.cpp)
    target_include_directories(appfw_net_image_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_net_image_tests PRIVATE tessera_appfw_net_image tessera_runtime)
    add_test(NAME appfw_net_image COMMAND appfw_net_image_tests)
    add_executable(appfw_net_image_disk_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_image_disk_tests.cpp)
    target_include_directories(appfw_net_image_disk_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_net_image_disk_tests PRIVATE tessera_appfw_net_image tessera_runtime)
    add_test(NAME appfw_net_image_disk COMMAND appfw_net_image_disk_tests)
    # The app host's lazy stack: nothing built until the first network image, then built once.
    add_executable(appfw_net_image_host_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_image_host_tests.cpp)
    target_include_directories(appfw_net_image_host_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_net_image_host_tests PRIVATE tessera_appfw_net_image tessera_paint
                                                             tessera_scene tessera_runtime)
    add_test(NAME appfw_net_image_host COMMAND appfw_net_image_host_tests)

    # Progressive media (#1303): an in-memory server with `Range` support and a hand-drained queue.
    add_executable(appfw_http_media_source_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_http_media_source_tests.cpp)
    target_include_directories(appfw_http_media_source_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit ${PROJECT_SOURCE_DIR}/src/appfw)
    target_link_libraries(appfw_http_media_source_tests PRIVATE tessera_appfw_media)
    add_test(NAME appfw_http_media_source COMMAND appfw_http_media_source_tests)

    # The real-back-end lane (issues #835 and #836, networking-v1 section 5): one contract file, run
    # against whichever OS back end this build has (WinHTTP on Windows, libcurl on Linux) and an
    # in-process loopback server. Opt-in, because it needs a listening socket and a thread; no test in
    # it touches the external network.
    option(TESSERA_NET_LOOPBACK_TESTS "Run the net contract suite against a real back end over loopback" OFF)
    if (TESSERA_NET_LOOPBACK_TESTS AND TESSERA_NET_REAL_BACKEND)
        add_executable(appfw_net_loopback_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_loopback_tests.cpp
            ${PROJECT_SOURCE_DIR}/tests/unit/support/loopback_server.cpp)
        target_include_directories(appfw_net_loopback_tests PRIVATE
            ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/tests/unit)
        target_link_libraries(appfw_net_loopback_tests PRIVATE tessera_appfw_net tessera_runtime)
        if (WIN32)
            target_link_libraries(appfw_net_loopback_tests PRIVATE ws2_32)
        endif ()
        add_test(NAME appfw_net_loopback COMMAND appfw_net_loopback_tests)
    endif ()

    add_executable(appfw_net_curl_map_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_net_curl_map_tests.cpp)
    target_link_libraries(appfw_net_curl_map_tests PRIVATE tessera_appfw_net)
    add_test(NAME appfw_net_curl_map COMMAND appfw_net_curl_map_tests)

    # The shell contract suite (issue #450, docs/specs/platform-shell-v1.md section 9): one TU per
    # acceptance group, so a failure names the rule. Deterministic end to end - `ManualClock` for
    # every instant, `FakeShell` for the platform, a hand-drained `CompletionQueue` for delivery - so
    # no test opens a dialog, touches a real clipboard, reads a wall clock, sleeps, starts a thread or
    # touches the file system. It links `tessera_appfw_shell` and nothing platform-specific, which is
    # what lets the same suite run on Windows, Linux and the Wasm lane.
    add_executable(appfw_shell_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_path_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_capability_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_clipboard_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_dialog_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_drop_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_task_tests.cpp)
    target_include_directories(appfw_shell_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_shell_tests PRIVATE tessera_appfw_shell tessera_runtime)
    add_test(NAME appfw_shell COMMAND appfw_shell_tests)

    # The Win32 back end's external-URL path (issue #1040), with the launcher injected so no browser
    # starts. Windows only: the back end does not exist elsewhere.
    if (WIN32)
        add_executable(appfw_shell_win32_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_win32_tests.cpp)
        target_include_directories(appfw_shell_win32_tests PRIVATE
            ${PROJECT_SOURCE_DIR}/src/platform/windows)
        target_link_libraries(appfw_shell_win32_tests PRIVATE
            tessera_appfw_shell_win32 tessera_hal_platform tessera_runtime)
        add_test(NAME appfw_shell_win32 COMMAND appfw_shell_win32_tests)
    endif()

    # The OpenUrl refusal floor and the Linux/Wasm back ends over injected launchers (issue #1123).
    # The one real-process case spawns `/bin/true`/`/bin/false`, POSIX only.
    add_executable(appfw_shell_open_url_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_open_url_tests.cpp)
    target_include_directories(appfw_shell_open_url_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_shell_open_url_tests PRIVATE
        tessera_appfw_shell_web tessera_runtime)
    if (TARGET tessera_appfw_shell_linux)
        target_link_libraries(appfw_shell_open_url_tests PRIVATE tessera_appfw_shell_linux)
        target_compile_definitions(appfw_shell_open_url_tests PRIVATE TESSERA_TEST_LINUX_SHELL=1)
    endif()
    add_test(NAME appfw_shell_open_url COMMAND appfw_shell_open_url_tests)

    # The Android back end over an injected launcher (issue #1129); host-only, no NDK.
    add_executable(appfw_shell_android_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_android_tests.cpp)
    target_link_libraries(appfw_shell_android_tests PRIVATE
        tessera_appfw_shell_android tessera_runtime)
    add_test(NAME appfw_shell_android COMMAND appfw_shell_android_tests)

    # The portal OpenURI launcher over the loopback bus and the PATH lookup (issue #1129).
    if (TARGET tessera_appfw_shell_linux)
        add_executable(appfw_shell_portal_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_portal_tests.cpp)
        target_link_libraries(appfw_shell_portal_tests PRIVATE
            tessera_appfw_shell_linux tessera_dbus tessera_runtime)
        add_test(NAME appfw_shell_portal COMMAND appfw_shell_portal_tests)

        # The Linux file-dialog back end and FileChooser wire exchange (issue #1247).
        add_executable(appfw_shell_linux_dialogs_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_linux_dialogs_tests.cpp)
        target_include_directories(appfw_shell_linux_dialogs_tests PRIVATE
            ${PROJECT_SOURCE_DIR}/src/platform/linux)
        target_link_libraries(appfw_shell_linux_dialogs_tests PRIVATE
            tessera_appfw_shell_linux tessera_dbus tessera_runtime)
        add_test(NAME appfw_shell_linux_dialogs COMMAND appfw_shell_linux_dialogs_tests)

        # The same launcher against a real session bus (issue #1160). Skips with no bus; see the
        # file for TESSERA_LIVE_PORTAL_EXPECT and how to run it under dbus-run-session.
        add_executable(appfw_shell_portal_live_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/appfw_shell_portal_live_tests.cpp)
        target_link_libraries(appfw_shell_portal_live_tests PRIVATE
            tessera_appfw_shell_linux tessera_dbus tessera_runtime)
        add_test(NAME appfw_shell_portal_live COMMAND appfw_shell_portal_live_tests)
    endif()

    # `LinkRouter` (issue #542): internal href through NavController, external URL through the fake
    # shell, scheme policy. Deterministic like both suites it borrows fixtures from.
    add_executable(appfw_link_router_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_link_router_tests.cpp)
    target_include_directories(appfw_link_router_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_link_router_tests PRIVATE
        tessera_appfw_link tessera_scene tessera_runtime)
    add_test(NAME appfw_link_router COMMAND appfw_link_router_tests)

    # The permissions contract suite (issue #451, docs/specs/permissions-v1.md). Deterministic end to
    # end - `ManualClock` for every instant, `FakePermissionBackend` for the platform, a hand-drained
    # `CompletionQueue` for delivery - so no test prompts, reads a wall clock, sleeps, starts a thread
    # or touches an OS permission. It links the module and `tessera_runtime` and nothing platform-
    # specific, which is what lets the same suite run on Windows, Linux and the Wasm lane;
    # `tessera_scene` (the `UpdateScheduler` the permission cells attach to, exactly as the live and
    # notification suites link it) is a test-only dependency - the module library itself stays
    # scene-free and the scheduler arrives through the final link.
    add_executable(appfw_permission_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/permissions_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/permissions_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/permissions_edges_tests.cpp)
    target_include_directories(appfw_permission_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_permission_tests PRIVATE
        tessera_appfw_permission tessera_scene tessera_runtime)
    # Two TUs, one counter and one exit code: `permissions_test_support.hpp` declares the failure count
    # inline, so a failure in either half fails the one binary.
    add_test(NAME appfw_permission COMMAND appfw_permission_tests)

    # The notification contract suite (issue #452, docs/specs/notifications-v1.md section 10):
    # local notifications, consent, cold/hot activation into deep links, and push token/payload
    # events with the held-event bound. Fake back ends, a manual clock and a hand-drained
    # completion queue: no OS, no wall clock.
    add_executable(appfw_notification_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_notification_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_notification_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/appfw_notification_push_tests.cpp)
    target_include_directories(appfw_notification_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_notification_tests PRIVATE
        tessera_appfw_notification tessera_scene tessera_runtime)
    add_test(NAME appfw_notification COMMAND appfw_notification_tests)

    # Issue #1036: the OS back ends. A scripted server (and a recording shell on Windows) stands in
    # for the platform.
    if (TARGET tessera_appfw_notification_freedesktop)
        add_executable(appfw_notification_freedesktop_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/appfw_notification_freedesktop_tests.cpp)
        target_include_directories(appfw_notification_freedesktop_tests PRIVATE
            ${PROJECT_SOURCE_DIR}/tests/unit)
        target_link_libraries(appfw_notification_freedesktop_tests PRIVATE
            tessera_appfw_notification_freedesktop)
        add_test(NAME appfw_notification_freedesktop
            COMMAND appfw_notification_freedesktop_tests)
    endif()
    if (UNIX AND NOT APPLE AND NOT EMSCRIPTEN)
        add_executable(appfw_notification_freedesktop_bus_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/appfw_notification_freedesktop_bus_tests.cpp)
        target_link_libraries(appfw_notification_freedesktop_bus_tests PRIVATE
            tessera_appfw_notification_freedesktop)
        find_program(TESSERA_DBUS_RUN_SESSION dbus-run-session)
        if (TESSERA_DBUS_RUN_SESSION)
            add_test(NAME appfw_notification_freedesktop_bus
                COMMAND ${TESSERA_DBUS_RUN_SESSION} --
                    $<TARGET_FILE:appfw_notification_freedesktop_bus_tests>)
        else()
            add_test(NAME appfw_notification_freedesktop_bus
                COMMAND appfw_notification_freedesktop_bus_tests)
        endif()
        set_tests_properties(appfw_notification_freedesktop_bus PROPERTIES SKIP_RETURN_CODE 77)
    endif()
    if (TARGET tessera_appfw_notification_win32)
        add_executable(appfw_notification_win32_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/appfw_notification_win32_tests.cpp)
        target_link_libraries(appfw_notification_win32_tests PRIVATE
            tessera_appfw_notification_win32)
        add_test(NAME appfw_notification_win32 COMMAND appfw_notification_win32_tests)
    endif()

    # The sensor contract suite (docs/specs/sensors-v1.md): the bounded sample ring and the
    # scripted fake back end. Deterministic end to end - `ManualClock` for every stamp, a
    # recording sink for delivery, no thread, no wall clock and no platform sensor. It links the
    # module and `tessera_runtime`, which is what lets the same suite run on Windows, Linux and
    # the Wasm lane.
    add_executable(appfw_sensor_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/sensor_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/sensor_ring_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/sensor_fake_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/sensor_hub_tests.cpp)
    target_include_directories(appfw_sensor_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    # `tessera_services_types` (header-only) for the builtin-manifest case in sensor_hub_tests.cpp:
    # `builtin_services.hpp` ships with the compiler's services types, which the fake-driven hub
    # suite asserts against without linking the compiler. `tessera_scene` for the `UpdateScheduler`
    # symbols `Observable` attaches/detaches (the navigation module's note applies here too).
    target_link_libraries(appfw_sensor_tests PRIVATE tessera_appfw_sensor tessera_runtime
                                                     tessera_scene tessera_services_types)
    add_test(NAME appfw_sensor COMMAND appfw_sensor_tests)

    # The capture contract suite (design compute-dataflow S2; docs/specs/media-capture-v1.md
    # section 12, tests 1-13 against the fake). Deterministic end to end - `ManualClock` for
    # every instant, `FakeCaptureDevice` for the platform, `FakePermissionBackend` for the
    # permission answer, a hand-drained `CompletionQueue` for delivery and a hand-stepped
    # pipeline - so no test opens a camera, reads a wall clock, sleeps or touches an OS device.
    # The threaded path is exercised with a latch and a hang-guard timeout only. It links
    # `tessera_scene` for `UpdateScheduler`, which `Observable<T>` attaches a ticket to (the
    # navigation/live reason), plus the permission module the gate reads.
    add_executable(appfw_capture_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/capture_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/capture_contract_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/capture_pipeline_tests.cpp
        # The steady-state allocation proof replaces global operator new, so it is its own TU
        # (the observable suite's reason): it would count the other tests' setup too.
        ${PROJECT_SOURCE_DIR}/tests/unit/capture_allocation.cpp)
    target_include_directories(appfw_capture_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_capture_tests PRIVATE
        tessera_appfw_capture tessera_appfw_permission tessera_scene tessera_runtime)
    tessera_allow_allocator_override(appfw_capture_tests)
    add_test(NAME appfw_capture COMMAND appfw_capture_tests)

    # The MediaCaptureService suite (issue #455; docs/specs/media-capture-v1.md): permission
    # refusal as a value, device enumeration/selection, preview lifecycle, still/recording output,
    # interruption/device-loss/storage-full/background failure paths. Deterministic under
    # ManualClock with FakeCaptureDevice, FakePermissionBackend and a hand-drained CompletionQueue.
    add_executable(appfw_media_capture_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/media_capture_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/media_capture_service_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/media_capture_failure_tests.cpp)
    target_include_directories(appfw_media_capture_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_media_capture_tests PRIVATE
        tessera_appfw_capture tessera_appfw_permission tessera_scene tessera_runtime)
    add_test(NAME appfw_media_capture COMMAND appfw_media_capture_tests)

    # Heavy-memory suite (docs/specs/heavy-memory-v1.md sections 4, 5, 7, 9): budget
    # reserve/release/refuse-as-value, counters exactness, peak, zero-budget semantics, pressure
    # registry ordering/RAII/capacity, the fake-pool lease contract, and the capture pressure
    # host ladder. Two TUs, one counter and one exit code (`heavy_memory_test_support.hpp`), so a
    # failure in either half fails the one binary. The allocation steady-state proof replaces
    # global operator new in its own TU (the capture suite's reason).
    add_executable(appfw_heavy_memory_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/heavy_memory_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/heavy_budget_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/pressure_registry_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/capture_pressure_host_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/pressure_detector_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/progress_watchdog_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/progress_watchdog_stuck_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/memory_admission_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/pressure_priority_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/pressure_recovery_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/gpu_pressure_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/service_unload_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/heavy_retention_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/heavy_leak_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/heavy_teardown_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/heavy_memory_allocation.cpp)
    target_include_directories(appfw_heavy_memory_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_heavy_memory_tests PRIVATE
        tessera_appfw_capture tessera_appfw_core tessera_appfw_permission tessera_scene tessera_runtime
        tessera_diagnostics tessera_image tessera_rhi_null)
    tessera_allow_allocator_override(appfw_heavy_memory_tests)
    add_test(NAME appfw_heavy_memory COMMAND appfw_heavy_memory_tests)

    # S1 compute primitives (compute-dataflow section 4.3/4.2/6.2, ADR-102 decision 2): the SPSC
    # ring, the latest-value mailbox, the service thread and the cross-thread observable
    # publisher. Deterministic under ManualClock with a hand-drained completion queue; the two
    # thread-touching suites synchronize on atomics and condition variables, never on sleeps.
    # The publisher suite links tessera_scene because Observable<T> attaches its ticket to an
    # UpdateScheduler, the same reason the AF4 observable target links it.
    add_executable(appfw_compute_primitives_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/compute_primitives_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/spsc_ring_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/latest_mailbox_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/service_thread_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/observable_publisher_tests.cpp)
    target_include_directories(appfw_compute_primitives_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(appfw_compute_primitives_tests PRIVATE
        tessera_appfw_core tessera_scene tessera_runtime)
    add_test(NAME appfw_compute_primitives COMMAND appfw_compute_primitives_tests)
endif()

if (TESSERA_APPFW_SQLITE)
    add_subdirectory(sqlite)
endif()
