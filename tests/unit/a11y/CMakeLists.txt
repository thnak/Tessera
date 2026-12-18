# SPDX-License-Identifier: MIT

# AT-SPI2 D-Bus wire client tests; the slice registers its own executables and ctest names here so
# no two slices edit `tests/unit/CMakeLists.txt` at the same time. Every ctest name starts with
# `a11y` so the lane can run `ctest -R a11y`, and no test needs a real bus daemon or a socket.

tessera_add_test_executable(a11y_dbus_address_tests TEST a11y_dbus_address
    SOURCES a11y_dbus_address_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_dbus_transport_tests TEST a11y_dbus_transport
    SOURCES a11y_dbus_transport_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_dbus_wire_tests TEST a11y_dbus_wire
    SOURCES a11y_dbus_wire_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_dbus_wire_bounds_tests TEST a11y_dbus_wire_bounds
    SOURCES a11y_dbus_wire_bounds_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_dbus_auth_tests TEST a11y_dbus_auth
    SOURCES a11y_dbus_auth_tests.cpp
    LIBS tessera_accessibility)

# The shared reply-provenance rule and request budget (issue #1485). Links `tessera_dbus` directly
# because the helpers are named by every D-Bus client, not by the accessibility layer alone.
tessera_add_test_executable(a11y_dbus_reply_tests TEST a11y_dbus_reply
    SOURCES a11y_dbus_reply_tests.cpp
    LIBS tessera_dbus)

tessera_add_test_executable(a11y_atspi_mapping_tests TEST a11y_atspi_mapping
    SOURCES a11y_atspi_mapping_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_atspi_events_tests TEST a11y_atspi_events
    SOURCES a11y_atspi_events_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_atspi_bridge_tests TEST a11y_atspi_bridge
    SOURCES a11y_atspi_bridge_tests.cpp
    LIBS tessera_accessibility)

# AT-SPI2 Text offsets are Unicode code points (slice T3a): mixed-width, combining-mark and
# empty-text dispatch plus the converter floor rule. The direct converter checks include the
# accessibility layer's internal header, so this target also names that private include directory
# (the same one the library itself uses for the text layer's internal header).
add_executable(a11y_atspi_text_offsets_tests
    a11y_atspi_text_offsets_tests.cpp)

target_link_libraries(a11y_atspi_text_offsets_tests PRIVATE tessera_accessibility)
target_include_directories(a11y_atspi_text_offsets_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/accessibility)

add_test(NAME a11y_atspi_text_offsets COMMAND a11y_atspi_text_offsets_tests)

# The snapshot's per-node caret/selection payload (issue #1326 tail T3b): code-point conversions,
# per-node selection counts, and the queued byte-offset SetCaretOffset/SetSelection requests.
tessera_add_test_executable(a11y_atspi_selection_tests TEST a11y_atspi_selection
    SOURCES a11y_atspi_selection_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_atspi_demand_tests TEST a11y_atspi_demand
    SOURCES a11y_atspi_demand_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_atspi_bridge_events_tests TEST a11y_atspi_bridge_events
    SOURCES a11y_atspi_bridge_events_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_atspi_table_tests TEST a11y_atspi_table
    SOURCES a11y_atspi_table_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_atspi_properties_tests TEST a11y_atspi_properties
    SOURCES a11y_atspi_properties_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_atspi_session_tests TEST a11y_atspi_session
    SOURCES a11y_atspi_session_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_atspi_session_pump_tests TEST a11y_atspi_session_pump
    SOURCES a11y_atspi_session_pump_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_uia_mapping_tests TEST a11y_uia_mapping
    SOURCES a11y_uia_mapping_tests.cpp
    LIBS tessera_accessibility)

# UIA TextPattern semantics (issue #1326 tail T3a): pattern advertisement, code-point range
# arithmetic, snapshot selection segments, and queued Select caret/range requests. Platform
# neutral; the Windows COM adapter (uia_com_text.cpp) wraps the same functions.
tessera_add_test_executable(a11y_uia_text_tests TEST a11y_uia_text
    SOURCES a11y_uia_text_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_uia_handoff_tests TEST a11y_uia_handoff
    SOURCES a11y_uia_handoff_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_uia_bridge_tests TEST a11y_uia_bridge
    SOURCES a11y_uia_bridge_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_uia_bridge_lifecycle_tests TEST a11y_uia_bridge_lifecycle
    SOURCES a11y_uia_bridge_lifecycle_tests.cpp
    LIBS tessera_accessibility)

tessera_add_test_executable(a11y_uia_provider_tests TEST a11y_uia_provider
    SOURCES a11y_uia_provider_tests.cpp
    LIBS tessera_accessibility)

# Host wiring: the WM_GETOBJECT handshake runs against a fake COM apartment and a fake UIA platform
# seam, so it is deterministic on every platform and needs no desktop session.
tessera_add_test_executable(a11y_uia_host_getobject_tests TEST a11y_uia_host_getobject
    SOURCES a11y_uia_host_getobject_tests.cpp
    LIBS tessera_accessibility)

