# SPDX-License-Identifier: MIT
#
# The CMake application helpers of cmake/TesseraApp.cmake: the developer classes a build scaffolds
# (gap V-23), the attached stylesheets (#1942) and the staged copy of the bundled package (gap V-43).

add_test(NAME codegen_app_developer_sources
    COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:tessera_codegen_cli>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/app_developer_sources-work
            -DSOURCE_ROOT=${PROJECT_SOURCE_DIR}
            -DGENERATOR=${CMAKE_GENERATOR}
            -DCXX_COMPILER=${CMAKE_CXX_COMPILER}
            -P ${PROJECT_SOURCE_DIR}/tests/cmake/app_helpers/developer_sources.cmake)

add_test(NAME codegen_app_stylesheets
    COMMAND ${CMAKE_COMMAND}
            -DCLI=$<TARGET_FILE:tessera_codegen_cli>
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/app_stylesheets-work
            -DSOURCE_ROOT=${PROJECT_SOURCE_DIR}
            -DGENERATOR=${CMAKE_GENERATOR}
            -DCXX_COMPILER=${CMAKE_CXX_COMPILER}
            -P ${PROJECT_SOURCE_DIR}/tests/cmake/app_helpers/stylesheets.cmake)

add_test(NAME codegen_app_package_sync
    COMMAND ${CMAKE_COMMAND}
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/app_package_sync-work
            -DSOURCE_ROOT=${PROJECT_SOURCE_DIR}
            -P ${PROJECT_SOURCE_DIR}/tests/cmake/app_helpers/package_sync.cmake)
