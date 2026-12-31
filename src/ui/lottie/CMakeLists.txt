# SPDX-License-Identifier: MIT
#
# The `<Lottie>` element (ADR-154, docs/specs/components/Lottie.md): the playback state and the
# `LottieBinding` a generated component owns. Static, so an application links it, the decoder and
# ThorVG's Lottie loader only when its generated code names them.
add_library(tessera_lottie STATIC
    lottie_binding.cpp
    lottie_content.cpp
    lottie_job.cpp
    lottie_playback.cpp
    lottie_raster.cpp
    lottie_tick.cpp)
target_include_directories(tessera_lottie PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_lottie PUBLIC cxx_std_23)
target_link_libraries(tessera_lottie
    PUBLIC tessera_behavior tessera_paint tessera_scene tessera_runtime
    PRIVATE tessera_lottie_decoder)
