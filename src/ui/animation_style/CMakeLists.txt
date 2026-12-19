# SPDX-License-Identifier: MIT

# The animation code that runs the cascade over a stylesheet. `tessera_animation` samples, ticks and
# bridges a ComputedStyle and links no cascade, so the executables that only run animations do not
# relink on a selector, cascade or stylesheet edit. The developer `::view-transition-*` rules are
# matched against a compiled sheet and cascaded over the registry's initial values here, above both
# `tessera_animation` and `tessera_style_stylesheet`. Link it from the app host, a harness or a test
# that resolves a sheet's view-transition pseudo-element styles.

add_library(tessera_animation_style STATIC
    view_transition_pseudo_style.cpp)

target_include_directories(tessera_animation_style PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_animation_style PUBLIC cxx_std_23)
target_link_libraries(tessera_animation_style PUBLIC
    tessera_animation
    tessera_style_stylesheet)
