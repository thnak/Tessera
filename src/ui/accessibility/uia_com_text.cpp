// SPDX-License-Identifier: MIT
//
// Windows UI Automation ITextProvider: document/selection/visible ranges and the point/child
// lookups. The range object itself lives in `uia_com_text_range.cpp`; the code-point arithmetic
// lives in the platform-neutral `uia_text_range.cpp`. Ranges are per element (the snapshot has no
// document-wide text run yet), so RangeFromChild and cross-element endpoints are documented
// limitations rather than invented positions.

#include "uia_com_text_support.hpp"

#if !defined(_WIN32)
#error "uia_com_text.cpp is Windows-only and must stay behind a WIN32 CMake guard"
#endif

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace tessera::ui::a11y::win {

using namespace text_detail;

HRESULT STDMETHODCALLTYPE UiaComProvider::get_DocumentRange(::ITextRangeProvider** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    std::int32_t length = 0;
    const HRESULT result = run_service([this, &length](UiaProvider& provider) -> HRESULT {
        std::string_view text;
        const HRESULT text_result = text_pattern_for(provider, index_, text);
        if (FAILED(text_result)) {
            return text_result;
        }
        length = uia_text_length(text);
        return S_OK;
    });
    if (FAILED(result)) {
        return result;
    }
    UiaComTextRange* range = make_range(bridge_, index_, 0, length);
    if (range == nullptr) {
        return E_OUTOFMEMORY;
    }
    *out = static_cast<::ITextRangeProvider*>(range);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE UiaComProvider::get_SupportedTextSelection(SupportedTextSelection* out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    // One selection per element (`SetSelection`/`Select` address selection number 0 only).
    *out = SupportedTextSelection_Single;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE UiaComProvider::GetSelection(SAFEARRAY** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    UiaTextRange selected{};
    bool present = false;
    const HRESULT result =
        run_service([this, &selected, &present](UiaProvider& provider) -> HRESULT {
            const A11yNode* node = provider.node(index_);
            if (node == nullptr) {
                return static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
            }
            if (!has_pattern(patterns_for(*node), UiaPatterns::Text)) {
                return static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
            }
            present = uia_selection_range(provider.snapshot().selection, index_, *node,
                                          uia_text(*node), selected);
            return S_OK;
        });
    if (FAILED(result)) {
        return result;
    }
    UiaComTextRange* range = nullptr;
    if (present) {
        range = make_range(bridge_, selected.node, selected.start, selected.end);
        if (range == nullptr) {
            return E_OUTOFMEMORY;
        }
    }
    return range_array(range, out);
}

HRESULT STDMETHODCALLTYPE UiaComProvider::GetVisibleRanges(SAFEARRAY** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    std::int32_t length = 0;
    const HRESULT result = run_service([this, &length](UiaProvider& provider) -> HRESULT {
        std::string_view text;
        const HRESULT text_result = text_pattern_for(provider, index_, text);
        if (FAILED(text_result)) {
            return text_result;
        }
        // The element is fully visible in the snapshot (no viewport intersection yet), so the one
        // visible range is the exposed text.
        length = uia_text_length(text);
        return S_OK;
    });
    if (FAILED(result)) {
        return result;
    }
    UiaComTextRange* range = make_range(bridge_, index_, 0, length);
    if (range == nullptr) {
        return E_OUTOFMEMORY;
    }
    return range_array(range, out);
}

HRESULT STDMETHODCALLTYPE UiaComProvider::RangeFromChild(::IRawElementProviderSimple*,
                                                         ::ITextRangeProvider** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    // The snapshot has no child-level text runs: a child provider's own TextPattern is the range
    // to ask for. Answering with this element's full text is the documented limitation.
    return get_DocumentRange(out);
}

HRESULT STDMETHODCALLTYPE UiaComProvider::RangeFromPoint(UiaPoint point,
                                                         ::ITextRangeProvider** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    std::int32_t offset = 0;
    const HRESULT result = run_service([this, point, &offset](UiaProvider& provider) -> HRESULT {
        std::string_view text;
        const HRESULT text_result = text_pattern_for(provider, index_, text);
        if (FAILED(text_result)) {
            return text_result;
        }
        const A11yNode* node = provider.node(index_);
        if (node == nullptr) {
            return static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
        }
        const std::int32_t length = uia_text_length(text);
        // No per-glyph layout: map the point proportionally across the element's width and answer a
        // collapsed range there. Outside the element clamps to its nearest edge.
        double fraction = 0.0;
        if (node->bounds.width > 0.0F) {
            fraction = (point.x - node->bounds.x) / node->bounds.width;
        }
        fraction = std::clamp(fraction, 0.0, 1.0);
        offset = static_cast<std::int32_t>(fraction * static_cast<double>(length));
        offset = std::clamp(offset, 0, length);
        return S_OK;
    });
    if (FAILED(result)) {
        return result;
    }
    UiaComTextRange* range = make_range(bridge_, index_, offset, offset);
    if (range == nullptr) {
        return E_OUTOFMEMORY;
    }
    *out = static_cast<::ITextRangeProvider*>(range);
    return S_OK;
}

} // namespace tessera::ui::a11y::win
