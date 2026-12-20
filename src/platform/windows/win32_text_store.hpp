// SPDX-License-Identifier: MIT

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "win32_text_store_model.hpp"

#include <functional>
#include <msctf.h>
#include <textstor.h>
#include <vector>
#include <windows.h>

// The ITextStoreACP the focused text field exposes to Text Services Framework (issue #1894). TSF
// keyboards, Windows Vietnamese Telex among them, compose inside this document instead of drawing
// their own composition window; the document, selection and composition rules live in
// `TextStoreModel` and this class only speaks COM: lock arbitration, sink notifications and the
// ACP-to-screen geometry answers. Everything runs on the window's thread (a single-threaded
// apartment), so the lock state needs no atomics.

namespace tessera::hal::win32 {

using StoreEventHandler = std::function<void(std::vector<StoreEvent>&&)>;

class TextStore final : public ITextStoreACP, public ITfContextOwnerCompositionSink {
public:
    TextStore(HWND window, StoreEventHandler handler);

    TextStoreModel& model() {
        return model_;
    }

    // Application-side publishes: update the model, then tell the advised sink what moved.
    void publish_surrounding(std::string_view utf8, std::uint32_t cursor, std::uint32_t anchor);
    void publish_caret_rect(const PixelRect& rect);
    // The field lost focus: forget the document and any open composition.
    void reset();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITextStoreACP
    STDMETHODIMP AdviseSink(REFIID riid, IUnknown* unknown, DWORD mask) override;
    STDMETHODIMP UnadviseSink(IUnknown* unknown) override;
    STDMETHODIMP RequestLock(DWORD flags, HRESULT* session_result) override;
    STDMETHODIMP GetStatus(TS_STATUS* status) override;
    STDMETHODIMP QueryInsert(LONG start, LONG end, ULONG count, LONG* out_start,
                             LONG* out_end) override;
    STDMETHODIMP GetSelection(ULONG index, ULONG count, TS_SELECTION_ACP* selection,
                              ULONG* fetched) override;
    STDMETHODIMP SetSelection(ULONG count, const TS_SELECTION_ACP* selection) override;
    STDMETHODIMP GetText(LONG start, LONG end, WCHAR* plain, ULONG plain_request,
                         ULONG* plain_returned, TS_RUNINFO* runs, ULONG run_request,
                         ULONG* run_returned, LONG* next) override;
    STDMETHODIMP SetText(DWORD flags, LONG start, LONG end, const WCHAR* text, ULONG count,
                         TS_TEXTCHANGE* change) override;
    STDMETHODIMP GetFormattedText(LONG start, LONG end, IDataObject** data) override;
    STDMETHODIMP GetEmbedded(LONG position, REFGUID service, REFIID riid,
                             IUnknown** unknown) override;
    STDMETHODIMP QueryInsertEmbedded(const GUID* service, const FORMATETC* format,
                                     BOOL* insertable) override;
    STDMETHODIMP InsertEmbedded(DWORD flags, LONG start, LONG end, IDataObject* data,
                                TS_TEXTCHANGE* change) override;
    STDMETHODIMP InsertTextAtSelection(DWORD flags, const WCHAR* text, ULONG count, LONG* out_start,
                                       LONG* out_end, TS_TEXTCHANGE* change) override;
    STDMETHODIMP InsertEmbeddedAtSelection(DWORD flags, IDataObject* data, LONG* out_start,
                                           LONG* out_end, TS_TEXTCHANGE* change) override;
    STDMETHODIMP RequestSupportedAttrs(DWORD flags, ULONG count, const TS_ATTRID* filter) override;
    STDMETHODIMP RequestAttrsAtPosition(LONG position, ULONG count, const TS_ATTRID* filter,
                                        DWORD flags) override;
    STDMETHODIMP RequestAttrsTransitioningAtPosition(LONG position, ULONG count,
                                                     const TS_ATTRID* filter, DWORD flags) override;
    STDMETHODIMP FindNextAttrTransition(LONG start, LONG halt, ULONG count, const TS_ATTRID* filter,
                                        DWORD flags, LONG* next, BOOL* found,
                                        LONG* found_offset) override;
    STDMETHODIMP RetrieveRequestedAttrs(ULONG count, TS_ATTRVAL* values, ULONG* fetched) override;
    STDMETHODIMP GetEndACP(LONG* end) override;
    STDMETHODIMP GetActiveView(TsViewCookie* view) override;
    STDMETHODIMP GetACPFromPoint(TsViewCookie view, const POINT* point, DWORD flags,
                                 LONG* position) override;
    STDMETHODIMP GetTextExt(TsViewCookie view, LONG start, LONG end, RECT* rect,
                            BOOL* clipped) override;
    STDMETHODIMP GetScreenExt(TsViewCookie view, RECT* rect) override;
    STDMETHODIMP GetWnd(TsViewCookie view, HWND* window) override;

    // ITfContextOwnerCompositionSink
    STDMETHODIMP OnStartComposition(ITfCompositionView* view, BOOL* ok) override;
    STDMETHODIMP OnUpdateComposition(ITfCompositionView* view, ITfRange* range) override;
    STDMETHODIMP OnEndComposition(ITfCompositionView* view) override;

private:
    [[nodiscard]] bool has_read_lock() const {
        return (lock_ & TS_LF_READ) == TS_LF_READ;
    }
    [[nodiscard]] bool has_write_lock() const {
        return (lock_ & TS_LF_READWRITE) == TS_LF_READWRITE;
    }
    void grant_lock(DWORD flags, HRESULT* session_result);
    void flush_events();
    [[nodiscard]] bool read_range(ITfRange* range, AcpRange& out) const;

    LONG references_ = 1;
    HWND window_ = nullptr;
    StoreEventHandler handler_;
    TextStoreModel model_;
    ITextStoreACPSink* sink_ = nullptr;
    DWORD sink_mask_ = 0;
    DWORD lock_ = 0;
    DWORD pending_async_lock_ = 0;
};

} // namespace tessera::hal::win32
