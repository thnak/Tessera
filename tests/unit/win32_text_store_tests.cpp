// SPDX-License-Identifier: MIT
//
// The COM half of the TSF text store (issue #1894): lock arbitration, sink notifications and the
// document calls an IME makes inside a lock, driven through a fake ITextStoreACPSink so no IME or
// real TSF session is needed. The document rules themselves are in win32_text_store_model_tests.

#include "win32_tsf.hpp"

#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace tessera::hal::win32;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "win32_text_store: " << message << "\n";
    }
    return condition;
}

class FakeSink final : public ITextStoreACPSink {
public:
    std::function<void(DWORD)> on_lock;
    int text_changes = 0;
    int selection_changes = 0;
    int layout_changes = 0;
    TS_TEXTCHANGE last_change{};

    STDMETHODIMP QueryInterface(REFIID riid, void** object) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITextStoreACPSink)) {
            *object = static_cast<ITextStoreACPSink*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(++references);
    }
    STDMETHODIMP_(ULONG) Release() override {
        return static_cast<ULONG>(--references);
    }
    STDMETHODIMP OnTextChange(DWORD, const TS_TEXTCHANGE* change) override {
        ++text_changes;
        last_change = *change;
        return S_OK;
    }
    STDMETHODIMP OnSelectionChange() override {
        ++selection_changes;
        return S_OK;
    }
    STDMETHODIMP OnLayoutChange(TsLayoutCode, TsViewCookie) override {
        ++layout_changes;
        return S_OK;
    }
    STDMETHODIMP OnStatusChange(DWORD) override {
        return S_OK;
    }
    STDMETHODIMP OnAttrsChange(LONG, LONG, ULONG, const TS_ATTRID*) override {
        return S_OK;
    }
    STDMETHODIMP OnLockGranted(DWORD flags) override {
        if (on_lock) {
            on_lock(flags);
        }
        return S_OK;
    }
    STDMETHODIMP OnStartEditTransaction() override {
        return S_OK;
    }
    STDMETHODIMP OnEndEditTransaction() override {
        return S_OK;
    }

    long references = 1;
};

struct Fixture {
    std::vector<StoreEvent> events;
    FakeSink sink;
    TextStore* store = nullptr;

    Fixture() {
        store = new TextStore(nullptr, [this](std::vector<StoreEvent>&& batch) {
            for (StoreEvent& event : batch) {
                events.push_back(std::move(event));
            }
        });
        store->AdviseSink(IID_ITextStoreACPSink, static_cast<ITextStoreACPSink*>(&sink),
                          TS_AS_TEXT_CHANGE | TS_AS_SEL_CHANGE | TS_AS_LAYOUT_CHANGE);
    }
    ~Fixture() {
        store->UnadviseSink(static_cast<ITextStoreACPSink*>(&sink));
        store->Release();
    }
};

bool lock_rules() {
    Fixture f;
    TS_SELECTION_ACP selection{};
    ULONG fetched = 0;
    bool ok =
        expect(f.store->GetSelection(TS_DEFAULT_SELECTION, 1, &selection, &fetched) == TS_E_NOLOCK,
               "reading without a lock is refused");
    HRESULT session = E_FAIL;
    bool nested_sync_refused = false;
    bool async_queued = false;
    int grants = 0;
    f.sink.on_lock = [&](DWORD) {
        ++grants;
        if (grants > 1) {
            return;
        }
        HRESULT inner = S_OK;
        f.store->RequestLock(TS_LF_READ | TS_LF_SYNC, &inner);
        nested_sync_refused = inner == TS_E_SYNCHRONOUS;
        inner = S_OK;
        f.store->RequestLock(TS_LF_READ, &inner);
        async_queued = inner == TS_S_ASYNC;
    };
    f.store->RequestLock(TS_LF_READ | TS_LF_SYNC, &session);
    return ok && expect(nested_sync_refused, "a synchronous request inside a lock is refused") &&
           expect(async_queued, "an asynchronous request inside a lock is queued") &&
           expect(grants == 2, "the queued request is granted once the lock is free");
}

