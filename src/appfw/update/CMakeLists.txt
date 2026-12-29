# SPDX-License-Identifier: MIT
#
# The updater (issue #1862, docs/specs/updates-and-distribution-v1.md). Its own modules: the window
# driver links the launcher-side one for the health report; checking and downloading stay opt-in.

# The launcher's side: apply, health, rollback and policy. No network code, so the launcher every
# package carries stays small. Signature verification only.
add_library(tessera_appfw_update_launch STATIC
    install.cpp
    install_settings.cpp
    manifest.cpp
    plan.cpp
    policy.cpp
    semver.cpp
    signature.cpp
    slot_files.cpp
    state.cpp)
if (WIN32)
    target_sources(tessera_appfw_update_launch PRIVATE host_win32.cpp policy_win32.cpp)
    target_link_libraries(tessera_appfw_update_launch PRIVATE advapi32)
else ()
    target_sources(tessera_appfw_update_launch PRIVATE host_posix.cpp policy_posix.cpp)
endif ()
target_include_directories(tessera_appfw_update_launch PUBLIC
    ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_appfw_update_launch PUBLIC cxx_std_23)
# storage: the atomic replace. automation: the in-tree SHA-256 (a leaf library).
target_link_libraries(tessera_appfw_update_launch
    PUBLIC tessera_hal_filesystem tessera_runtime tessera_harness
    PRIVATE tessera_appfw_storage tessera_automation tessera_monocypher)

# The app's side: check, download and stage.
add_library(tessera_appfw_update STATIC
    client.cpp
    engine_check.cpp
    engine_stage.cpp
    policy_apply.cpp
    source.cpp
    source_http.cpp)
target_compile_features(tessera_appfw_update PUBLIC cxx_std_23)
target_link_libraries(tessera_appfw_update
    PUBLIC tessera_appfw_update_launch tessera_appfw_net
    PRIVATE tessera_appfw_storage tessera_automation)

# Signing and release-folder checks, for release tooling only.
add_library(tessera_appfw_update_publish STATIC
    publish.cpp
    verify.cpp)
target_include_directories(tessera_appfw_update_publish PUBLIC
    ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_appfw_update_publish PUBLIC cxx_std_23)
target_link_libraries(tessera_appfw_update_publish
    PUBLIC tessera_appfw_update
    PRIVATE tessera_monocypher)
