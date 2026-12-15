// SPDX-License-Identifier: MIT
//
// Windows UI Automation ITextRangeProvider. Every call marshals onto the bridge thread, converts at
// the COM boundary, and delegates to the platform-neutral range arithmetic in `uia_text_range.cpp`.
// `Select` queues the same caret/range request AT-SPI's Text interface does, so both backends feed
// one scene selection seam.

#include "atspi_text_offsets.hpp"
#include "uia_com_text_support.hpp"

#if !defined(_WIN32)
#error "uia_com_text_range.cpp is Windows-only and must stay behind a WIN32 CMake guard"
#endif

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::ui::a11y::win {

using namespace text_detail;

HRESULT STDMETHODCALLTYPE UiaComTextRange::QueryInterface(REFIID riid, void** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    if (InlineIsEqualGUID(riid, IID_IUnknown) || InlineIsEqualGUID(riid, IID_ITextRangeProvider)) {
        *out = static_cast<::ITextRangeProvider*>(this);
    } else if (IsEqualIID(riid, kUiaTextRangeInternalIid)) {
        *out = static_cast<IUiaTextRangeInternal*>(this);
    } else {
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::get_text_range(UiaTextRange* out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = UiaTextRange{index_, start_, end_};
    return S_OK;
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::Clone(::ITextRangeProvider** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    UiaComTextRange* clone = make_range(bridge_, index_, start_, end_);
    if (clone == nullptr) {
        return E_OUTOFMEMORY;
    }
    *out = static_cast<::ITextRangeProvider*>(clone);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::Compare(::ITextRangeProvider* range, BOOL* out) {
    if (range == nullptr || out == nullptr) {
        return E_INVALIDARG;
    }
    int comparison = 0;
    const HRESULT result = CompareEndpoints(TextPatternRangeEndpoint_Start, range,
                                            TextPatternRangeEndpoint_Start, &comparison);
    if (FAILED(result)) {
        return result;
    }
    *out = comparison == 0 ? TRUE : FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE
UiaComTextRange::CompareEndpoints(TextPatternRangeEndpoint endpoint, ::ITextRangeProvider* target,
                                  TextPatternRangeEndpoint target_endpoint, int* out) {
    if (target == nullptr || out == nullptr || !valid_endpoint(endpoint) ||
        !valid_endpoint(target_endpoint)) {
        return E_INVALIDARG;
    }
    IUiaTextRangeInternal* other = nullptr;
    if (FAILED(
            target->QueryInterface(kUiaTextRangeInternalIid, reinterpret_cast<void**>(&other))) ||
        other == nullptr) {
        // A range from another server (or a foreign implementation) has no offsets we can compare.
        return E_INVALIDARG;
    }
    UiaTextRange other_range{};
    const HRESULT read = other->get_text_range(&other_range);
    other->Release();
    if (FAILED(read)) {
        return read;
    }
    int comparison = 0;
    const HRESULT result = service(bridge_, [&](UiaProvider& provider) -> HRESULT {
        std::string_view text;
        const HRESULT text_result = text_for(provider, index_, text);
        if (FAILED(text_result)) {
            return text_result;
        }
        const UiaTextRange mine{index_, start_, end_};
        comparison = uia_text_range_compare(text, mine, endpoint_of(endpoint), other_range,
                                            endpoint_of(target_endpoint));
        return S_OK;
    });
    if (FAILED(result)) {
        return result;
    }
    *out = comparison;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::ExpandToEnclosingUnit(TextUnit unit) {
    if (!valid_unit(unit)) {
        return E_INVALIDARG;
    }
    return service(bridge_, [&](UiaProvider& provider) -> HRESULT {
        std::string_view text;
        const HRESULT text_result = text_for(provider, index_, text);
        if (FAILED(text_result)) {
            return text_result;
        }
        const UiaTextRange expanded =
            uia_text_range_expand(text, UiaTextRange{index_, start_, end_}, unit_of(unit));
        start_ = expanded.start;
        end_ = expanded.end;
        return S_OK;
    });
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::FindAttribute(TEXTATTRIBUTEID, VARIANT, BOOL,
                                                         ::ITextRangeProvider** out) {
    if (out != nullptr) {
        *out = nullptr;
    }
    // Attribute search needs document-wide text and attributes the snapshot does not carry.
    return static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::FindText(BSTR, BOOL, BOOL, ::ITextRangeProvider** out) {
    if (out != nullptr) {
        *out = nullptr;
    }
    // No substring search yet; refusing beats returning an invented match.
    return static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::GetAttributeValue(TEXTATTRIBUTEID, VARIANT* out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    // VT_EMPTY is the documented "this attribute is not supported" answer. The snapshot carries no
    // per-run attributes (font, weight, culture), so every id gets that answer honestly.
    VariantInit(out);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::GetBoundingRectangles(SAFEARRAY** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    rendering::rhi::Rect bounds{};
    bool non_empty = false;
    const HRESULT result = service(bridge_, [&](UiaProvider& provider) -> HRESULT {
        const A11yNode* node = provider.node(index_);
        if (node == nullptr) {
            return static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
        }
        bounds = node->bounds;
        non_empty = end_ > start_;
        return S_OK;
    });
    if (FAILED(result)) {
        return result;
    }
    // The snapshot has element bounds, not per-line layout boxes, so the whole range reports the
    // element rectangle. An empty range reports no rectangle, as UIA specifies.
    return rect_array(bounds, non_empty, out);
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::GetChildren(SAFEARRAY** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    // A range here spans one element's text, so it never has child ranges. An empty VT_UNKNOWN
    // array is the "no children" answer the other array getters in this adapter give.
    SAFEARRAY* array = SafeArrayCreateVector(VT_UNKNOWN, 0, 0);
    if (array == nullptr) {
        return E_OUTOFMEMORY;
    }
    *out = array;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::GetEnclosingElement(::IRawElementProviderSimple** out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    return service(bridge_, [&](UiaProvider& provider) -> HRESULT {
        if (provider.node(index_) == nullptr) {
            return static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
        }
        ::IRawElementProviderSimple* element = create_uia_provider(*bridge_, index_);
        if (element == nullptr) {
            return E_OUTOFMEMORY;
        }
        *out = element;
        return S_OK;
    });
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::GetText(int max_length, BSTR* out) {
    if (out == nullptr) {
        return E_INVALIDARG;
    }
    *out = nullptr;
    std::string result;
    const HRESULT status = service(bridge_, [&](UiaProvider& provider) -> HRESULT {
        std::string_view text;
        const HRESULT text_result = text_for(provider, index_, text);
        if (FAILED(text_result)) {
            return text_result;
        }
        const std::int32_t length = uia_text_length(text);
        const std::int32_t start = std::clamp(start_, 0, length);
        std::int32_t end = std::clamp(end_, start, length);
        if (max_length >= 0) {
            end = (std::min)(end, start + max_length);
        }
        result.assign(uia_text_slice(text, start, end));
        return S_OK;
    });
    if (FAILED(status)) {
        return status;
    }
    return set_bstr_owned(out, result);
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::Move(TextUnit unit, int count, int* out) {
    if (out == nullptr || !valid_unit(unit)) {
        return E_INVALIDARG;
    }
    *out = 0;
    return service(bridge_, [&](UiaProvider& provider) -> HRESULT {
        std::string_view text;
        const HRESULT text_result = text_for(provider, index_, text);
        if (FAILED(text_result)) {
            return text_result;
        }
        std::int32_t moved = 0;
        const UiaTextRange next = uia_text_range_move(text, UiaTextRange{index_, start_, end_},
                                                      unit_of(unit), count, moved);
        start_ = next.start;
        end_ = next.end;
        *out = moved;
        return S_OK;
    });
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::MoveEndpointByRange(
    TextPatternRangeEndpoint endpoint, ::ITextRangeProvider* target,
    TextPatternRangeEndpoint target_endpoint) {
    if (target == nullptr || !valid_endpoint(endpoint) || !valid_endpoint(target_endpoint)) {
        return E_INVALIDARG;
    }
    IUiaTextRangeInternal* other = nullptr;
    if (FAILED(
            target->QueryInterface(kUiaTextRangeInternalIid, reinterpret_cast<void**>(&other))) ||
        other == nullptr) {
        return E_INVALIDARG;
    }
    UiaTextRange other_range{};
    const HRESULT read = other->get_text_range(&other_range);
    other->Release();
    if (FAILED(read)) {
        return read;
    }
    return service(bridge_, [&](UiaProvider& provider) -> HRESULT {
        std::string_view text;
        const HRESULT text_result = text_for(provider, index_, text);
        if (FAILED(text_result)) {
            return text_result;
        }
        UiaTextRange mine{index_, start_, end_};
        if (other_range.node != mine.node) {
            // Cross-element endpoints have no common document order in this snapshot.
            return E_INVALIDARG;
        }
        uia_text_range_move_endpoint_to(text, mine, endpoint_of(endpoint), other_range,
                                        endpoint_of(target_endpoint));
        start_ = mine.start;
        end_ = mine.end;
        return S_OK;
    });
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::MoveEndpointByUnit(TextPatternRangeEndpoint endpoint,
                                                              TextUnit unit, int count, int* out) {
    if (out == nullptr || !valid_endpoint(endpoint) || !valid_unit(unit)) {
        return E_INVALIDARG;
    }
    *out = 0;
    return service(bridge_, [&](UiaProvider& provider) -> HRESULT {
        std::string_view text;
        const HRESULT text_result = text_for(provider, index_, text);
        if (FAILED(text_result)) {
            return text_result;
        }
        UiaTextRange mine{index_, start_, end_};
        const std::int32_t moved =
            uia_text_range_move_endpoint(text, mine, endpoint_of(endpoint), unit_of(unit), count);
        start_ = mine.start;
        end_ = mine.end;
        *out = moved;
        return S_OK;
    });
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::AddToSelection() {
    // One selection per element (`SupportedTextSelection_Single`); there is no multi-selection
    // collection for this range to join. Same answer as `RemoveFromSelection` below.
    return static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::RemoveFromSelection() {
    // One selection per element; there is no second selection to remove this range from.
    return static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::ScrollIntoView(BOOL) {
    // The snapshot carries world bounds only, so there is no scrollport to move. Reporting success
    // without scrolling would be a lie; UIA clients treat NOTSUPPORTED as "already in view".
    return static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
}

HRESULT STDMETHODCALLTYPE UiaComTextRange::Select() {
    return service(bridge_, [&](UiaProvider& provider) -> HRESULT {
        std::string_view text;
        const HRESULT text_result = text_for(provider, index_, text);
        if (FAILED(text_result)) {
            return text_result;
        }
        const std::int32_t length = uia_text_length(text);
        const std::int32_t start = std::clamp(start_, 0, length);
        const std::int32_t end = std::clamp(end_, start, length);
        // UIA offsets are code points; the scene selection seam speaks UTF-8 bytes.
        const auto begin = static_cast<std::uint32_t>(atspi_byte_offset_for_character(text, start));
        const auto stop = static_cast<std::uint32_t>(atspi_byte_offset_for_character(text, end));
        const TextSelectionRequest kind =
            begin == stop ? TextSelectionRequest::Caret : TextSelectionRequest::Range;
        const auto queued = provider.request_selection(index_, kind, begin, stop);
        return queued ? S_OK : hresult_for(queued.error());
    });
}

} // namespace tessera::ui::a11y::win
