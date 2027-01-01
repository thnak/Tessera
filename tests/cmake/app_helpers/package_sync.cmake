# SPDX-License-Identifier: MIT
#
# tessera_sync_package (gap V-43): untouched files follow the bundle, edited and deleted ones are
# the user's, and no run destroys an edit.
#
# Inputs: WORK_DIR, SOURCE_ROOT.

if (NOT DEFINED WORK_DIR OR NOT DEFINED SOURCE_ROOT)
    message(FATAL_ERROR "package_sync.cmake needs WORK_DIR, SOURCE_ROOT")
endif ()

set(_bundle "${WORK_DIR}/bundle/tessera-ui")
set(_app "${WORK_DIR}/app/packages/tessera-ui")
set(_record "${_app}.stage")
file(REMOVE_RECURSE "${WORK_DIR}")
file(WRITE "${_bundle}/Same.tsx" "same 1\n")
file(WRITE "${_bundle}/Edited.tsx" "edited 1\n")
file(WRITE "${_bundle}/Quiet.tsx" "quiet 1\n")
file(WRITE "${_bundle}/Deleted.tsx" "deleted 1\n")
file(WRITE "${_bundle}/Gone.tsx" "gone 1\n")
file(WRITE "${_bundle}/GoneEdited.tsx" "gone edited 1\n")
file(WRITE "${_bundle}/icons/a.svg" "<svg/>\n")

file(WRITE "${WORK_DIR}/sync.cmake"
    "include(\"${SOURCE_ROOT}/cmake/TesseraPackages.cmake\")\n"
    "tessera_sync_package(\"${_bundle}\" \"${_app}\" \"${_record}\")\n")

function (sync out)
    execute_process(COMMAND "${CMAKE_COMMAND}" -P "${WORK_DIR}/sync.cmake"
        RESULT_VARIABLE _result OUTPUT_VARIABLE _stdout ERROR_VARIABLE _stderr)
    if (NOT _result EQUAL 0)
        message(FATAL_ERROR "sync failed:\n${_stdout}\n${_stderr}")
    endif ()
    set(${out} "${_stdout}\n${_stderr}" PARENT_SCOPE)
endfunction ()

function (expect file text)
    if (NOT EXISTS "${_app}/${file}")
        message(FATAL_ERROR "${file} is missing")
    endif ()
    file(READ "${_app}/${file}" _text)
    string(REPLACE "\r\n" "\n" _text "${_text}")
    if (NOT _text STREQUAL "${text}\n")
        message(FATAL_ERROR "${file}: expected '${text}', found '${_text}'")
    endif ()
endfunction ()

sync(_log)
expect(Same.tsx "same 1")
expect(icons/a.svg "<svg/>")

# The user edits two files and deletes one; a git checkout turns another into CRLF.
file(WRITE "${_app}/Edited.tsx" "mine\n")
file(WRITE "${_app}/Quiet.tsx" "my quiet\n")
file(WRITE "${_app}/GoneEdited.tsx" "my gone\n")
file(WRITE "${_app}/Mine.tsx" "my own file\n")
file(REMOVE "${_app}/Deleted.tsx")
file(CONFIGURE OUTPUT "${_app}/Same.tsx" CONTENT "same 1\n" NEWLINE_STYLE CRLF)

# Tessera is updated.
file(WRITE "${_bundle}/Same.tsx" "same 2\n")
file(WRITE "${_bundle}/Edited.tsx" "edited 2\n")
file(WRITE "${_bundle}/Deleted.tsx" "deleted 2\n")
file(WRITE "${_bundle}/New.tsx" "new 2\n")
file(REMOVE "${_bundle}/Gone.tsx" "${_bundle}/GoneEdited.tsx")

foreach (_run IN ITEMS first second)
    sync(_log)
    expect(Same.tsx "same 2")
    expect(New.tsx "new 2")
    expect(Edited.tsx "mine")
    expect(Quiet.tsx "my quiet")
    expect(Mine.tsx "my own file")
    expect(GoneEdited.tsx "my gone")
    if (EXISTS "${_app}/Gone.tsx" OR EXISTS "${_app}/Deleted.tsx")
        message(FATAL_ERROR "${_run}: a removed or deleted file is present")
    endif ()
    if (NOT _log MATCHES "Edited\\.tsx")
        message(FATAL_ERROR "${_run}: the kept edit is not reported:\n${_log}")
    endif ()
endforeach ()

# Deleting a file and its record line takes the bundled version back.
file(REMOVE "${_app}/Edited.tsx")
file(STRINGS "${_record}" _lines)
list(FILTER _lines EXCLUDE REGEX " Edited\\.tsx$")
list(JOIN _lines "\n" _text)
file(WRITE "${_record}" "${_text}\n")
sync(_log)
expect(Edited.tsx "edited 2")

# A copy made before the record existed: nothing that differs is touched.
file(REMOVE "${_record}")
file(WRITE "${_app}/Same.tsx" "same 1\n")
sync(_log)
expect(Same.tsx "same 1")
expect(Quiet.tsx "my quiet")
if (NOT _log MATCHES "no record")
    message(FATAL_ERROR "a copy without a record is not reported:\n${_log}")
endif ()

# Deleting the whole directory takes the bundle afresh.
file(REMOVE_RECURSE "${_app}")
sync(_log)
expect(Same.tsx "same 2")
expect(Deleted.tsx "deleted 2")

# A file renamed only in case stays on disk under its new name, also where names ignore case.
file(RENAME "${_bundle}/Same.tsx" "${_bundle}/SAME.tsx")
sync(_log)
sync(_log)
expect(SAME.tsx "same 2")
file(RENAME "${_bundle}/SAME.tsx" "${_bundle}/Same.tsx")
