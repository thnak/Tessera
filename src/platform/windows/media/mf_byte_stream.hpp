// SPDX-License-Identifier: MIT
//
// The `IMFByteStream` over the app's network client (issue #1303): Media Foundation parses and
// decodes, and every byte it reads comes from a `MediaByteSource`. Read-only and seekable.

#pragma once

#include "mf_api.hpp"
#include "tessera/ui/media/media_byte_source.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <wrl/client.h>
#include <wrl/implements.h>

namespace tessera::platform::windows {

class MfByteStream final
    : public Microsoft::WRL::RuntimeClass<
          Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMFByteStream> {
public:
    MfByteStream(const MfApi& api, std::shared_ptr<ui::media::MediaByteSource> bytes)
        : api_(api),
          bytes_(std::move(bytes)) {}

    // Asks the source for its length and waits for the answer: decode thread only. A source that
    // cannot be opened still gives a stream; its `error()` says why.
    [[nodiscard]] static std::expected<Microsoft::WRL::ComPtr<MfByteStream>, HRESULT>
    open(const MfApi& api, std::shared_ptr<ui::media::MediaByteSource> bytes);

    // The first thing that went wrong on the network. Media Foundation only knows that a read
    // failed.
    [[nodiscard]] std::optional<ui::media::MediaError> error() const;

    // --- IMFByteStream -------------------------------------------------------------------------
    IFACEMETHODIMP GetCapabilities(DWORD* capabilities) override;
    IFACEMETHODIMP GetLength(QWORD* length) override;
    IFACEMETHODIMP SetLength(QWORD length) override;
    IFACEMETHODIMP GetCurrentPosition(QWORD* position) override;
    IFACEMETHODIMP SetCurrentPosition(QWORD position) override;
    IFACEMETHODIMP IsEndOfStream(BOOL* end) override;
    IFACEMETHODIMP Read(BYTE* out, ULONG size, ULONG* read) override;
    IFACEMETHODIMP BeginRead(BYTE* out, ULONG size, IMFAsyncCallback* callback,
                             IUnknown* state) override;
    IFACEMETHODIMP EndRead(IMFAsyncResult* result, ULONG* read) override;
    IFACEMETHODIMP Write(const BYTE* data, ULONG size, ULONG* written) override;
    IFACEMETHODIMP BeginWrite(const BYTE* data, ULONG size, IMFAsyncCallback* callback,
                              IUnknown* state) override;
    IFACEMETHODIMP EndWrite(IMFAsyncResult* result, ULONG* written) override;
    IFACEMETHODIMP Seek(MFBYTESTREAM_SEEK_ORIGIN origin, LONGLONG offset, DWORD flags,
                        QWORD* position) override;
    IFACEMETHODIMP Flush() override;
    IFACEMETHODIMP Close() override;

private:
    // Takes the next `size` bytes: returns where they start and moves the position past them.
    [[nodiscard]] std::uint64_t claim(ULONG size);
    // Copies a finished read; `read` is what arrived.
    [[nodiscard]] HRESULT finish(const ui::media::MediaByteSource::ReadResult& result, BYTE* out,
                                 ULONG size, ULONG& read);

    const MfApi& api_;
    std::shared_ptr<ui::media::MediaByteSource> bytes_;
    mutable std::mutex mutex_;
    std::uint64_t length_ = 0;
    std::uint64_t position_ = 0;
    std::optional<ui::media::MediaError> error_;
};

} // namespace tessera::platform::windows
