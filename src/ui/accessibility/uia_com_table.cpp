// SPDX-License-Identifier: MIT
//
// Windows UI Automation Grid, GridItem, Table, and TableItem providers. They answer from the
// `TablePosition` the snapshot builder wrote and the shared queries in a11y_table.hpp, so the UIA
// and AT-SPI bridges agree. All of it is read-only: nothing here queues an action.

#include "tessera/ui/accessibility/a11y_table.hpp"
#include "uia_com_provider.hpp"

#if !defined(_WIN32)
#error "uia_com_table.cpp is Windows-only and must stay behind a WIN32 CMake guard"
#endif

#include <UIAutomationClient.h>
#include <UIAutomationCore.h>
#include <UIAutomationCoreApi.h>
#include <array>
#include <windows.h>

namespace tessera::ui::a11y::win {
namespace {

// Bounds one header list, the same cap the AT-SPI TableCell reply uses.
constexpr std::size_t kMaxHeaders = 64;

} // namespace

HRESULT STDMETHODCALLTYPE UiaComProvider::GetItem(int row, int column,
                                                  IRawElementProviderSimple** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    A11yIndex cell = kInvalidIndex;
    const HRESULT result =
        run_service([this, row, column, &cell](UiaProvider& provider) -> HRESULT {
            if (!is_table(provider.snapshot(), index_)) {
                return static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
            }
            const A11yNode& table = provider.snapshot().nodes[index_];
            if (row < 0 || column < 0 || row >= table.table().row_count ||
                column >= table.table().column_count) {
                return E_INVALIDARG;
            }
            cell = table_cell_at(provider.snapshot(), index_, row, column);
            return S_OK;
        });
    if (FAILED(result) || cell == kInvalidIndex) {
        return result;
    }
    UiaComProvider* item = make_provider(cell);
    if (item == nullptr) {
        return E_OUTOFMEMORY;
    }
    *out = static_cast<::IRawElementProviderSimple*>(item);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE UiaComProvider::get_RowCount(int* out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    return run_service([this, out](UiaProvider& provider) -> HRESULT {
        const auto element = provider.element(index_);
        if (!element) {
            return hresult_for(element.error());
        }
        *out = element->table.row_count;
        return S_OK;
    });
}

HRESULT STDMETHODCALLTYPE UiaComProvider::get_ColumnCount(int* out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    return run_service([this, out](UiaProvider& provider) -> HRESULT {
        const auto element = provider.element(index_);
        if (!element) {
            return hresult_for(element.error());
        }
        *out = element->table.column_count;
        return S_OK;
    });
}

namespace {

// Reads one position field of a placed cell.
template<typename Pick>
HRESULT read_cell_field(UiaComProvider& self, A11yIndex index, int* out, Pick pick) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    return self.run_service([index, out, pick](UiaProvider& provider) -> HRESULT {
        const auto element = provider.element(index);
        if (!element) {
            return hresult_for(element.error());
        }
        if (!element->table.is_cell) {
            return static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
        }
        *out = pick(element->table);
        return S_OK;
    });
}

// Packs up to `kMaxHeaders` provider objects into a VT_UNKNOWN SAFEARRAY. `headers` come from
// `table_headers`; the array owns one reference per element.
HRESULT headers_to_array(const UiaComProvider& self,
                         const std::array<A11yIndex, kMaxHeaders>& headers, std::size_t count,
                         SAFEARRAY** out) {
    SAFEARRAY* array = SafeArrayCreateVector(VT_UNKNOWN, 0, static_cast<ULONG>(count));
    if (array == nullptr) {
        return E_OUTOFMEMORY;
    }
    for (std::size_t i = 0; i < count; ++i) {
        UiaComProvider* header = self.make_provider(headers[i]);
        if (header == nullptr) {
            SafeArrayDestroy(array);
            return E_OUTOFMEMORY;
        }
        auto position = static_cast<LONG>(i);
        IUnknown* unknown = static_cast<::IRawElementProviderSimple*>(header);
        const HRESULT put = SafeArrayPutElement(array, &position, unknown);
        header->Release(); // the array took its own reference
        if (FAILED(put)) {
            SafeArrayDestroy(array);
            return put;
        }
    }
    *out = array;
    return S_OK;
}

} // namespace

HRESULT STDMETHODCALLTYPE UiaComProvider::get_Row(int* out) {
    return read_cell_field(*this, index_, out, [](const TablePosition& at) { return at.row; });
}

HRESULT STDMETHODCALLTYPE UiaComProvider::get_Column(int* out) {
    return read_cell_field(*this, index_, out, [](const TablePosition& at) { return at.column; });
}

HRESULT STDMETHODCALLTYPE UiaComProvider::get_RowSpan(int* out) {
    return read_cell_field(*this, index_, out, [](const TablePosition& at) { return at.row_span; });
}

HRESULT STDMETHODCALLTYPE UiaComProvider::get_ColumnSpan(int* out) {
    return read_cell_field(*this, index_, out,
                           [](const TablePosition& at) { return at.column_span; });
}

HRESULT STDMETHODCALLTYPE UiaComProvider::get_ContainingGrid(IRawElementProviderSimple** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    A11yIndex table = kInvalidIndex;
    const HRESULT result = run_service([this, &table](UiaProvider& provider) -> HRESULT {
        if (!is_table_cell(provider.snapshot(), index_)) {
            return static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
        }
        table = containing_table(provider.snapshot(), index_);
        return S_OK;
    });
    if (FAILED(result) || table == kInvalidIndex) {
        return result;
    }
    UiaComProvider* grid = make_provider(table);
    if (grid == nullptr) {
        return E_OUTOFMEMORY;
    }
    *out = static_cast<::IRawElementProviderSimple*>(grid);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE UiaComProvider::GetRowHeaders(SAFEARRAY** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    std::array<A11yIndex, kMaxHeaders> headers{};
    std::size_t count = 0;
    const HRESULT result = run_service([this, &headers, &count](UiaProvider& provider) -> HRESULT {
        count = table_headers(provider.snapshot(), index_, HeaderAxis::Row, kInvalidIndex, headers);
        return S_OK;
    });
    return FAILED(result) ? result : headers_to_array(*this, headers, count, out);
}

HRESULT STDMETHODCALLTYPE UiaComProvider::GetColumnHeaders(SAFEARRAY** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    std::array<A11yIndex, kMaxHeaders> headers{};
    std::size_t count = 0;
    const HRESULT result = run_service([this, &headers, &count](UiaProvider& provider) -> HRESULT {
        count =
            table_headers(provider.snapshot(), index_, HeaderAxis::Column, kInvalidIndex, headers);
        return S_OK;
    });
    return FAILED(result) ? result : headers_to_array(*this, headers, count, out);
}

HRESULT STDMETHODCALLTYPE UiaComProvider::get_RowOrColumnMajor(RowOrColumnMajor* out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    // Rows are the document order of the tree (`tr` then its cells).
    *out = RowOrColumnMajor_RowMajor;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE UiaComProvider::GetRowHeaderItems(SAFEARRAY** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    std::array<A11yIndex, kMaxHeaders> headers{};
    std::size_t count = 0;
    const HRESULT result = run_service([this, &headers, &count](UiaProvider& provider) -> HRESULT {
        const A11yIndex table = containing_table(provider.snapshot(), index_);
        count = table_headers(provider.snapshot(), table, HeaderAxis::Row, index_, headers);
        return S_OK;
    });
    return FAILED(result) ? result : headers_to_array(*this, headers, count, out);
}

HRESULT STDMETHODCALLTYPE UiaComProvider::GetColumnHeaderItems(SAFEARRAY** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    std::array<A11yIndex, kMaxHeaders> headers{};
    std::size_t count = 0;
    const HRESULT result = run_service([this, &headers, &count](UiaProvider& provider) -> HRESULT {
        const A11yIndex table = containing_table(provider.snapshot(), index_);
        count = table_headers(provider.snapshot(), table, HeaderAxis::Column, index_, headers);
        return S_OK;
    });
    return FAILED(result) ? result : headers_to_array(*this, headers, count, out);
}

} // namespace tessera::ui::a11y::win
