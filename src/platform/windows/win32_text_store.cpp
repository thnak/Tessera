// SPDX-License-Identifier: MIT

#include "win32_text_store.hpp"

#include <algorithm>
#include <olectl.h>
#include <utility>

namespace tessera::hal::win32 {

namespace {

constexpr TsViewCookie kViewCookie = 0;

} // namespace

TextStore::TextStore(HWND window, StoreEventHandler handler)
    : window_(window),
      handler_(std::move(handler)) {}

// ---- IUnknown ---------------------------------------------------------------------------------

STDMETHODIMP TextStore::QueryInterface(REFIID riid, void** object) {
    if (object == nullptr) {
        return E_INVALIDARG;
    }
    *object = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITextStoreACP)) {
        *object = static_cast<ITextStoreACP*>(this);
    } else if (IsEqualIID(riid, IID_ITfContextOwnerCompositionSink)) {
        *object = static_cast<ITfContextOwnerCompositionSink*>(this);
    } else {
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) TextStore::AddRef() {
    return static_cast<ULONG>(InterlockedIncrement(&references_));
}

STDMETHODIMP_(ULONG) TextStore::Release() {
    const LONG remaining = InterlockedDecrement(&references_);
    if (remaining == 0) {
        delete this;
    }
    return static_cast<ULONG>(remaining);
}

// ---- Application-side publishes ---------------------------------------------------------------

void TextStore::publish_surrounding(std::string_view utf8, std::uint32_t cursor,
                                    std::uint32_t anchor) {
    const std::int32_t old_length = model_.length();
    const StoreChange change = model_.set_surrounding(utf8, cursor, anchor);
    if (sink_ == nullptr || lock_ != 0 || change == StoreChange::None) {
        return;
    }
    // Hold a reference: the sink may release the store from inside its handler.
    AddRef();
    if (change == StoreChange::Text && (sink_mask_ & TS_AS_TEXT_CHANGE) != 0) {
        TS_TEXTCHANGE text_change{0, old_length, model_.length()};
        sink_->OnTextChange(0, &text_change);
    }
    if (sink_ != nullptr && (sink_mask_ & TS_AS_SEL_CHANGE) != 0) {
        sink_->OnSelectionChange();
    }
    Release();
}

void TextStore::publish_caret_rect(const PixelRect& rect) {
    if (rect == model_.caret_rect()) {
        return;
    }
    model_.set_caret_rect(rect);
    if (sink_ != nullptr && lock_ == 0 && (sink_mask_ & TS_AS_LAYOUT_CHANGE) != 0) {
        AddRef();
        sink_->OnLayoutChange(TS_LC_CHANGE, kViewCookie);
        Release();
    }
}

void TextStore::reset() {
    model_.reset();
}

// ---- Sink and lock ----------------------------------------------------------------------------

STDMETHODIMP TextStore::AdviseSink(REFIID riid, IUnknown* unknown, DWORD mask) {
    if (!IsEqualIID(riid, IID_ITextStoreACPSink) || unknown == nullptr) {
        return E_INVALIDARG;
    }
    ITextStoreACPSink* sink = nullptr;
    if (FAILED(unknown->QueryInterface(IID_ITextStoreACPSink, reinterpret_cast<void**>(&sink)))) {
        return E_NOINTERFACE;
    }
    if (sink_ != nullptr) {
        const bool same = sink_ == sink;
        sink->Release();
        if (!same) {
            return CONNECT_E_ADVISELIMIT;
        }
        sink_mask_ = mask;
        return S_OK;
    }
    sink_ = sink;
    sink_mask_ = mask;
    return S_OK;
}

STDMETHODIMP TextStore::UnadviseSink(IUnknown* unknown) {
    if (sink_ == nullptr) {
        return CONNECT_E_NOCONNECTION;
    }
    ITextStoreACPSink* sink = nullptr;
    if (unknown == nullptr ||
        FAILED(unknown->QueryInterface(IID_ITextStoreACPSink, reinterpret_cast<void**>(&sink)))) {
        return E_INVALIDARG;
    }
    const bool same = sink == sink_;
    sink->Release();
    if (!same) {
        return CONNECT_E_NOCONNECTION;
    }
    sink_->Release();
    sink_ = nullptr;
    sink_mask_ = 0;
    return S_OK;
}

