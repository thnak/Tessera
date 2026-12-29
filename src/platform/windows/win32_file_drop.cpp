// SPDX-License-Identifier: MIT

#include "win32_file_drop.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

// WIN32_LEAN_AND_MEAN leaves these out of <windows.h>.
#include <ole2.h>
#include <shellapi.h>

namespace tessera::hal::detail {
namespace {

constexpr UINT kDefaultDpi = 96;

FORMATETC file_list_format() {
    return {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
}

bool offers_files(IDataObject* data) {
    FORMATETC format = file_list_format();
    return data != nullptr && data->QueryGetData(&format) == S_OK;
}

// UTF-8 of one path, or empty when it is not valid UTF-16.
std::string to_utf8(std::wstring_view wide) {
    const int size = static_cast<int>(wide.size());
    const int needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), size,
                                           nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), size, out.data(), needed,
                            nullptr, nullptr) != needed) {
        return {};
    }
    return out;
}

// Reads at most kMaxDropFiles names; the others are only counted.
ui::FileList read_files(IDataObject* data) {
    ui::FileList files;
    FORMATETC format = file_list_format();
    STGMEDIUM medium{};
    if (data == nullptr || FAILED(data->GetData(&format, &medium))) {
        return files;
    }
    if (medium.tymed == TYMED_HGLOBAL && medium.hGlobal != nullptr) {
        const auto drop = reinterpret_cast<HDROP>(medium.hGlobal);
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0);
        std::array<wchar_t, ui::kMaxDropPathBytes + 1> buffer{};
        for (UINT index = 0; index < count; ++index) {
            if (index >= ui::kMaxDropFiles) {
                files.rejected += count - index;
                break;
            }
            // A UTF-16 unit is at least one UTF-8 byte, so a longer name can never fit.
            const UINT length = DragQueryFileW(drop, index, nullptr, 0);
            if (length == 0 || length > ui::kMaxDropPathBytes ||
                DragQueryFileW(drop, index, buffer.data(), static_cast<UINT>(buffer.size())) !=
                    length) {
                ++files.rejected;
                continue;
            }
            ui::add_dropped_path(files, to_utf8({buffer.data(), length}));
        }
    }
    ReleaseStgMedium(&medium);
    return files;
}

} // namespace

class Win32DropTarget final : public IDropTarget {
public:
    explicit Win32DropTarget(HWND window)
        : window_(window) {}

    void set_queue(ui::InputQueue* queue) {
        queue_ = queue;
    }

    // Ends the drag: OLE reported the leave, or will not report it because the target is revoked.
    void cancel() {
        leave();
        files_ = false;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (object == nullptr) {
            return E_POINTER;
        }
        if (id == IID_IUnknown || id == IID_IDropTarget) {
            *object = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&references_));
    }

    ULONG STDMETHODCALLTYPE Release() override {
        const LONG left = InterlockedDecrement(&references_);
        if (left == 0) {
            delete this;
        }
        return static_cast<ULONG>(left);
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD /*keys*/, POINTL point,
                                        DWORD* effect) override {
        files_ = offers_files(data);
        move(point, effect);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragOver(DWORD /*keys*/, POINTL point, DWORD* effect) override {
        move(point, effect);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragLeave() override {
        cancel();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD /*keys*/, POINTL point,
                                   DWORD* effect) override {
        if (effect == nullptr) {
            cancel();
            return E_POINTER;
        }
        const bool accepted = files_ && (*effect & DROPEFFECT_COPY) != 0;
        ui::FileList files = accepted ? read_files(data) : ui::FileList{};
        if (files.empty() || queue_ == nullptr) {
            *effect = DROPEFFECT_NONE;
            cancel();
            return S_OK;
        }
        *effect = DROPEFFECT_COPY;
        const std::uint32_t token = queue_->stage_files(std::move(files));
        push(ui::InputEventType::FileDrop, point, token);
        over_ = false;
        files_ = false;
        return S_OK;
    }

private:
    // Only COM's Release destroys the target.
    ~Win32DropTarget() = default;

    void move(POINTL point, DWORD* effect) {
        if (effect == nullptr) {
            return;
        }
        // Only a copy: the application gets paths, and the source keeps its files.
        if (!files_ || (*effect & DROPEFFECT_COPY) == 0 || queue_ == nullptr) {
            // The drag goes on: a released modifier key may offer a copy again.
            *effect = DROPEFFECT_NONE;
            leave();
            return;
        }
        *effect = DROPEFFECT_COPY;
        over_ = true;
        push(ui::InputEventType::FileDragMove, point, 0);
    }

    void leave() {
        if (over_) {
            push(ui::InputEventType::FileDragLeave, {}, 0);
        }
        over_ = false;
    }

    // `point` is in screen pixels; the event carries logical client coordinates.
    void push(ui::InputEventType type, POINTL point, std::uint32_t files_token) const {
        if (queue_ == nullptr) {
            return;
        }
        POINT client{point.x, point.y};
        ScreenToClient(window_, &client);
        const UINT dpi = GetDpiForWindow(window_);
        const float scale =
            static_cast<float>(dpi == 0 ? kDefaultDpi : dpi) / static_cast<float>(kDefaultDpi);
        ui::InputEvent event;
        event.type = type;
        event.x = static_cast<float>(client.x) / scale;
        event.y = static_cast<float>(client.y) / scale;
        event.device_id = files_token;
        queue_->push(event);
    }

    HWND window_;
    ui::InputQueue* queue_ = nullptr;
    LONG references_ = 1;
    bool files_ = false; // the current drag offers files
    bool over_ = false;  // a move was queued, so a leave is owed
};

Win32FileDrop::~Win32FileDrop() {
    // detach() ran on the owning thread. A foreign-thread window destructor cannot revoke, so the
    // target stays with the leaked window and only loses its queue.
    set_queue(nullptr);
}

void Win32FileDrop::set_queue(ui::InputQueue* queue) {
    queue_ = queue;
    if (target_ != nullptr) {
        target_->set_queue(queue);
    }
}

void Win32FileDrop::set_enabled(HWND window, bool enabled) {
    if (!enabled) {
        revoke();
        return;
    }
    if (window == nullptr || window_ != nullptr) {
        return;
    }
    if (!ole_) {
        // Fails with RPC_E_CHANGED_MODE on a multithreaded-apartment thread.
        ole_ = SUCCEEDED(OleInitialize(nullptr));
        if (!ole_) {
            return;
        }
    }
    if (target_ == nullptr) {
        target_ = new Win32DropTarget(window);
        target_->set_queue(queue_);
    }
    if (SUCCEEDED(RegisterDragDrop(window, target_))) {
        window_ = window;
    }
}

void Win32FileDrop::revoke() {
    if (window_ == nullptr) {
        return;
    }
    RevokeDragDrop(window_);
    window_ = nullptr;
    target_->cancel();
}

void Win32FileDrop::detach() {
    revoke();
    if (target_ != nullptr) {
        target_->set_queue(nullptr);
        target_->Release();
        target_ = nullptr;
    }
    if (ole_) {
        OleUninitialize();
        ole_ = false;
    }
}

} // namespace tessera::hal::detail
