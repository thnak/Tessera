// SPDX-License-Identifier: MIT

#pragma once

#include "win32_text_store.hpp"

#include <string_view>

// Owns a window's Text Services Framework session (issue #1894): the thread manager, the document
// manager holding the text store's context, and a second empty document manager that disables
// text services while no text field has focus. Everything is best-effort: when COM or TSF is
// unavailable `available()` stays false and the window keeps the IMM32 translation as its fallback.

namespace tessera::hal::win32 {

class TsfSession {
public:
    TsfSession() = default;
    ~TsfSession();
    TsfSession(const TsfSession&) = delete;
    TsfSession& operator=(const TsfSession&) = delete;

    // Creates the managers and the store for `window`. `handler` receives the events the store
    // produces. Returns false (leaving the session unavailable) when TSF cannot be used.
    bool initialize(HWND window, StoreEventHandler handler);
    void shutdown();
    [[nodiscard]] bool available() const {
        return store_ != nullptr;
    }

    // A text field gained or lost focus: moves TSF's focus onto the store's document or onto the
    // empty one.
    void set_active(bool active);
    [[nodiscard]] bool active() const {
        return active_;
    }

    void publish_surrounding(std::string_view utf8, std::uint32_t cursor, std::uint32_t anchor);
    void publish_caret_rect(const PixelRect& rect);

private:
    HWND window_ = nullptr;
    ITfThreadMgr* thread_manager_ = nullptr;
    ITfDocumentMgr* document_ = nullptr;
    ITfDocumentMgr* disabled_ = nullptr;
    ITfContext* context_ = nullptr;
    TextStore* store_ = nullptr;
    TfClientId client_ = TF_CLIENTID_NULL;
    bool active_ = false;
    bool owns_com_ = false;
};

} // namespace tessera::hal::win32
