// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/accessibility/uia_text_range.hpp"
#include "uia_com.hpp"

#include <atomic>
#include <functional>
#include <new>
#include <string_view>

namespace tessera::ui::a11y::win {

// Liveness bound for one marshaled client call. Provider work is a bounded snapshot read, so a
// client only waits longer when the bridge thread is blocked (a host bug); it then gets a value.
inline constexpr int kServiceWaitMs = 5000;

HRESULT hresult_for(UiaError error) noexcept;
HRESULT set_bool(VARIANT* out, bool value);
HRESULT set_bstr(VARIANT* out, std::string_view text);
HRESULT set_bstr_owned(BSTR* out, std::string_view text);
HRESULT set_rectangle(VARIANT* out, const rendering::rhi::Rect& bounds);

// Private identity shared by the range objects one provider hands out. UIA only gives a range back
// to the server that created it, so a range-to-range operation (Compare, CompareEndpoints,
// MoveEndpointByRange) can read the other range's codepoint endpoints without RTTI.
struct IUiaTextRangeInternal : public ::IUnknown {
    virtual HRESULT STDMETHODCALLTYPE get_text_range(UiaTextRange* out) = 0;
};
inline constexpr GUID kUiaTextRangeInternalIid = {
    0x5c90a1e2, 0x3d47, 0x4f0a, {0x9a, 0x6b, 0x2c, 0x1e, 0x8d, 0x7f, 0x40, 0x11}};

class UiaComTextRange final : public ::ITextRangeProvider, public IUiaTextRangeInternal {
public:
    UiaComTextRange(UiaBridge* bridge, A11yIndex index, std::int32_t start, std::int32_t end)
        : bridge_(bridge),
          index_(index),
          start_(start),
          end_(end) {}
    // `Release` deletes `this` through the concrete type, so the destructor is virtual: that keeps
    // the delete well-defined and MSVC /W4 (C5205) quiet under /WX. It cannot say `override` (that
    // was C3668): the MIDL COM bases declare no destructor to override.
    virtual ~UiaComTextRange() = default;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override;
    ULONG STDMETHODCALLTYPE AddRef() override {
        return refs_.fetch_add(1, std::memory_order_relaxed) + 1;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG remaining = refs_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (remaining == 0) {
            delete this;
        }
        return remaining;
    }

    // ITextRangeProvider (uia_com_text_range.cpp).
    HRESULT STDMETHODCALLTYPE Clone(::ITextRangeProvider** out) override;
    HRESULT STDMETHODCALLTYPE Compare(::ITextRangeProvider* range, BOOL* out) override;
    HRESULT STDMETHODCALLTYPE CompareEndpoints(TextPatternRangeEndpoint endpoint,
                                               ::ITextRangeProvider* target,
                                               TextPatternRangeEndpoint target_endpoint,
                                               int* out) override;
    HRESULT STDMETHODCALLTYPE ExpandToEnclosingUnit(TextUnit unit) override;
    HRESULT STDMETHODCALLTYPE FindAttribute(TEXTATTRIBUTEID attribute, VARIANT value, BOOL backward,
                                            ::ITextRangeProvider** out) override;
    HRESULT STDMETHODCALLTYPE FindText(BSTR text, BOOL backward, BOOL ignore_case,
                                       ::ITextRangeProvider** out) override;
    HRESULT STDMETHODCALLTYPE GetAttributeValue(TEXTATTRIBUTEID attribute, VARIANT* out) override;
    HRESULT STDMETHODCALLTYPE GetBoundingRectangles(SAFEARRAY** out) override;
    HRESULT STDMETHODCALLTYPE GetEnclosingElement(::IRawElementProviderSimple** out) override;
    HRESULT STDMETHODCALLTYPE GetText(int max_length, BSTR* out) override;
    HRESULT STDMETHODCALLTYPE Move(TextUnit unit, int count, int* out) override;
    HRESULT STDMETHODCALLTYPE
    MoveEndpointByRange(TextPatternRangeEndpoint endpoint, ::ITextRangeProvider* target,
                        TextPatternRangeEndpoint target_endpoint) override;
    HRESULT STDMETHODCALLTYPE MoveEndpointByUnit(TextPatternRangeEndpoint endpoint, TextUnit unit,
                                                 int count, int* out) override;
    HRESULT STDMETHODCALLTYPE AddToSelection() override;
    HRESULT STDMETHODCALLTYPE GetChildren(SAFEARRAY** out) override;
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override;
    HRESULT STDMETHODCALLTYPE ScrollIntoView(BOOL align_to_top) override;
    HRESULT STDMETHODCALLTYPE Select() override;