void TextStore::grant_lock(DWORD flags, HRESULT* session_result) {
    AddRef();
    lock_ = flags;
    *session_result = sink_ != nullptr ? sink_->OnLockGranted(flags) : E_UNEXPECTED;
    lock_ = 0;
    // An asynchronous request made while the lock was held is granted as soon as it is free.
    while (pending_async_lock_ != 0 && sink_ != nullptr) {
        const DWORD next = std::exchange(pending_async_lock_, 0);
        lock_ = next;
        (void)sink_->OnLockGranted(next);
        lock_ = 0;
    }
    flush_events();
    Release();
}

void TextStore::flush_events() {
    std::vector<StoreEvent> events = model_.take_events();
    if (!events.empty() && handler_) {
        handler_(std::move(events));
    }
}

STDMETHODIMP TextStore::RequestLock(DWORD flags, HRESULT* session_result) {
    if (session_result == nullptr) {
        return E_INVALIDARG;
    }
    if (sink_ == nullptr) {
        *session_result = E_FAIL;
        return E_UNEXPECTED;
    }
    if (lock_ != 0) {
        if ((flags & TS_LF_SYNC) != 0) {
            *session_result = TS_E_SYNCHRONOUS;
            return S_OK;
        }
        pending_async_lock_ = flags & TS_LF_READWRITE;
        *session_result = TS_S_ASYNC;
        return S_OK;
    }
    grant_lock(flags & (TS_LF_READWRITE), session_result);
    return S_OK;
}

STDMETHODIMP TextStore::GetStatus(TS_STATUS* status) {
    if (status == nullptr) {
        return E_INVALIDARG;
    }
    status->dwDynamicFlags = 0;
    status->dwStaticFlags = TS_SS_NOHIDDENTEXT;
    return S_OK;
}

// ---- Document ---------------------------------------------------------------------------------

STDMETHODIMP TextStore::QueryInsert(LONG start, LONG end, ULONG, LONG* out_start, LONG* out_end) {
    if (out_start == nullptr || out_end == nullptr || start < 0 || end < start) {
        return E_INVALIDARG;
    }
    const AcpRange range = model_.clamp({start, end});
    *out_start = range.start;
    *out_end = range.end;
    return S_OK;
}

STDMETHODIMP TextStore::GetSelection(ULONG index, ULONG count, TS_SELECTION_ACP* selection,
                                     ULONG* fetched) {
    if (selection == nullptr || fetched == nullptr) {
        return E_INVALIDARG;
    }
    if (!has_read_lock()) {
        return TS_E_NOLOCK;
    }
    *fetched = 0;
    if (count == 0 || (index != TS_DEFAULT_SELECTION && index != 0)) {
        return TS_E_NOSELECTION;
    }
    const AcpRange range = model_.selection();
    selection[0].acpStart = range.start;
    selection[0].acpEnd = range.end;
    selection[0].style.ase = TS_AE_END;
    selection[0].style.fInterimChar = FALSE;
    *fetched = 1;
    return S_OK;
}

STDMETHODIMP TextStore::SetSelection(ULONG count, const TS_SELECTION_ACP* selection) {
    if (!has_write_lock()) {
        return TS_E_NOLOCK;
    }
    if (count != 1 || selection == nullptr) {
        return E_INVALIDARG;
    }
    model_.set_selection({selection[0].acpStart, selection[0].acpEnd});
    return S_OK;
}

STDMETHODIMP TextStore::GetText(LONG start, LONG end, WCHAR* plain, ULONG plain_request,
                                ULONG* plain_returned, TS_RUNINFO* runs, ULONG run_request,
                                ULONG* run_returned, LONG* next) {
    if (plain_returned == nullptr || run_returned == nullptr || next == nullptr) {
        return E_INVALIDARG;
    }
    if (!has_read_lock()) {
        return TS_E_NOLOCK;
    }
    const LONG length = model_.length();
    if (end == -1) {
        end = length;
    }
    if (start < 0 || start > length || end < start || end > length) {
        return TS_E_INVALIDPOS;
    }
    const std::u16string_view slice = model_.text({start, end});
    const ULONG available = static_cast<ULONG>(slice.size());
    const ULONG copied = plain != nullptr ? std::min(plain_request, available) : 0;
    if (copied > 0) {
        std::copy_n(slice.data(), copied, reinterpret_cast<char16_t*>(plain));
    }
    *plain_returned = copied;
    *run_returned = 0;
    if (runs != nullptr && run_request > 0 && copied > 0) {
        runs[0].uCount = copied;
        runs[0].type = TS_RT_PLAIN;
        *run_returned = 1;
    }
    *next = start + static_cast<LONG>(copied);
    return S_OK;
}