# Dirty-driven publication and the tick-boundary action drain.
tessera_add_test_executable(a11y_uia_host_tick_tests TEST a11y_uia_host_tick
    SOURCES a11y_uia_host_tick_tests.cpp
    LIBS tessera_accessibility)

# Coalescing/dedup queue and the snapshot diff that derives StructureChanged/PropertyChanged/focus
# events (platform independent).
tessera_add_test_executable(a11y_uia_events_tests TEST a11y_uia_events
    SOURCES a11y_uia_events_tests.cpp
    LIBS tessera_accessibility)

# Host-level event raising: the flush job runs on the bridge thread and a static tick raises
# nothing.
tessera_add_test_executable(a11y_uia_host_events_tests TEST a11y_uia_host_events
    SOURCES a11y_uia_host_events_tests.cpp
    LIBS tessera_accessibility)

# The Windows UI Automation provider is the only platform-specific code in this directory. The
# probe test proves the SDK headers and the uiautomationcore/ole32 link work from the static
# accessibility library; the COM test drives the real provider vtable without a UIA client. Both are
# absent everywhere else, where the same public headers must still compile (that is what
# `a11y_uia_mapping` and `a11y_uia_provider` check on Linux/macOS).
if (WIN32)
    add_executable(a11y_uia_compile_check_tests
        a11y_uia_compile_check_tests.cpp)

    target_link_libraries(a11y_uia_compile_check_tests PRIVATE tessera_accessibility)
    target_include_directories(a11y_uia_compile_check_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/accessibility)

    add_test(NAME a11y_uia_compile_check COMMAND a11y_uia_compile_check_tests)

    # The real Win32 window: WM_GETOBJECT reaches the accessibility handshake and falls back to
    # DefWindowProc when nothing answers.
    add_executable(a11y_uia_window_getobject_tests
        a11y_uia_window_getobject_tests.cpp)

    target_link_libraries(a11y_uia_window_getobject_tests PRIVATE tessera_accessibility
        tessera_hal_window
        tessera_hal_platform)

    add_test(NAME a11y_uia_window_getobject COMMAND a11y_uia_window_getobject_tests)

    add_executable(a11y_uia_com_tests
        a11y_uia_com_tests.cpp)

    target_link_libraries(a11y_uia_com_tests PRIVATE tessera_accessibility)
    target_include_directories(a11y_uia_com_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/accessibility)

    add_test(NAME a11y_uia_com COMMAND a11y_uia_com_tests)

    add_executable(a11y_uia_com_table_tests
        a11y_uia_com_table_tests.cpp)

    target_link_libraries(a11y_uia_com_table_tests PRIVATE tessera_accessibility)
    target_include_directories(a11y_uia_com_table_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/accessibility)

    add_test(NAME a11y_uia_com_table COMMAND a11y_uia_com_table_tests)

    add_executable(a11y_uia_com_nav_tests
        a11y_uia_com_nav_tests.cpp)

    target_link_libraries(a11y_uia_com_nav_tests PRIVATE tessera_accessibility)
    target_include_directories(a11y_uia_com_nav_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/accessibility)

    add_test(NAME a11y_uia_com_nav COMMAND a11y_uia_com_nav_tests)

    # The root's HostRawElementProvider answer: a fake source pins the COM contract (AddRef'd
    # provider, E_FAIL for no/absent/failed handle, S_OK + null for a child).
    add_executable(a11y_uia_com_host_element_tests
        a11y_uia_com_host_element_tests.cpp)

    target_link_libraries(a11y_uia_com_host_element_tests PRIVATE tessera_accessibility)
    target_include_directories(a11y_uia_com_host_element_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/accessibility)

    add_test(NAME a11y_uia_com_host_element COMMAND a11y_uia_com_host_element_tests)

    # The real window + real UIA platform: the host element comes from the window's HWND, is cached,
    # and a missing handle fails cleanly. The client call runs on a helper thread while the window
    # thread pumps, so the test never depends on a screen reader.
    add_executable(a11y_uia_window_host_element_tests
        a11y_uia_window_host_element_tests.cpp)

    target_link_libraries(a11y_uia_window_host_element_tests PRIVATE tessera_accessibility
        tessera_hal_window
        tessera_hal_platform)

    add_test(NAME a11y_uia_window_host_element COMMAND a11y_uia_window_host_element_tests)
endif()

# Host-wiring integration (issues #185/#186, accessibility-v1.md section 12.3): the app's own
# `AccessibilityHost` controller drives the real UIA host (fake apartment + fake platform seams) and
# the real AT-SPI session (loopback transport + synthetic peer). Pure CPU: no window, no screen
# reader, no bus daemon, no socket. Links the app library's private controller header via the
# include directory below, plus the harness fake window.
add_executable(app_accessibility_host_tests
    app_accessibility_host_tests.cpp
    app_accessibility_host_atspi_tests.cpp)

target_link_libraries(app_accessibility_host_tests PRIVATE
    tessera_app
    tessera_harness_testing)

target_include_directories(app_accessibility_host_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/src/app)

add_test(NAME app_accessibility_host COMMAND app_accessibility_host_tests)
