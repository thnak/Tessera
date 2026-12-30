# SPDX-License-Identifier: MIT
#
# tessera_dev (docs/guides/dev-tool.md): the long-running interpreted session and its one-shot
# screenshot. Included by src/compiler/codegen/CMakeLists.txt beside `tessera_preview`, whose
# pieces it shares. The session is a library so the unit test drives it without a process.
add_library(tessera_dev_core STATIC
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/builtins.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/builtins_array.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/builtins_string.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/check.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/interpreter.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/interpreter_operators.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/interpreter_statements.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/mocks.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/mocks_call.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/mocks_json.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/mocks_secrets.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/module.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/mock/value.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_cli.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_commands.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_host.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_protocol.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_reload.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_reloader.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_router.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_services.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_session.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_session_app.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_session_paint.cpp
    ${PROJECT_SOURCE_DIR}/tools/dev/dev_state.cpp)
target_include_directories(tessera_dev_core PUBLIC
    ${PROJECT_SOURCE_DIR}/tools/dev
    ${PROJECT_SOURCE_DIR}/tools/dev/include
    ${PROJECT_SOURCE_DIR}/tools/codegen)
target_link_libraries(tessera_dev_core PUBLIC
    tessera_codegen_project
    tessera_codegen_diagnose
    tessera_preview_run
    tessera_scene_frame_paint
    tessera_canvas_session
    tessera_scene_preview
    tessera_wasm_canvas_support
    tessera_appfw_navigation
    tessera_appfw_storage
    tessera_hal_filesystem
    tessera_harness
    tessera_harness_image
    tessera_runtime
    tessera_rhi_null)

target_link_libraries(tessera_dev_core PUBLIC tessera_lowering)
# The mock services (tools/dev/mock): the script front end, the interpreter's value checks, the
# manifest a mock binds to and the digest a trace names its files by.
target_link_libraries(tessera_dev_core PUBLIC
    tessera_jsx_frontend
    tessera_ir_eval
    tessera_services_manifest
    tessera_automation)
# `--window` needs the app window host, which not every platform and backend builds.
if (TARGET tessera_app_window)
    target_sources(tessera_dev_core PRIVATE ${PROJECT_SOURCE_DIR}/tools/dev/dev_window.cpp)
    target_link_libraries(tessera_dev_core PRIVATE tessera_app_window)
else ()
    target_sources(tessera_dev_core PRIVATE ${PROJECT_SOURCE_DIR}/tools/dev/dev_window_stub.cpp)
endif ()
target_compile_definitions(tessera_dev_core PRIVATE
    TESSERA_DEV_DEFAULT_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")

add_executable(tessera_dev_cli ${PROJECT_SOURCE_DIR}/tools/dev/dev_main.cpp)
target_link_libraries(tessera_dev_cli PRIVATE tessera_dev_core)
set_target_properties(tessera_dev_cli PROPERTIES OUTPUT_NAME tessera_dev)

# The generator of an app's service bridge (cmake/TesseraDevApp.cmake). The text writer is a
# library so the unit test drives it.
add_library(tessera_dev_bridge_gen STATIC ${PROJECT_SOURCE_DIR}/tools/dev/bridge_gen.cpp)
target_include_directories(tessera_dev_bridge_gen PUBLIC ${PROJECT_SOURCE_DIR}/tools/dev)
target_link_libraries(tessera_dev_bridge_gen PUBLIC tessera_ir tessera_services_types)
add_executable(tessera_dev_bridge ${PROJECT_SOURCE_DIR}/tools/dev/bridge_gen_main.cpp)
target_link_libraries(tessera_dev_bridge PRIVATE
    tessera_dev_bridge_gen
    tessera_codegen_project
    tessera_scene_preview
    tessera_services_manifest
    tessera_lowering)
