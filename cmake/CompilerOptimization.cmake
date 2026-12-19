# SPDX-License-Identifier: MIT

# The compiler-time libraries (analyzer, rules, IR, lowering, codegen, CSS modules, formatting) trade
# one optimisation step for build time: at -O2 their units measured 19% less time than at the
# project's -O3 in the from-source framework build, and the compiler's own runtime on the sample
# corpus did not move outside noise (docs/design/build-time-analysis.md). The runtime targets that
# happen to live under `src/compiler` (Stage, the preview/canvas surface, the diagnostics overlay)
# keep the project flags; so does every generated application, which the SDK builds.
option(TESSERA_FAST_COMPILER_BUILD
       "Build the compiler-time libraries at -O2 in optimised builds" ON)

# Every target below `dir`, depth first.
function(_tessera_compiler_collect_targets dir out_var)
    get_property(_targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
    get_property(_subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    foreach (_sub IN LISTS _subdirs)
        _tessera_compiler_collect_targets("${_sub}" _sub_targets)
        list(APPEND _targets ${_sub_targets})
    endforeach()
    set(${out_var} "${_targets}" PARENT_SCOPE)
endfunction()

# Called after the compiler subdirectories are added. A target already carrying -O3 from
# CMAKE_CXX_FLAGS_RELEASE sees -O2 appended, and the last optimisation switch wins on GCC and Clang.
function(tessera_optimize_compiler_libraries)
    if (NOT TESSERA_FAST_COMPILER_BUILD OR MSVC)
        # MSVC already builds Release at /O2.
        return()
    endif()
    set(_dirs
        analyzer analysis ir eval ids services rules lowering codegen css_module format)
    foreach (_name IN LISTS _dirs)
        set(_dir "${CMAKE_CURRENT_SOURCE_DIR}/src/compiler/${_name}")
        _tessera_compiler_collect_targets("${_dir}" _targets)
        foreach (_target IN LISTS _targets)
            # Runtime and measurement targets under the same tree, and the small in-tree tests.
            if (_target MATCHES "^tessera_(stage_|scene_|canvas_|wasm_|tsx_|preview|diagnostics)"
                OR _target MATCHES "_tests$")
                continue()
            endif()
            get_target_property(_type ${_target} TYPE)
            if (NOT _type MATCHES "^(STATIC_LIBRARY|SHARED_LIBRARY|OBJECT_LIBRARY|EXECUTABLE)$")
                continue()
            endif()
            target_compile_options(${_target} PRIVATE
                $<$<CONFIG:Release,RelWithDebInfo>:-O2>)
        endforeach()
    endforeach()
endfunction()