STDMETHODIMP TextStore::SetText(DWORD, LONG start, LONG end, const WCHAR* text, ULONG count,
                                TS_TEXTCHANGE* change) {
    if (!has_write_lock()) {
        return TS_E_NOLOCK;
    }
    const LONG length = model_.length();
    if (start < 0 || start > length || end < start || end > length) {
        return TS_E_INVALIDPOS;
    }
    const AcpRange replaced = model_.replace(
        {start, end}, std::u16string_view(reinterpret_cast<const char16_t*>(text), count));
    if (change != nullptr) {
        change->acpStart = start;
        change->acpOldEnd = end;
        change->acpNewEnd = replaced.end;
    }
    return S_OK;
}

STDMETHODIMP TextStore::InsertTextAtSelection(DWORD flags, const WCHAR* text, ULONG count,
                                              LONG* out_start, LONG* out_end,
                                              TS_TEXTCHANGE* change) {
    if ((flags & TS_IAS_QUERYONLY) != 0) {
        if (!has_read_lock()) {
            return TS_E_NOLOCK;
        }
        const AcpRange selection = model_.selection();
        if (out_start != nullptr && out_end != nullptr) {
            *out_start = selection.start;
            *out_end = selection.end;
        }
        return S_OK;
    }
    if (!has_write_lock()) {
        return TS_E_NOLOCK;
    }
    const AcpRange before = model_.selection();
    const AcpRange inserted = model_.insert_at_selection(
        std::u16string_view(reinterpret_cast<const char16_t*>(text), count));
    if ((flags & TS_IAS_NOQUERY) == 0 && out_start != nullptr && out_end != nullptr) {
        *out_start = inserted.start;
        *out_end = inserted.end;
    }
    if (change != nullptr) {
        change->acpStart = before.start;
        change->acpOldEnd = before.end;
        change->acpNewEnd = inserted.end;
    }
    return S_OK;
}

STDMETHODIMP TextStore::GetFormattedText(LONG, LONG, IDataObject**) {
    return E_NOTIMPL;
}

STDMETHODIMP TextStore::GetEmbedded(LONG, REFGUID, REFIID, IUnknown**) {
    return E_NOTIMPL;
}

STDMETHODIMP TextStore::QueryInsertEmbedded(const GUID*, const FORMATETC*, BOOL* insertable) {
    if (insertable == nullptr) {
        return E_INVALIDARG;
    }
    *insertable = FALSE;
    return S_OK;
}

STDMETHODIMP TextStore::InsertEmbedded(DWORD, LONG, LONG, IDataObject*, TS_TEXTCHANGE*) {
    return E_NOTIMPL;
}

STDMETHODIMP TextStore::InsertEmbeddedAtSelection(DWORD, IDataObject*, LONG*, LONG*,
                                                  TS_TEXTCHANGE*) {
    return E_NOTIMPL;
}

// ---- Attributes (none are supported) ----------------------------------------------------------

STDMETHODIMP TextStore::RequestSupportedAttrs(DWORD, ULONG, const TS_ATTRID*) {
    return S_OK;
}

STDMETHODIMP TextStore::RequestAttrsAtPosition(LONG, ULONG, const TS_ATTRID*, DWORD) {
    return S_OK;
}

STDMETHODIMP TextStore::RequestAttrsTransitioningAtPosition(LONG, ULONG, const TS_ATTRID*, DWORD) {
    return S_OK;
}

STDMETHODIMP TextStore::FindNextAttrTransition(LONG, LONG, ULONG, const TS_ATTRID*, DWORD,
                                               LONG* next, BOOL* found, LONG* found_offset) {
    if (next == nullptr || found == nullptr || found_offset == nullptr) {
        return E_INVALIDARG;
    }
    *next = 0;
    *found = FALSE;
    *found_offset = 0;
    return S_OK;
}

