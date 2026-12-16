# SPDX-License-Identifier: MIT

# Tests for `tessera_automation`; the slice registers its own executables and ctest names here so
# parallel slices never edit `tests/unit/CMakeLists.txt` at the same time.

tessera_add_test_executable(automation_sha256_tests TEST automation_sha256
    SOURCES sha256_tests.cpp
    LIBS tessera_automation)

tessera_add_test_executable(automation_hash_id_tests TEST automation_hash_id
    SOURCES id_tests.cpp
    LIBS tessera_automation)

tessera_add_test_executable(automation_snapshot_tests TEST automation_snapshot
    SOURCES snapshot_tests.cpp
    LIBS tessera_automation)

tessera_add_test_executable(automation_snapshot_json_tests TEST automation_snapshot_json
    SOURCES snapshot_json_tests.cpp
    LIBS tessera_automation)
