// SPDX-License-Identifier: MIT

#include "mf_byte_stream.hpp"

#include <algorithm>
#include <cstring>
#include <future>
#include <mferror.h>

namespace tessera::platform::windows {
namespace {

using Microsoft::WRL::ComPtr;
using ui::media::MediaByteSource;

// What an asynchronous read leaves for its `EndRead`.
MIDL_INTERFACE("3d0b8a5e-6a55-4d6c-9f3a-5a1f6f1f7c21") IReadOperation : public IUnknown {
    virtual ULONG STDMETHODCALLTYPE BytesRead() = 0;
};

class ReadOperation final
    : public Microsoft::WRL::RuntimeClass<
          Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IReadOperation> {
public:
    IFACEMETHODIMP_(ULONG) BytesRead() override {
        return bytes;
    }
    ULONG bytes = 0;
};

} // namespace

std::expected<ComPtr<MfByteStream>, HRESULT>
MfByteStream::open(const MfApi& api, std::shared_ptr<MediaByteSource> bytes) {
    ComPtr<MfByteStream> stream = Microsoft::WRL::Make<MfByteStream>(api, bytes);
    if (stream == nullptr) {
        return std::unexpected(E_OUTOFMEMORY);
    }
    auto answer = std::make_shared<std::promise<MediaByteSource::InfoResult>>();
    std::future<MediaByteSource::InfoResult> pending = answer->get_future();
    bytes->open([answer](MediaByteSource::InfoResult info) { answer->set_value(std::move(info)); });
    MediaByteSource::InfoResult info = pending.get();
    if (info) {
        stream->length_ = info->length;
    } else {
        stream->error_ = std::move(info.error());
    }
    return stream;
}

std::optional<ui::media::MediaError> MfByteStream::error() const {
    const std::lock_guard lock(mutex_);
    return error_;
}

std::uint64_t MfByteStream::claim(ULONG size) {
    const std::lock_guard lock(mutex_);
    const std::uint64_t offset = position_;
    position_ = std::max(position_, std::min(length_, position_ + size));
    return offset;
}

HRESULT MfByteStream::finish(const MediaByteSource::ReadResult& result, BYTE* out, ULONG size,
                             ULONG& read) {
    if (!result) {
        const std::lock_guard lock(mutex_);
        if (!error_) {
            error_ = result.error();
        }
        read = 0;
        return E_FAIL;
    }
    read = static_cast<ULONG>(std::min<std::size_t>(result->size(), size));
    std::memcpy(out, result->data(), read);
    return S_OK;
}

IFACEMETHODIMP MfByteStream::GetCapabilities(DWORD* capabilities) {
    if (capabilities == nullptr) {
        return E_POINTER;
    }
    *capabilities = MFBYTESTREAM_IS_READABLE | MFBYTESTREAM_IS_SEEKABLE | MFBYTESTREAM_IS_REMOTE;
    return S_OK;
}

IFACEMETHODIMP MfByteStream::GetLength(QWORD* length) {
    if (length == nullptr) {
        return E_POINTER;
    }
    const std::lock_guard lock(mutex_);
    *length = length_;
    return S_OK;
}

IFACEMETHODIMP MfByteStream::SetLength(QWORD) {
    return E_NOTIMPL;
}

IFACEMETHODIMP MfByteStream::GetCurrentPosition(QWORD* position) {
    if (position == nullptr) {
        return E_POINTER;
    }
    const std::lock_guard lock(mutex_);
    *position = position_;
    return S_OK;
}

IFACEMETHODIMP MfByteStream::SetCurrentPosition(QWORD position) {
    const std::lock_guard lock(mutex_);
    position_ = position;
    return S_OK;
}

IFACEMETHODIMP MfByteStream::IsEndOfStream(BOOL* end) {
    if (end == nullptr) {
        return E_POINTER;
    }
    const std::lock_guard lock(mutex_);
    *end = position_ >= length_ ? TRUE : FALSE;
    return S_OK;
}

IFACEMETHODIMP MfByteStream::Read(BYTE* out, ULONG size, ULONG* read) {
    if (out == nullptr || read == nullptr) {
        return E_POINTER;
    }
    auto answer = std::make_shared<std::promise<MediaByteSource::ReadResult>>();
    std::future<MediaByteSource::ReadResult> pending = answer->get_future();
    bytes_->read(claim(size), size, [answer](MediaByteSource::ReadResult result) {
        answer->set_value(std::move(result));
    });
    return finish(pending.get(), out, size, *read);
}

IFACEMETHODIMP MfByteStream::BeginRead(BYTE* out, ULONG size, IMFAsyncCallback* callback,
                                       IUnknown* state) {
    if (out == nullptr || callback == nullptr) {
        return E_POINTER;
    }
    ComPtr<ReadOperation> operation = Microsoft::WRL::Make<ReadOperation>();
    ComPtr<IMFAsyncResult> result;
    if (operation == nullptr) {
        return E_OUTOFMEMORY;
    }
    if (const HRESULT made = api_.create_async_result(operation.Get(), callback, state, &result);
        FAILED(made)) {
        return made;
    }
    bytes_->read(claim(size), size,
                 [self = ComPtr<MfByteStream>(this), operation, result, out,
                  size](const MediaByteSource::ReadResult& bytes) {
                     (void)result->SetStatus(self->finish(bytes, out, size, operation->bytes));
                     // Runs the callback on a Media Foundation thread, not on this one.
                     (void)self->api_.invoke_callback(result.Get());
                 });
    return S_OK;
}

IFACEMETHODIMP MfByteStream::EndRead(IMFAsyncResult* result, ULONG* read) {
    if (result == nullptr || read == nullptr) {
        return E_POINTER;
    }
    ComPtr<IUnknown> object;
    ComPtr<IReadOperation> operation;
    HRESULT status = result->GetObject(&object);
    if (SUCCEEDED(status)) {
        status = object.As(&operation);
    }
    if (FAILED(status)) {
        return status;
    }
    *read = operation->BytesRead();
    return result->GetStatus();
}

IFACEMETHODIMP MfByteStream::Write(const BYTE*, ULONG, ULONG*) {
    return E_NOTIMPL;
}

IFACEMETHODIMP MfByteStream::BeginWrite(const BYTE*, ULONG, IMFAsyncCallback*, IUnknown*) {
    return E_NOTIMPL;
}

IFACEMETHODIMP MfByteStream::EndWrite(IMFAsyncResult*, ULONG*) {
    return E_NOTIMPL;
}

IFACEMETHODIMP MfByteStream::Seek(MFBYTESTREAM_SEEK_ORIGIN origin, LONGLONG offset, DWORD,
                                  QWORD* position) {
    const std::lock_guard lock(mutex_);
    const auto base = origin == msoCurrent ? static_cast<LONGLONG>(position_) : 0LL;
    if (offset < -base) {
        return E_INVALIDARG;
    }
    position_ = static_cast<std::uint64_t>(base + offset);
    if (position != nullptr) {
        *position = position_;
    }
    return S_OK;
}

IFACEMETHODIMP MfByteStream::Flush() {
    return S_OK;
}

IFACEMETHODIMP MfByteStream::Close() {
    return S_OK; // the session owns the source and may open it again
}

} // namespace tessera::platform::windows