STDMETHODIMP TextStore::RetrieveRequestedAttrs(ULONG, TS_ATTRVAL*, ULONG* fetched) {
    if (fetched == nullptr) {
        return E_INVALIDARG;
    }
    *fetched = 0;
    return S_OK;
}

// ---- Geometry ---------------------------------------------------------------------------------

STDMETHODIMP TextStore::GetEndACP(LONG* end) {
    if (end == nullptr) {
        return E_INVALIDARG;
    }
    if (!has_read_lock()) {
        return TS_E_NOLOCK;
    }
    *end = model_.length();
    return S_OK;
}

STDMETHODIMP TextStore::GetActiveView(TsViewCookie* view) {
    if (view == nullptr) {
        return E_INVALIDARG;
    }
    *view = kViewCookie;
    return S_OK;
}

STDMETHODIMP TextStore::GetACPFromPoint(TsViewCookie, const POINT*, DWORD, LONG* position) {
    if (position == nullptr) {
        return E_INVALIDARG;
    }
    if (!has_read_lock()) {
        return TS_E_NOLOCK;
    }
    *position = model_.selection().start;
    return S_OK;
}

STDMETHODIMP TextStore::GetTextExt(TsViewCookie, LONG, LONG, RECT* rect, BOOL* clipped) {
    if (rect == nullptr || clipped == nullptr) {
        return E_INVALIDARG;
    }
    if (!has_read_lock()) {
        return TS_E_NOLOCK;
    }
    // The application publishes one anchor (the preedit start while composing, else the caret), so
    // every range answers with it: the candidate window opens at its bottom-left.
    const PixelRect& caret = model_.caret_rect();
    POINT origin{caret.x, caret.y};
    POINT corner{caret.x + std::max(caret.width, 1), caret.y + caret.height};
    ClientToScreen(window_, &origin);
    ClientToScreen(window_, &corner);
    *rect = RECT{origin.x, origin.y, corner.x, corner.y};
    *clipped = FALSE;
    return S_OK;
}

STDMETHODIMP TextStore::GetScreenExt(TsViewCookie, RECT* rect) {
    if (rect == nullptr) {
        return E_INVALIDARG;
    }
    RECT client{};
    GetClientRect(window_, &client);
    POINT top_left{client.left, client.top};
    POINT bottom_right{client.right, client.bottom};
    ClientToScreen(window_, &top_left);
    ClientToScreen(window_, &bottom_right);
    *rect = RECT{top_left.x, top_left.y, bottom_right.x, bottom_right.y};
    return S_OK;
}

STDMETHODIMP TextStore::GetWnd(TsViewCookie, HWND* window) {
    if (window == nullptr) {
        return E_INVALIDARG;
    }
    *window = window_;
    return S_OK;
}

// ---- Composition ------------------------------------------------------------------------------

bool TextStore::read_range(ITfRange* range, AcpRange& out) const {
    if (range == nullptr) {
        return false;
    }
    ITfRangeACP* acp = nullptr;
    if (FAILED(range->QueryInterface(IID_ITfRangeACP, reinterpret_cast<void**>(&acp)))) {
        return false;
    }
    LONG start = 0;
    LONG count = 0;
    const bool ok = SUCCEEDED(acp->GetExtent(&start, &count));
    acp->Release();
    out = {start, start + count};
    return ok;
}

STDMETHODIMP TextStore::OnStartComposition(ITfCompositionView* view, BOOL* ok) {
    if (ok != nullptr) {
        *ok = TRUE;
    }
    ITfRange* range = nullptr;
    AcpRange extent;
    if (view != nullptr && SUCCEEDED(view->GetRange(&range))) {
        if (read_range(range, extent)) {
            model_.composition_started(extent);
        }
        range->Release();
    }
    if (lock_ == 0) {
        flush_events();
    }
    return S_OK;
}

STDMETHODIMP TextStore::OnUpdateComposition(ITfCompositionView*, ITfRange* range) {
    AcpRange extent;
    if (read_range(range, extent)) {
        model_.composition_updated(extent);
    }
    if (lock_ == 0) {
        flush_events();
    }
    return S_OK;
}

STDMETHODIMP TextStore::OnEndComposition(ITfCompositionView*) {
    model_.composition_ended();
    if (lock_ == 0) {
        flush_events();
    }
    return S_OK;
}

} // namespace tessera::hal::win32
