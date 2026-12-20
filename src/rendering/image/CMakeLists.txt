# SPDX-License-Identifier: MIT

add_library(tessera_image STATIC
    image_decode_cache.cpp
    image_animation.cpp
    image_decoder_registry.cpp
    icc_profile.cpp
    image_metadata.cpp
    orientation.cpp
    image_loader.cpp
    stb_image_decoder.cpp
    image_resize.cpp
    downscale_kernels.cpp
    downscale_kernels_x86.cpp
    jpeg_scaled.cpp
    webp_decode.cpp
    image_texture_cache.cpp)

target_include_directories(tessera_image PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_image PUBLIC cxx_std_23)

# stb_image is vendored and already built as tessera_stb; this makes the dependency production-linked
# (decode of embedded image assets), so its license/notice/SBOM rows are updated with this slice.
target_link_libraries(tessera_image PUBLIC
    tessera_hal_caps
    tessera_runtime
    tessera_rhi
    tessera_stb
    tessera_jpeg
    tessera_webp)

# The opt-in decoded-image disk tier behind `ImageDecodeCache` (ADR-145 decision 2, issue #1860).
# A separate target because it is the adapter between the image module and the app framework's
# `CacheStore`: `tessera_image` itself keeps no upward dependency, and a host that does not opt in
# links none of this.
add_library(tessera_image_disk_tier STATIC
    image_decode_disk_entry.cpp
    image_decode_disk_tier.cpp)
target_include_directories(tessera_image_disk_tier PUBLIC
    ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_image_disk_tier PUBLIC cxx_std_23)
target_link_libraries(tessera_image_disk_tier PUBLIC
    tessera_image
    tessera_appfw_storage)

