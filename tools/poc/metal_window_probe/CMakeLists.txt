# SPDX-License-Identifier: MIT

# Presents real frames through the Metal backend's CAMetalLayer swapchain. Needs a window server
# session, so it is a tool and not a ctest entry (docs/guides/metal-on-windows-wsm.md).
# enable_language is scoped to the directory that calls it, so the backend's call does not cover this one.
enable_language(OBJCXX)
add_executable(metal_window_probe main.mm)
target_link_libraries(metal_window_probe PRIVATE
    tessera_rhi_metal
    "-framework AppKit"
    "-framework Foundation"
    "-framework Metal"
    "-framework QuartzCore")
target_compile_features(metal_window_probe PRIVATE cxx_std_23)
target_compile_options(metal_window_probe PRIVATE "-fobjc-arc")
