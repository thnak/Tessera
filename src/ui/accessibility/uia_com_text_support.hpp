// SPDX-License-Identifier: MIT

#pragma once

// Shared helpers for the Windows TextPattern translation units (`uia_com_text.cpp` serves
// ITextProvider, `uia_com_text_range.cpp` serves ITextRangeProvider). Internal to the UIA layer;
// every function here marshals onto the bridge thread and converts at the COM boundary.

#include "tessera/ui/accessibility/uia_text_range.hpp"
#include "uia_com_provider.hpp"

#if !defined(_WIN32)
#error "uia_com_text_support.hpp is Windows-only; guard the include with #if defined(_WIN32)"
#endif

#include <UIAutomationClient.h>
#include <UIAutomationCore.h>
#include <UIAutomationCoreApi.h>
#include <algorithm>
#include <cstdint>
#include <new>
#include <string_view>
#include <windows.h>

namespace tessera::ui::a11y::win::text_detail {

// Runs `fn` on the bridge thread and maps its result. Same contract as
// `UiaComProvider::run_service`, which the free range object cannot borrow.
template<typename Fn> HRESULT service(UiaBridge* bridge, const Fn& fn) noexcept {
    if (bridge == nullptr) {
        return static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }
    HRESULT result = S_OK;
    try {
        const auto posted = bridge->run_on_bridge(
            [&fn, &result](UiaProvider& provider) { result = fn(provider); }, kServiceWaitMs);
        if (!posted) {
            return hresult_for(posted.error());
        }
    } catch (...) {
        // Boundary: never let an exception leave the COM/FFI seam (ADR-025).
        return E_FAIL;
    }
    return result;
}

// The node's exposed text, or the honest "element went away" answer.
inline HRESULT text_for(UiaProvider& provider, A11yIndex index, std::string_view& out) {
    const A11yNode* node = provider.node(index);
    if (node == nullptr) {
        return static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }
    out = uia_text(*node);
    return S_OK;
}

// Like `text_for`, but requires the Text pattern to be advertised.
inline HRESULT text_pattern_for(UiaProvider& provider, A11yIndex index, std::string_view& out) {
    const A11yNode* node = provider.node(index);
    if (node == nullptr) {
        return static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }
    if (!has_pattern(patterns_for(*node), UiaPatterns::Text)) {
        return static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
    }
    out = uia_text(*node);
    return S_OK;
}

inline UiaTextUnit unit_of(TextUnit unit) {
    return static_cast<UiaTextUnit>(unit);
}

inline UiaTextEndpoint endpoint_of(TextPatternRangeEndpoint endpoint) {
    return static_cast<UiaTextEndpoint>(endpoint);
}

[[nodiscard]] inline bool valid_unit(TextUnit unit) {
    return unit >= TextUnit_Character && unit <= TextUnit_Document;
}

[[nodiscard]] inline bool valid_endpoint(TextPatternRangeEndpoint endpoint) {
    return endpoint == TextPatternRangeEndpoint_Start || endpoint == TextPatternRangeEndpoint_End;
}

inline UiaComTextRange* make_range(UiaBridge* bridge, A11yIndex index, std::int32_t start,
                                   std::int32_t end) {
    return new (std::nothrow) UiaComTextRange(bridge, index, start, end);
}

// Packs at most one range into a VT_UNKNOWN SAFEARRAY (UIA's `GetSelection`/`GetVisibleRanges`
// shape). The array owns one reference; the local reference is released.
inline HRESULT range_array(UiaComTextRange* range, SAFEARRAY** out) {
    SAFEARRAY* array = SafeArrayCreateVector(VT_UNKNOWN, 0, range != nullptr ? 1 : 0);
    if (array == nullptr) {
        if (range != nullptr) {
            range->Release();
        }
        return E_OUTOFMEMORY;
    }
    if (range != nullptr) {
        auto position = static_cast<LONG>(0);
        IUnknown* unknown = static_cast<::ITextRangeProvider*>(range);
        const HRESULT put = SafeArrayPutElement(array, &position, unknown);
        range->Release(); // the array took its own reference
        if (FAILED(put)) {
            SafeArrayDestroy(array);
            return put;
        }
    }
    *out = array;
    return S_OK;
}

inline HRESULT rect_array(const rendering::rhi::Rect& bounds, bool non_empty, SAFEARRAY** out) {
    const LONG count = non_empty ? 4 : 0;
    SAFEARRAY* array = SafeArrayCreateVector(VT_R8, 0, count);
    if (array == nullptr) {
        return E_OUTOFMEMORY;
    }
    if (non_empty) {
        double* values = nullptr;
        if (FAILED(SafeArrayAccessData(array, reinterpret_cast<void**>(&values)))) {
            SafeArrayDestroy(array);
            return E_FAIL;
        }
        values[0] = bounds.x;
        values[1] = bounds.y;
        values[2] = bounds.width;
        values[3] = bounds.height;
        SafeArrayUnaccessData(array);
    }
    *out = array;
    return S_OK;
}

} // namespace tessera::ui::a11y::win::text_detail