    // IUiaTextRangeInternal.
    HRESULT STDMETHODCALLTYPE get_text_range(UiaTextRange* out) override;

private:
    UiaBridge* bridge_ = nullptr;
    A11yIndex index_ = kInvalidIndex;
    // Codepoint offsets, converted at the boundary; the snapshot stores UTF-8 bytes.
    std::int32_t start_ = 0;
    std::int32_t end_ = 0;
    std::atomic<ULONG> refs_{1};
};

// The COM provider object. One instance per snapshot node; all interface methods marshal onto the
// bridge thread through `run_service`, so no method ever reads the snapshot from a client thread.
class UiaComProvider final : public ::IRawElementProviderSimple,
                             public ::IRawElementProviderFragment,
                             public ::IRawElementProviderFragmentRoot,
                             public ::IInvokeProvider,
                             public ::IValueProvider,
                             public ::ISelectionItemProvider,
                             public ::IGridProvider,
                             public ::IGridItemProvider,
                             public ::ITableProvider,
                             public ::ITableItemProvider,
                             public ::ITextProvider,
                             public ::IExpandCollapseProvider {
public:
    UiaComProvider(UiaBridge* bridge, A11yIndex index, HostElementSource* host_element)
        : bridge_(bridge),
          index_(index),
          host_element_(host_element) {}
    // Same C5205/C3668 reason as `UiaComTextRange`: `Release` deletes `this` through the concrete
    // type, and the MIDL COM bases declare no destructor to override.
    virtual ~UiaComProvider() = default;

    // IUnknown.
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override;
    ULONG STDMETHODCALLTYPE AddRef() override {
        return refs_.fetch_add(1, std::memory_order_relaxed) + 1;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG remaining = refs_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (remaining == 0) {
            delete this;
        }
        return remaining;
    }

    // IRawElementProviderSimple.
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* out) override;
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** out) override;
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT* out) override;
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** out) override;

    // IRawElementProviderFragment.
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction,
                                       IRawElementProviderFragment** out) override;
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** out) override;
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* out) override;
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** out) override;
    HRESULT STDMETHODCALLTYPE SetFocus() override;
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** out) override;

    // IRawElementProviderFragmentRoot.
    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y,
                                                       IRawElementProviderFragment** out) override;
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** out) override;

    // IInvokeProvider.
    HRESULT STDMETHODCALLTYPE Invoke() override;

    // IExpandCollapseProvider (uia_com_patterns.cpp).
    HRESULT STDMETHODCALLTYPE Expand() override;
    HRESULT STDMETHODCALLTYPE Collapse() override;
    HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState* out) override;

    // IValueProvider.
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR value) override;
    HRESULT STDMETHODCALLTYPE get_Value(BSTR* out) override;
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* out) override;

    // ISelectionItemProvider.
    HRESULT STDMETHODCALLTYPE Select() override;
    HRESULT STDMETHODCALLTYPE AddToSelection() override;
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override;
    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* out) override;
    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** out) override;

    // IGridProvider (uia_com_table.cpp).
    HRESULT STDMETHODCALLTYPE GetItem(int row, int column,
                                      IRawElementProviderSimple** out) override;
    HRESULT STDMETHODCALLTYPE get_RowCount(int* out) override;
    HRESULT STDMETHODCALLTYPE get_ColumnCount(int* out) override;

    // IGridItemProvider.
    HRESULT STDMETHODCALLTYPE get_Row(int* out) override;
    HRESULT STDMETHODCALLTYPE get_Column(int* out) override;
    HRESULT STDMETHODCALLTYPE get_RowSpan(int* out) override;
    HRESULT STDMETHODCALLTYPE get_ColumnSpan(int* out) override;
    HRESULT STDMETHODCALLTYPE get_ContainingGrid(IRawElementProviderSimple** out) override;

    // ITableProvider.
    HRESULT STDMETHODCALLTYPE GetRowHeaders(SAFEARRAY** out) override;
    HRESULT STDMETHODCALLTYPE GetColumnHeaders(SAFEARRAY** out) override;
    HRESULT STDMETHODCALLTYPE get_RowOrColumnMajor(RowOrColumnMajor* out) override;

    // ITableItemProvider.
    HRESULT STDMETHODCALLTYPE GetRowHeaderItems(SAFEARRAY** out) override;
    HRESULT STDMETHODCALLTYPE GetColumnHeaderItems(SAFEARRAY** out) override;

    // ITextProvider (uia_com_text.cpp).
    HRESULT STDMETHODCALLTYPE get_DocumentRange(::ITextRangeProvider** out) override;
    HRESULT STDMETHODCALLTYPE get_SupportedTextSelection(SupportedTextSelection* out) override;
    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** out) override;
    HRESULT STDMETHODCALLTYPE GetVisibleRanges(SAFEARRAY** out) override;
    HRESULT STDMETHODCALLTYPE RangeFromChild(::IRawElementProviderSimple* child,
                                             ::ITextRangeProvider** out) override;
    HRESULT STDMETHODCALLTYPE RangeFromPoint(UiaPoint point, ::ITextRangeProvider** out) override;

    // Runs `fn` on the bridge thread and maps its result. `fn` returns an HRESULT and may fill
    // caller-owned out-parameters; it runs before this returns, so captures are safe. `noexcept`:
    // this is the COM/FFI boundary (ADR-025).
    HRESULT run_service(const std::function<HRESULT(UiaProvider&)>& fn) noexcept;

    // Creates one provider object for `index` (refcount 1), or null on allocation failure.
    [[nodiscard]] UiaComProvider* make_provider(A11yIndex index) const {
        if (bridge_ == nullptr) {
            return nullptr;
        }
        return new (std::nothrow) UiaComProvider(bridge_, index, host_element_);
    }

private:
    UiaBridge* bridge_ = nullptr;
    A11yIndex index_ = kInvalidIndex;
    // Immutable after construction; the root's HostRawElementProvider answer uses it on the bridge
    // thread. Null for providers created without a platform source (standalone tests).
    HostElementSource* host_element_ = nullptr;
    std::atomic<ULONG> refs_{1};
};

} // namespace tessera::ui::a11y::win
