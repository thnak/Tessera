# SPDX-License-Identifier: MIT
#
# The audio output seam (issue #1303). The interface is header-only; this target carries the
# deterministic device. A platform backend adds its sources here (WASAPI from
# src/platform/windows, issue #1303) behind a `create_audio_output()` factory.
add_library(tessera_hal_audio STATIC
    manual_audio_output.cpp)

target_include_directories(tessera_hal_audio PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_hal_audio PUBLIC cxx_std_23)
