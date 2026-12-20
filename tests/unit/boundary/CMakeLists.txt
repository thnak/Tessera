# SPDX-License-Identifier: MIT

# Tests for `tessera_boundary`; the slice registers its own executables and ctest names here so
# parallel slices never edit `tests/unit/CMakeLists.txt` at the same time. Every ctest name starts
# with `boundary` so the lane can run `ctest -R boundary`.

tessera_add_test_executable(boundary_model_tests TEST boundary_model
    SOURCES boundary_model_tests.cpp
    LIBS tessera_boundary)

tessera_add_test_executable(boundary_retry_tests TEST boundary_retry
    SOURCES boundary_retry_tests.cpp
    LIBS tessera_boundary)

tessera_add_test_executable(boundary_nested_tests TEST boundary_nested
    SOURCES boundary_nested_tests.cpp
    LIBS tessera_boundary)

tessera_add_test_executable(boundary_guard_tests TEST boundary_guard
    SOURCES boundary_guard_tests.cpp
    LIBS tessera_boundary)

tessera_add_test_executable(boundary_cancellation_tests TEST boundary_cancellation
    SOURCES boundary_cancellation_tests.cpp
    LIBS tessera_boundary)

# Issue #1524: an uncaught `AsyncEffectHost` failure routed to the owning boundary. Links the app
# framework too, because the test installs the route on the host's real failure sink.
tessera_add_test_executable(boundary_async_effect_route_tests TEST boundary_async_effect_route
    SOURCES async_effect_route_tests.cpp
    LIBS tessera_boundary tessera_appfw_core)
