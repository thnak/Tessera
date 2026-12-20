# SPDX-License-Identifier: MIT

add_library(tessera_runtime STATIC
    adaptive_quality.cpp
    # Async primitives, split by responsibility (issue #845): cancellation sources and their
    # shared state, the completion queue with its continuation lane (#843), and the deterministic
    # manual executor tests drive.
    cancellation.cpp
    completion_queue.cpp
    # Task combinators (issue #844): the aggregate error type and the exception_ptr inspection,
    # both shared by the when_all/when_any awaiters.
    combinators.cpp
    manual_executor.cpp
    clock.cpp
    config.cpp
    config_keys.cpp
    config_json.cpp
    data_store.cpp
    data_store_core.cpp
    device_recovery.cpp
    diagnostics.cpp
    fixed_step.cpp
    frame_pacer.cpp
    frame_scheduler.cpp
    # When to give freed heap pages back to the OS (a policy with a backoff, not a reflex).
    heap_trim.cpp
    # Prefetch hot asset ranges on a worker when a window is re-activated (#1859, ADR-147): the
    # platform hint (madvise/PrefetchVirtualMemory) and the bounded single-flight caller.
    page_prefetch.cpp
    reactivation_prefetch.cpp
    io_executor.cpp
    # ADR-050 AF7 (issue #179): the I/O executor seam the storage module is handed, plus its
    # deterministic manual driver. Layer 0 owns the seam; layer 1 owns the module that uses it.
    manual_io_executor.cpp
    present_cap.cpp
    runtime_loop.cpp
    task.cpp
    timer_queue.cpp
    window_config.cpp
    worker_executor.cpp
    worker_io_executor.cpp
    system_clock.cpp)

target_include_directories(tessera_runtime PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_runtime PUBLIC cxx_std_23)

find_package(Threads REQUIRED)

target_link_libraries(tessera_runtime
    PUBLIC Threads::Threads tessera_hal_window
    PRIVATE tessera_hal_timer tessera_hal_io_priority tessera_diagnostics)

# Glass runtime-config keys (issue #244): parsing, defaults and validation.
if (TESSERA_BUILD_TESTS)
    enable_testing()

    add_executable(glass_config_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/glass_config_tests.cpp)
    target_link_libraries(glass_config_tests PRIVATE tessera_runtime)
    add_test(NAME glass_config COMMAND glass_config_tests)

    # The timer wake source (AF2, issue #174; ADR-050 section 5 item 2). Layer 0 only: the ordering
    # of equal deadlines and the "a far timer parks with zero presents" proof, driven by
    # `ManualClock` with no wall clock, sleep or thread.
    add_executable(frame_scheduler_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/frame_scheduler_tests.cpp)
    target_link_libraries(frame_scheduler_tests PRIVATE tessera_runtime)
    add_test(NAME frame_scheduler COMMAND frame_scheduler_tests)

    add_executable(runtime_timer_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/runtime_timer_main.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/runtime_timer_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/runtime_timer_park_tests.cpp)
    target_link_libraries(runtime_timer_tests PRIVATE tessera_runtime)
    add_test(NAME runtime_timer COMMAND runtime_timer_tests)

    # Issue #1859 / ADR-147 decisions 3 and 5: per-lane pending/oldest-age/congestion under a
    # ManualClock, back-pressure a continuous writer can observe, completion-drop reporting into
    # the diagnostics registry, and the injected OS priority-hint seam (no OS call in the test).
    add_executable(io_health_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/io_health_tests.cpp)
    target_link_libraries(io_health_tests PRIVATE tessera_runtime tessera_diagnostics)
    add_test(NAME io_health COMMAND io_health_tests)
endif()