bool composition_through_the_lock() {
    Fixture f;
    f.store->publish_surrounding("ab", 1, 1);
    HRESULT session = E_FAIL;
    f.sink.on_lock = [&](DWORD) {
        LONG start = 0;
        LONG end = 0;
        TS_TEXTCHANGE change{};
        f.store->InsertTextAtSelection(0, L"x", 1, &start, &end, &change);
        f.store->model().composition_started({start, end});
    };
    f.store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session);
    bool ok = expect(
        f.events.size() == 2 && f.events[0].kind == StoreEvent::Kind::CompositionStart &&
            f.events[1].kind == StoreEvent::Kind::CompositionUpdate && f.events[1].text == u"x",
        "the lock release flushes start and update");
    f.events.clear();

    f.sink.on_lock = [&](DWORD) {
        TS_TEXTCHANGE change{};
        f.store->SetText(0, 1, 2, L"\u00E2", 1, &change);
        f.store->OnEndComposition(nullptr);
    };
    f.store->RequestLock(TS_LF_READWRITE | TS_LF_SYNC, &session);
    ok = ok && expect(f.events.size() == 2 && f.events[0].kind == StoreEvent::Kind::Commit &&
                          f.events[0].text == u"\u00E2" &&
                          f.events[1].kind == StoreEvent::Kind::CompositionEnd,
                      "end of composition commits the range text");

    f.sink.on_lock = [&](DWORD) {
        WCHAR buffer[8]{};
        ULONG got = 0;
        ULONG runs = 0;
        LONG next = 0;
        TS_RUNINFO run{};
        const HRESULT result = f.store->GetText(0, -1, buffer, 8, &got, &run, 1, &runs, &next);
        ok = ok && expect(result == S_OK && got == 3 && std::wstring(buffer, got) == L"a\u00E2b" &&
                              runs == 1 && next == 3,
                          "GetText returns the whole document");
    };
    f.store->RequestLock(TS_LF_READ | TS_LF_SYNC, &session);
    return ok;
}

bool application_publishes_notify_the_sink() {
    Fixture f;
    f.store->publish_surrounding("abc", 3, 3);
    bool ok = expect(f.sink.text_changes == 1 && f.sink.last_change.acpNewEnd == 3 &&
                         f.sink.selection_changes == 1,
                     "a new document raises text and selection change");
    f.store->publish_surrounding("abc", 3, 3);
    ok = ok && expect(f.sink.text_changes == 1, "an identical publish is silent");
    f.store->publish_surrounding("abc", 1, 1);
    ok = ok && expect(f.sink.text_changes == 1 && f.sink.selection_changes == 2,
                      "a moved caret raises only the selection change");
    f.store->publish_caret_rect({10, 20, 1, 16});
    f.store->publish_caret_rect({10, 20, 1, 16});
    return ok && expect(f.sink.layout_changes == 1, "a moved caret rect raises one layout change");
}

bool session_attaches() {
    const HWND window = CreateWindowExW(0, L"STATIC", L"tsf", WS_OVERLAPPED, 0, 0, 100, 100,
                                        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (window == nullptr) {
        std::cerr << "win32_text_store: no window, skipping the session check\n";
        return true;
    }
    bool ok = true;
    {
        TsfSession session;
        if (!session.initialize(window, [](std::vector<StoreEvent>&&) {})) {
            std::cerr << "win32_text_store: TSF unavailable here, skipping the session check\n";
        } else {
            session.set_active(true);
            session.publish_surrounding("ab", 2, 2);
            session.publish_caret_rect({1, 2, 1, 16});
            ok = expect(session.active(), "the session follows the field focus");
            session.set_active(false);
            ok = ok && expect(!session.active(), "and releases it");
        }
    }
    DestroyWindow(window);
    return ok;
}

} // namespace

int main() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool ok = lock_rules() && composition_through_the_lock() &&
                    application_publishes_notify_the_sink() && session_attaches();
    CoUninitialize();
    return ok ? 0 : 1;
}
