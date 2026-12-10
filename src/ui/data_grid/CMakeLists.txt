# SPDX-License-Identifier: MIT

# Data grid models (ADR-109, docs/specs/components/DataGrid.md): page arithmetic, sort state, row
# selection by stable id, column sizing, column order and pinning, column visibility, inline cell editing and keyboard
# row and cell movement. Pure C++, no scene, no GPU.
add_library(tessera_data_grid STATIC
    cell_cursor.cpp
    cell_edit.cpp
    column_layout.cpp
    column_sizing.cpp
    column_visibility.cpp
    page_model.cpp
    row_cursor.cpp
    selection_model.cpp
    sort_state.cpp)

target_include_directories(tessera_data_grid PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_data_grid PUBLIC cxx_std_23)
