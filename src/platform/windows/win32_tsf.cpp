// SPDX-License-Identifier: MIT

#include "win32_tsf.hpp"

#include <objbase.h>
#include <utility>

namespace tessera::hal::win32 {
namespace {

template<typename T> void release(T*& pointer) {
    if (pointer != nullptr) {
        pointer->Release();
        pointer = nullptr;
    }
}

} // namespace

TsfSession::~TsfSession() {
    shutdown();
}

bool TsfSession::initialize(HWND window, StoreEventHandler handler) {
    if (available()) {
        return true;
    }
    // TSF needs a single-threaded apartment on the window's thread. A thread already in another
    // apartment model cannot host it; the IMM32 path stays in charge then.
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com)) {
        return false;
    }
    owns_com_ = true;
    window_ = window;

    TextStore* store = new TextStore(window, std::move(handler));
    TfEditCookie edit_cookie = TF_INVALID_EDIT_COOKIE;
    bool ok =
        SUCCEEDED(CoCreateInstance(CLSID_TF_ThreadMgr, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_ITfThreadMgr, reinterpret_cast<void**>(&thread_manager_))) &&
        SUCCEEDED(thread_manager_->Activate(&client_)) &&
        SUCCEEDED(thread_manager_->CreateDocumentMgr(&document_)) &&
        SUCCEEDED(thread_manager_->CreateDocumentMgr(&disabled_)) &&
        SUCCEEDED(document_->CreateContext(client_, 0, static_cast<ITextStoreACP*>(store),
                                           &context_, &edit_cookie)) &&
        SUCCEEDED(document_->Push(context_));
    if (!ok) {
        store->Release();
        shutdown();
        return false;
    }
    store_ = store; // the reference from `new` is the session's; TSF holds its own
    ITfDocumentMgr* previous = nullptr;
    // Until a field is focused the window is bound to the empty document: no composition.
    if (SUCCEEDED(thread_manager_->AssociateFocus(window_, disabled_, &previous))) {
        release(previous);
    }
    return true;
}

void TsfSession::shutdown() {
    if (thread_manager_ != nullptr && window_ != nullptr) {
        ITfDocumentMgr* previous = nullptr;
        if (SUCCEEDED(thread_manager_->AssociateFocus(window_, nullptr, &previous))) {
            release(previous);
        }
    }
    if (document_ != nullptr) {
        document_->Pop(TF_POPF_ALL);
    }
    release(context_);
    release(document_);
    release(disabled_);
    if (thread_manager_ != nullptr) {
        thread_manager_->Deactivate();
    }
    release(thread_manager_);
    if (store_ != nullptr) {
        store_->reset();
        release(store_);
    }
    if (owns_com_) {
        CoUninitialize();
        owns_com_ = false;
    }
    active_ = false;
}

void TsfSession::set_active(bool active) {
    if (!available() || active == active_) {
        return;
    }
    active_ = active;
    ITfDocumentMgr* target = active ? document_ : disabled_;
    ITfDocumentMgr* previous = nullptr;
    if (SUCCEEDED(thread_manager_->AssociateFocus(window_, target, &previous))) {
        release(previous);
    }
    thread_manager_->SetFocus(target);
    if (!active) {
        store_->reset();
    }
}

void TsfSession::publish_surrounding(std::string_view utf8, std::uint32_t cursor,
                                     std::uint32_t anchor) {
    if (available()) {
        store_->publish_surrounding(utf8, cursor, anchor);
    }
}

void TsfSession::publish_caret_rect(const PixelRect& rect) {
    if (available()) {
        store_->publish_caret_rect(rect);
    }
}

} // namespace tessera::hal::win32
