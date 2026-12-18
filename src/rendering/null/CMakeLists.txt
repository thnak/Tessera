# SPDX-License-Identifier: MIT

add_library(tessera_rhi_null STATIC
    null_commands.cpp
    null_compute.cpp
    null_device.cpp
    null_draw3d.cpp
    null_storage_buffer.cpp
    null_swapchain.cpp)

target_include_directories(tessera_rhi_null PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_rhi_null PUBLIC tessera_rhi tessera_rhi_shared)

target_compile_features(tessera_rhi_null PUBLIC cxx_std_23)
