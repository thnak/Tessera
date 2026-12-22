# SPDX-License-Identifier: MIT

# media-player: one `<Video>` that plays a file or an https URL (issue #1303). The generated base
# `Player.g.hpp` and the icons of the controls are written into the build directory from Player.tsx
# by the CLI at build time (host only, like samples/view-transition). It builds everywhere; only
# Windows has a platform provider so far.
set(_media_sample_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_command(
    OUTPUT ${_media_sample_gen}/Player.g.hpp ${_media_sample_gen}/media_sample_vector_assets.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_media_sample_gen}
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
            --out ${_media_sample_gen} --namespace media_sample
            ${CMAKE_CURRENT_SOURCE_DIR}/Player.tsx
    DEPENDS tessera_codegen_cli ${CMAKE_CURRENT_SOURCE_DIR}/Player.tsx
            ${CMAKE_CURRENT_SOURCE_DIR}/player.css
    COMMENT "Generating the media-player sample base"
    VERBATIM)

add_executable(media_player_demo
    main.cpp
    demo.cpp
    demo.hpp
    network_media.hpp
    scripted_run.cpp
    Player.hpp
    ${_media_sample_gen}/Player.g.hpp
    ${_media_sample_gen}/media_sample_vector_assets.hpp)
tessera_allow_allocator_override(media_player_demo)

# The CLI scaffolds a Player.hpp beside the generated base; the sample's own one comes first.
target_include_directories(media_player_demo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${_media_sample_gen})
target_link_libraries(media_player_demo PRIVATE
    tessera_app_window
    tessera_appfw_media
    tessera_media_platform
    tessera_media_view
    tessera_scene
    tessera_animation
    tessera_stb)
target_compile_definitions(media_player_demo PRIVATE
    TESSERA_SAMPLE_ROOT="${PROJECT_SOURCE_DIR}"
    TESSERA_SAMPLE_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
target_compile_features(media_player_demo PRIVATE cxx_std_23)
