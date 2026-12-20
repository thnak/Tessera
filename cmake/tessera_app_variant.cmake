# SPDX-License-Identifier: MIT
#
# Merges the used-hook report of `tessera_codegen --used-hooks` into an app's variant manifest
# (issue #1559, docs/specs/platform-caps-v1.md section 9); `tessera_add_app` runs this after codegen.
#
#   cmake -DENGINE_MANIFEST=<engine tessera-variant.json>
#         -DHOOKS_FILE=<one hook name per line>
#         -DOUTPUT=<app tessera-variant.json>
#         -P tessera_app_variant.cmake
#
# The engine manifest is the configure-time fact template (schema, version, os, arch, backends, isa,
# features). The output preserves it verbatim and adds `"hooks"`: the sorted, unique hook names the
# app's compiled sources call. A valid app manifest is still `tessera.variant/1`; `hooks` is an
# additive optional field.

foreach (_required ENGINE_MANIFEST HOOKS_FILE OUTPUT)
    if (NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "tessera_app_variant: -D${_required}=<path> is required")
    endif ()
endforeach ()

if (NOT EXISTS "${ENGINE_MANIFEST}")
    message(FATAL_ERROR "tessera_app_variant: engine manifest not found: ${ENGINE_MANIFEST}")
endif ()
if (NOT EXISTS "${HOOKS_FILE}")
    message(FATAL_ERROR "tessera_app_variant: hook report not found: ${HOOKS_FILE}")
endif ()

file(READ "${ENGINE_MANIFEST}" _manifest)
string(JSON _schema ERROR_VARIABLE _schema_error GET "${_manifest}" schema)
if (_schema_error OR NOT _schema STREQUAL "tessera.variant/1")
    message(FATAL_ERROR "tessera_app_variant: unexpected schema '${_schema}'")
endif ()
string(JSON _existing ERROR_VARIABLE _existing_error TYPE "${_manifest}" hooks)
if (NOT _existing_error)
    message(FATAL_ERROR "tessera_app_variant: the engine manifest already has a hooks member")
endif ()

file(STRINGS "${HOOKS_FILE}" _lines)
set(_hooks "")
foreach (_line IN LISTS _lines)
    string(STRIP "${_line}" _hook)
    if (_hook STREQUAL "")
        continue()
    endif ()
    if (NOT _hook MATCHES "^use[A-Z][A-Za-z0-9_]*$")
        message(FATAL_ERROR "tessera_app_variant: invalid hook name '${_hook}'")
    endif ()
    list(APPEND _hooks "${_hook}")
endforeach ()
list(SORT _hooks)
list(REMOVE_DUPLICATES _hooks)

set(_array "")
foreach (_hook IN LISTS _hooks)
    if (_array STREQUAL "")
        set(_array "\"${_hook}\"")
    else ()
        string(APPEND _array ", \"${_hook}\"")
    endif ()
endforeach ()

string(REGEX MATCH "\\}[ \t\r\n]*$" _tail "${_manifest}")
if (_tail STREQUAL "")
    message(FATAL_ERROR "tessera_app_variant: the engine manifest has no closing brace")
endif ()
string(LENGTH "${_manifest}" _length)
string(LENGTH "${_tail}" _tail_length)
math(EXPR _body_length "${_length} - ${_tail_length}")
string(SUBSTRING "${_manifest}" 0 ${_body_length} _body)
string(REGEX REPLACE "[ \t\r\n]+$" "" _body "${_body}")
if (_body STREQUAL "")
    message(FATAL_ERROR "tessera_app_variant: the engine manifest is empty")
endif ()

get_filename_component(_output_dir "${OUTPUT}" DIRECTORY)
if (NOT _output_dir STREQUAL "")
    file(MAKE_DIRECTORY "${_output_dir}")
endif ()
file(WRITE "${OUTPUT}" "${_body},\n  \"hooks\": [${_array}]\n}\n")

file(READ "${OUTPUT}" _written)
string(JSON _written_hooks ERROR_VARIABLE _written_error GET "${_written}" hooks)
if (_written_error)
    message(FATAL_ERROR "tessera_app_variant: wrote a manifest that does not parse: ${_written_error}")
endif ()
