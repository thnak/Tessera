# SPDX-License-Identifier: MIT
# The updater (issue #1862): fake file system, fake transport, no network.

foreach (suite engine config crash publish client native)
    tessera_add_test_executable(update_${suite}_tests TEST update_${suite}
        SOURCES update_${suite}_tests.cpp
        LIBS tessera_appfw_update_publish)
endforeach ()

tessera_add_test_executable(update_plan_tests TEST update_plan
    SOURCES update_plan_tests.cpp
    LIBS tessera_appfw_update_publish
    DEFS
        TESSERA_CHANNELS_FILE="${PROJECT_SOURCE_DIR}/release/channels.json"
        TESSERA_PLAN_VECTORS="${CMAKE_CURRENT_SOURCE_DIR}/plan_vectors.json")
