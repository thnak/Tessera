# SPDX-License-Identifier: MIT

# Tier 1 accessibility (issue #1816, docs/specs/accessibility-v1.md section 9): a real AT-SPI2
# client reads the real provider of click_demo over a private accessibility bus on X11. Needs
# at-spi2-core, dbus and a DISPLAY (CI: Xvfb); without a DISPLAY the tests skip, and the Linux
# lane's release-suite gate turns a skip or a missing registration into a failure.

find_package(X11 QUIET)
find_program(TESSERA_DBUS_RUN_SESSION dbus-run-session)
# The service at-spi2-core installs; the session bus activates it, so it is never on PATH.
find_program(TESSERA_ATSPI_BUS_LAUNCHER at-spi-bus-launcher
    PATHS /usr/libexec /usr/lib/at-spi2-core /usr/lib/at-spi2)
if (NOT X11_FOUND OR NOT TESSERA_DBUS_RUN_SESSION OR NOT TESSERA_ATSPI_BUS_LAUNCHER)
    message(STATUS "AT-SPI bus tests disabled: need libX11, dbus-run-session and at-spi2-core")
    return()
endif()

add_executable(atspi_click_demo_tests
    atspi_app.cpp
    atspi_click_demo_tests.cpp
    atspi_client.cpp
    atspi_scenario.cpp)
target_link_libraries(atspi_click_demo_tests PRIVATE tessera_dbus X11::X11)
target_compile_features(atspi_click_demo_tests PRIVATE cxx_std_23)
add_dependencies(atspi_click_demo_tests click_demo)

set(_atspi_command
    ${TESSERA_DBUS_RUN_SESSION} --
    $<TARGET_FILE:atspi_click_demo_tests>
    $<TARGET_FILE:click_demo>
    ${PROJECT_SOURCE_DIR}/tests/a11y/scenarios/click_demo.scenario)
add_test(NAME atspi_click_demo COMMAND ${_atspi_command})
add_test(NAME atspi_click_demo_unnamed_button COMMAND ${_atspi_command} --unnamed-button)
add_test(NAME atspi_click_demo_no_bus COMMAND ${_atspi_command} --no-bus)
# One X display, one window title: one at a time.
set_tests_properties(
    atspi_click_demo atspi_click_demo_unnamed_button atspi_click_demo_no_bus
    PROPERTIES SKIP_RETURN_CODE 77 RESOURCE_LOCK atspi_display TIMEOUT 240)
