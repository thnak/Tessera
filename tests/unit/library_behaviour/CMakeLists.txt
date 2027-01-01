# SPDX-License-Identifier: MIT
#
# Behaviour tests of the tessera-ui components (role, name, state, pointer, keyboard, focus order,
# disabled): the fixture pages under pages/ are compiled with the shipped library TSX by the real
# `tessera_codegen_cli` and driven under `tessera_testing`'s `TestApp`.

if (CMAKE_CROSSCOMPILING OR NOT TARGET tessera_codegen_cli OR NOT TARGET tessera_testing)
    return()
endif ()

set(_lib ${PROJECT_SOURCE_DIR}/packages/tessera-ui)
set(_gen ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(_pages NavPage ContentPage OverlayNavPage HeavyPage GridFixturePage
    FeedbackFixturePage AnimatedIconFixturePage)
set(_components
    Accordion AccordionItem AppBar BottomNavigation BottomNavigationItem Breadcrumb BreadcrumbItem
    Button ChartAxisX ChartLegend DescriptionItem Descriptions Dialog Menu MenuItem Popover Select SelectOption Tab
    TabPanel Tabs FieldSet Icon IconButton InfoTip Item Link
    MobileNav
    NavHeadingMenu NavHeadingMenuItem NavIcon Sidebar
    SidebarGroup SidebarItem Spinner TabBarMoreItem TabBarMoreList Table TableCell TableHeadCell TableRow
    Timeline TimelineItem Toolbar ToolbarGroup ToolbarSeparator Tree TreeItem TreeLeaf
    ValidationSummary
    InfiniteScroll PullToRefresh QRCode AnimatedIcon
    DataGrid DataGridCell DataGridHeadCell DataGridHeader DataGridRow DataGridScroll Pagination PaginationPage)
# Files below the library root, and components a file declares besides its own.
set(_nested icons/IconGlyph icons/AnimatedIconGlyph)
set(_extra IconGlyph AnimatedIconGlyph LegendItem)

set(_inputs)
set(_copies)
set(_deps)
foreach (_name IN LISTS _pages)
    list(APPEND _inputs ${_gen}/src/${_name}.tsx)
    list(APPEND _deps ${CMAKE_CURRENT_SOURCE_DIR}/pages/${_name}.tsx)
    list(APPEND _copies COMMAND ${CMAKE_COMMAND} -E copy
        ${CMAKE_CURRENT_SOURCE_DIR}/pages/${_name}.tsx ${_gen}/src/${_name}.tsx)
endforeach ()
foreach (_name IN LISTS _components _nested)
    list(APPEND _inputs ${_gen}/src/${_name}.tsx)
    list(APPEND _deps ${_lib}/${_name}.tsx)
    list(APPEND _copies COMMAND ${CMAKE_COMMAND} -E copy ${_lib}/${_name}.tsx ${_gen}/src/${_name}.tsx)
endforeach ()
set(_outputs)
foreach (_name IN LISTS _pages _components _extra)
    list(APPEND _outputs ${_gen}/${_name}.g.hpp ${_gen}/${_name}.hpp ${_gen}/${_name}.cpp)
endforeach ()

add_custom_command(
    OUTPUT ${_outputs}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_gen}/src/icons
    ${_copies}
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write --out ${_gen}
            --namespace libbehaviour --salt libbehaviour --root ${_gen}/src ${_inputs}
    DEPENDS tessera_codegen_cli ${_deps}
    COMMENT "Generating the library behaviour fixtures"
    VERBATIM)

add_library(library_behaviour_pages OBJECT ${_outputs})
target_include_directories(library_behaviour_pages PUBLIC ${_gen})
target_link_libraries(library_behaviour_pages PUBLIC tessera_testing tessera_behavior)
target_compile_features(library_behaviour_pages PUBLIC cxx_std_23)

foreach (_suite navigation content overlay_nav heavy feedback grid)
    add_executable(library_behaviour_${_suite}_tests ${_suite}_tests.cpp harness.hpp)
    target_link_libraries(library_behaviour_${_suite}_tests PRIVATE library_behaviour_pages)
    target_compile_definitions(library_behaviour_${_suite}_tests PRIVATE
        TESSERA_LIBRARY_DIR="${_lib}")
    add_test(NAME library_behaviour_${_suite} COMMAND library_behaviour_${_suite}_tests)
endforeach ()
