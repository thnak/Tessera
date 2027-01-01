// SPDX-License-Identifier: MIT
//
// Windows-only COM Grid, GridItem, Table, and TableItem providers: the vtables are called directly
// over a hand-placed 2 by 2 table (header row over a data row), as the snapshot builder would
// place it. No UIA client is involved.

#include "a11y_uia_com_test_support.hpp"
#include "uia_com.hpp"

#include <UIAutomationClient.h>
#include <UIAutomationCore.h>
#include <UIAutomationCoreApi.h>
#include <iostream>
#include <windows.h>

namespace {

using namespace a11y_uia_com_test;
using a11y_uia_test::expect;
using tessera::ui::a11y::UiaBridge;

A11ySnapshot table_scene() {
    A11yNode root = box(Role::Generic, "Root", 0.0F, 0.0F, 400.0F, 200.0F);
    A11yNode table = box(Role::Table, "Grid", 0.0F, 0.0F, 400.0F, 100.0F);
    table.table_mut().row_count = 2;
    table.table_mut().column_count = 2;
    A11yNode head_row = box(Role::Row, "", 0.0F, 0.0F, 400.0F, 50.0F);
    A11yNode data_row = box(Role::Row, "", 0.0F, 50.0F, 400.0F, 50.0F);
    const auto cell = [](Role role, const char* text, int row, int column, int column_span) {
        A11yNode node = box(role, text, 0.0F, 0.0F, 100.0F, 50.0F);
        node.table_mut().is_cell = true;
        node.table_mut().row = static_cast<std::uint16_t>(row);
        node.table_mut().column = static_cast<std::uint16_t>(column);
        node.table_mut().column_span = static_cast<std::uint16_t>(column_span);
        return node;
    };
    A11yNode name = cell(Role::ColumnHeader, "Name", 0, 0, 1);
    name.sort_mut() = tessera::ui::a11y::Sort::Ascending;
    A11yNode size = cell(Role::ColumnHeader, "Size", 0, 1, 1);
    A11yNode wide = cell(Role::Cell, "wide", 1, 0, 2);
    a11y_uia_test::link_children(root, {1});
    a11y_uia_test::link_children(table, {2, 5});
    a11y_uia_test::link_children(head_row, {3, 4});
    a11y_uia_test::link_children(data_row, {6});
    return a11y_uia_test::snapshot_of({root, table, head_row, name, size, data_row, wide});
}

bool grid_and_table(UiaBridge& bridge) {
    ::IRawElementProviderSimple* table = make_provider(bridge, 1);
    ::IRawElementProviderSimple* wide = make_provider(bridge, 6);
    ::IRawElementProviderSimple* size = make_provider(bridge, 4);
    IUnknown* grid_unknown = nullptr;
    IUnknown* item_unknown = nullptr;
    IUnknown* table_unknown = nullptr;
    IUnknown* table_item_unknown = nullptr;
    IUnknown* wrong = nullptr;
    if (table == nullptr || wide == nullptr || size == nullptr) {
        return expect(false, "providers created");
    }
    (void)table->GetPatternProvider(UIA_GridPatternId, &grid_unknown);
    (void)table->GetPatternProvider(UIA_TablePatternId, &table_unknown);
    (void)table->GetPatternProvider(UIA_GridItemPatternId, &wrong);
    (void)wide->GetPatternProvider(UIA_GridItemPatternId, &item_unknown);
    (void)wide->GetPatternProvider(UIA_TableItemPatternId, &table_item_unknown);
    IGridProvider* grid = query<IGridProvider>(grid_unknown, IID_IGridProvider);
    IGridItemProvider* item = query<IGridItemProvider>(item_unknown, IID_IGridItemProvider);
    ITableProvider* table_provider = query<ITableProvider>(table_unknown, IID_ITableProvider);
    ITableItemProvider* table_item =
        query<ITableItemProvider>(table_item_unknown, IID_ITableItemProvider);

    int rows = -1;
    int columns = -1;
    int row = -1;
    int column = -1;
    int row_span = -1;
    int column_span = -1;
    IRawElementProviderSimple* at_spanned = nullptr;
    IRawElementProviderSimple* container = nullptr;
    SAFEARRAY* column_headers = nullptr;
    SAFEARRAY* item_headers = nullptr;
    RowOrColumnMajor major = RowOrColumnMajor_Indeterminate;
    if (grid != nullptr) {
        (void)grid->get_RowCount(&rows);
        (void)grid->get_ColumnCount(&columns);
        (void)grid->GetItem(1, 1, &at_spanned); // covered by the colspan cell
    }
    if (item != nullptr) {
        (void)item->get_Row(&row);
        (void)item->get_Column(&column);
        (void)item->get_RowSpan(&row_span);
        (void)item->get_ColumnSpan(&column_span);
        (void)item->get_ContainingGrid(&container);
    }
    if (table_provider != nullptr) {
        (void)table_provider->GetColumnHeaders(&column_headers);
        (void)table_provider->get_RowOrColumnMajor(&major);
    }
    if (table_item != nullptr) {
        (void)table_item->GetColumnHeaderItems(&item_headers);
    }
    IRawElementProviderSimple* name_header = make_provider(bridge, 3);
    VARIANT status;
    VARIANT properties;
    VariantInit(&status);
    VariantInit(&properties);
    if (name_header != nullptr) {
        (void)name_header->GetPropertyValue(UIA_ItemStatusPropertyId, &status);
        (void)name_header->GetPropertyValue(UIA_AriaPropertiesPropertyId, &properties);
    }
    const bool sorted = status.vt == VT_BSTR && std::wstring_view(status.bstrVal) == L"ascending" &&
                        properties.vt == VT_BSTR &&
                        std::wstring_view(properties.bstrVal) == L"sort=ascending";
    VariantClear(&status);
    VariantClear(&properties);
    if (name_header != nullptr) {
        name_header->Release();
    }

    LONG upper = -1;
    LONG item_upper = -1;
    if (column_headers != nullptr) {
        (void)SafeArrayGetUBound(column_headers, 1, &upper);
    }
    if (item_headers != nullptr) {
        (void)SafeArrayGetUBound(item_headers, 1, &item_upper);
    }
    IRawElementProviderSimple* out_of_range = nullptr;
    const HRESULT range_result = grid != nullptr ? grid->GetItem(5, 0, &out_of_range) : E_FAIL;

    const bool ok =
        expect(sorted, "a sorted header states ItemStatus and the aria property") &&
        expect(grid != nullptr && table_provider != nullptr && wrong == nullptr,
               "the table answers Grid and Table, not GridItem") &&
        expect(item != nullptr && table_item != nullptr,
               "the cell answers GridItem and TableItem") &&
        expect(rows == 2 && columns == 2, "row and column counts") &&
        expect(row == 1 && column == 0 && row_span == 1 && column_span == 2,
               "cell position and spans") &&
        expect(at_spanned != nullptr && name_is(at_spanned, L"wide"),
               "GetItem finds the cell a span covers") &&
        expect(container != nullptr && name_is(container, L"Grid"), "containing grid") &&
        expect(upper == 1, "two column headers in the table") &&
        expect(item_upper == 1, "a two-column cell is under both headers") &&
        expect(major == RowOrColumnMajor_RowMajor, "row major") &&
        expect(FAILED(range_result) && out_of_range == nullptr, "out of range is invalid");

    if (column_headers != nullptr) {
        SafeArrayDestroy(column_headers);
    }
    if (item_headers != nullptr) {
        SafeArrayDestroy(item_headers);
    }
    release(at_spanned);
    release(container);
    release(grid);
    release(item);
    release(table_provider);
    release(table_item);
    release(grid_unknown);
    release(item_unknown);
    release(table_unknown);
    release(table_item_unknown);
    release(table);
    release(wide);
    release(size);
    return ok;
}

} // namespace

int main() {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) {
        return 1;
    }
    UiaBridge bridge;
    if (!bridge.start().has_value() || !bridge.step().has_value() || !bridge.running()) {
        return 1;
    }
    bridge.publish(table_scene());
    const bool ok = bridge.step().has_value() && grid_and_table(bridge);
    bridge.stop();
    if (SUCCEEDED(init)) {
        CoUninitialize();
    }
    if (!ok) {
        return 2;
    }
    std::cout << "a11y_uia_com_table: ok\n";
    return 0;
}