# Image tests are registered from this subdirectory so the lane does not edit the shared
# tests/unit registry while other lanes are working in it.
if (TESSERA_BUILD_TESTS)
    enable_testing()

    set(TESSERA_IMAGE_FIXTURE_DIR "${PROJECT_SOURCE_DIR}/tests/fixtures/assets")

    add_executable(image_loader_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_loader_tests.cpp)
    target_link_libraries(image_loader_tests PRIVATE tessera_image)
    target_compile_definitions(image_loader_tests PRIVATE
        TESSERA_IMAGE_FIXTURE_DIR="${TESSERA_IMAGE_FIXTURE_DIR}")
    add_test(NAME image_loader COMMAND image_loader_tests)

    add_executable(image_resize_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_resize_tests.cpp)
    target_link_libraries(image_resize_tests PRIVATE tessera_image)
    target_compile_definitions(image_resize_tests PRIVATE
        TESSERA_IMAGE_FIXTURE_DIR="${TESSERA_IMAGE_FIXTURE_DIR}")
    add_test(NAME image_resize COMMAND image_resize_tests)

    add_executable(image_downscale_isa_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_downscale_isa_tests.cpp)
    target_include_directories(image_downscale_isa_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(image_downscale_isa_tests PRIVATE tessera_image)
    add_test(NAME image_downscale_isa COMMAND image_downscale_isa_tests)

    # The option-off proof (ADR-119): the same test against a copy of the dispatcher compiled with
    # every TESSERA_ISA_* tier dropped. It must dispatch to portable and match the reference bytes,
    # so a build configured with the options off cannot rot unnoticed.
    add_library(tessera_image_noisa STATIC
        downscale_kernels.cpp
        downscale_kernels_x86.cpp)
    target_include_directories(tessera_image_noisa PUBLIC
        ${PROJECT_SOURCE_DIR}/include)
    target_compile_features(tessera_image_noisa PUBLIC cxx_std_23)
    target_link_libraries(tessera_image_noisa PUBLIC tessera_hal_caps_noisa)
    add_executable(image_downscale_isa_off_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_downscale_isa_tests.cpp)
    target_include_directories(image_downscale_isa_off_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(image_downscale_isa_off_tests PRIVATE TESSERA_EXPECT_NO_SIMD)
    target_link_libraries(image_downscale_isa_off_tests PRIVATE tessera_image_noisa)
    add_test(NAME image_downscale_isa_off COMMAND image_downscale_isa_off_tests)

    # Dispatch through the capability registry (ADR-119): fake caps steer the kernel choice, the
    # bytes never change, and TESSERA_FORCE_PORTABLE=1 alone selects the portable kernel.
    add_executable(platform_dispatch_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/platform_dispatch_tests.cpp)
    target_include_directories(platform_dispatch_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(platform_dispatch_tests PRIVATE tessera_image)
    add_test(NAME platform_dispatch COMMAND platform_dispatch_tests)
    add_test(NAME platform_dispatch_forced_portable COMMAND platform_dispatch_tests --expect-forced)
    set_tests_properties(platform_dispatch_forced_portable PROPERTIES
        ENVIRONMENT "TESSERA_FORCE_PORTABLE=1")

    add_executable(jpeg_scaled_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/jpeg_scaled_tests.cpp)
    target_include_directories(jpeg_scaled_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(jpeg_scaled_tests PRIVATE tessera_image)
    add_test(NAME jpeg_scaled COMMAND jpeg_scaled_tests)

    add_executable(webp_decode_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/webp_decode_tests.cpp)
    target_link_libraries(webp_decode_tests PRIVATE tessera_image)
    target_compile_definitions(webp_decode_tests PRIVATE
        TESSERA_IMAGE_FIXTURE_DIR="${TESSERA_IMAGE_FIXTURE_DIR}")
    add_test(NAME webp_decode COMMAND webp_decode_tests)

    add_executable(image_metadata_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_metadata_tests.cpp)
    target_include_directories(image_metadata_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(image_metadata_tests PRIVATE tessera_image)
    add_test(NAME image_metadata COMMAND image_metadata_tests)

    add_executable(image_metadata_icc_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_metadata_icc_tests.cpp)
    target_include_directories(image_metadata_icc_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(image_metadata_icc_tests PRIVATE tessera_image)
    add_test(NAME image_metadata_icc COMMAND image_metadata_icc_tests)

    add_executable(image_animation_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_animation_tests.cpp)
    target_link_libraries(image_animation_tests PRIVATE tessera_image)
    target_compile_definitions(image_animation_tests PRIVATE
        TESSERA_IMAGE_FIXTURE_DIR="${TESSERA_IMAGE_FIXTURE_DIR}")
    add_test(NAME image_animation COMMAND image_animation_tests)

    add_executable(image_decoder_registry_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_decoder_registry_tests.cpp)
    target_link_libraries(image_decoder_registry_tests PRIVATE tessera_image)
    add_test(NAME image_decoder_registry COMMAND image_decoder_registry_tests)

    add_executable(image_texture_cache_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_texture_cache_tests.cpp)
    target_include_directories(image_texture_cache_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(image_texture_cache_tests PRIVATE tessera_image)
    add_test(NAME image_texture_cache COMMAND image_texture_cache_tests)

    # The decoded-image disk tier (ADR-145 decision 2, issue #1860): key derivation, a simulated
    # second launch that does not decode, corrupt/mismatched drops, privacy refusal, a blocking
    # read that never delays the caller, and kind-budget eviction. Deterministic: ManualIoExecutor
    # and FakeFileSystem for the cache cases, WorkerIoExecutor only for the in-flight cancellation
    # case the storage suite also drives from a real worker.
    add_executable(image_decode_disk_tier_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_decode_disk_tier_tests.cpp)
    target_link_libraries(image_decode_disk_tier_tests PRIVATE
        tessera_image_disk_tier tessera_runtime)
    target_compile_definitions(image_decode_disk_tier_tests PRIVATE
        TESSERA_IMAGE_FIXTURE_DIR="${TESSERA_IMAGE_FIXTURE_DIR}")
    add_test(NAME image_decode_disk_tier COMMAND image_decode_disk_tier_tests)
endif()