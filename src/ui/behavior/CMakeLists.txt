# SPDX-License-Identifier: MIT

add_library(tessera_behavior STATIC
    announce.cpp
    clipboard_copy.cpp
    clipboard_read.cpp
    deferred_value.cpp
    document_title.cpp
    draggable.cpp
    drop_target.cpp
    file_dialog.cpp
    element_size.cpp
    focus_trap.cpp
    hotkeys.cpp
    instance.cpp
    instance_named.cpp
    intersection.cpp
    menu_aim_arbiter.cpp
    menu_aim_geometry.cpp
    menu_aim.cpp
    interactive_role.cpp
    overflow.cpp
    press_feedback.cpp
    registry.cpp
    roving_focus.cpp
    scroll_lock.cpp
    transition.cpp
    window_event.cpp)

target_include_directories(tessera_behavior PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_behavior PUBLIC tessera_scene tessera_layout tessera_accessibility)

target_compile_features(tessera_behavior PUBLIC cxx_std_23)

# The behavior seam (ADR-064 item 7, spike #658). Registered here rather than in the shared
# tests/unit registry, so a lane adding tests never edits a file another lane is working in.
if (TESSERA_BUILD_TESTS)
    enable_testing()

    add_executable(behavior_registry_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/behavior_registry_tests.cpp)
    target_link_libraries(behavior_registry_tests PRIVATE tessera_behavior)
    add_test(NAME behavior_registry COMMAND behavior_registry_tests)


    add_executable(menu_aim_geometry_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/menu_aim_geometry_tests.cpp)
    target_link_libraries(menu_aim_geometry_tests PRIVATE tessera_behavior)
    add_test(NAME menu_aim_geometry COMMAND menu_aim_geometry_tests)

    add_executable(menu_aim_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/menu_aim_tests.cpp)
    target_link_libraries(menu_aim_tests PRIVATE tessera_behavior tessera_runtime)
    add_test(NAME menu_aim COMMAND menu_aim_tests)

    add_executable(press_feedback_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/press_feedback_tests.cpp)
    target_link_libraries(press_feedback_tests PRIVATE tessera_behavior)
    add_test(NAME press_feedback COMMAND press_feedback_tests)

    add_executable(focus_trap_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/focus_trap_tests.cpp)
    target_link_libraries(focus_trap_tests PRIVATE tessera_behavior)
    add_test(NAME focus_trap COMMAND focus_trap_tests)

    add_executable(roving_focus_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/roving_focus_tests.cpp)
    target_link_libraries(roving_focus_tests PRIVATE tessera_behavior)
    add_test(NAME roving_focus COMMAND roving_focus_tests)

    add_executable(scroll_lock_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scroll_lock_tests.cpp)
    target_link_libraries(scroll_lock_tests PRIVATE tessera_behavior)
    add_test(NAME scroll_lock COMMAND scroll_lock_tests)

    add_executable(hotkeys_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/hotkeys_tests.cpp)
    target_link_libraries(hotkeys_tests PRIVATE tessera_behavior)
    add_test(NAME hotkeys COMMAND hotkeys_tests)

    add_executable(clipboard_copy_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/clipboard_copy_tests.cpp)
    target_link_libraries(clipboard_copy_tests PRIVATE tessera_behavior tessera_hal_clipboard)
    add_test(NAME clipboard_copy COMMAND clipboard_copy_tests)

    add_executable(document_title_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/document_title_tests.cpp)
    target_link_libraries(document_title_tests PRIVATE tessera_behavior)
    add_test(NAME document_title COMMAND document_title_tests)

    add_executable(window_event_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/window_event_tests.cpp)
    target_link_libraries(window_event_tests PRIVATE tessera_behavior)
    add_test(NAME window_event COMMAND window_event_tests)

    add_executable(element_size_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/element_size_tests.cpp)
    target_link_libraries(element_size_tests PRIVATE tessera_behavior tessera_layout)
    add_test(NAME element_size COMMAND element_size_tests)

    add_executable(intersection_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/intersection_tests.cpp)
    target_link_libraries(intersection_tests PRIVATE tessera_behavior tessera_layout)
    add_test(NAME intersection COMMAND intersection_tests)

    add_executable(clipboard_read_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/clipboard_read_tests.cpp)
    target_link_libraries(clipboard_read_tests PRIVATE tessera_behavior tessera_hal_clipboard)
    add_test(NAME clipboard_read COMMAND clipboard_read_tests)

    add_executable(overflow_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/overflow_tests.cpp)
    target_link_libraries(overflow_tests PRIVATE tessera_behavior tessera_layout)
    add_test(NAME overflow COMMAND overflow_tests)

    add_executable(interactive_role_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/interactive_role_tests.cpp)
    target_link_libraries(interactive_role_tests PRIVATE tessera_behavior)
    add_test(NAME interactive_role COMMAND interactive_role_tests)

    add_executable(announce_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/announce_tests.cpp)
    target_link_libraries(announce_tests PRIVATE tessera_behavior tessera_accessibility)
    add_test(NAME announce COMMAND announce_tests)

    add_executable(pending_behavior_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/pending_behavior_tests.cpp)
    target_link_libraries(pending_behavior_tests PRIVATE tessera_behavior)
    add_test(NAME pending_behavior COMMAND pending_behavior_tests)

    add_executable(behavior_allocation_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/behavior_allocation_tests.cpp)
    target_link_libraries(behavior_allocation_tests PRIVATE tessera_behavior)

    # Replaces the global operator new/delete to count allocations; see the helper's comment.
    tessera_allow_allocator_override(behavior_allocation_tests)

    add_test(NAME behavior_allocation COMMAND behavior_allocation_tests)

    add_executable(behavior_instance_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/behavior_instance_tests.cpp)
    target_link_libraries(behavior_instance_tests PRIVATE tessera_behavior)
    add_test(NAME behavior_instance COMMAND behavior_instance_tests)
endif()
