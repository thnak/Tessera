// SPDX-License-Identifier: MIT

#include "mf_error.hpp"

#include <cstdint>
#include <format>
#include <mferror.h>

namespace tessera::platform::windows {

using ui::media::MediaErrorCode;

namespace {

[[nodiscard]] MediaErrorCode error_code(HRESULT result) noexcept {
    if (is_device_loss(result)) {
        return MediaErrorCode::DeviceLost;
    }
    switch (result) {
    case HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND):
    case HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND):
    case HRESULT_FROM_WIN32(ERROR_INVALID_NAME):
    case HRESULT_FROM_WIN32(ERROR_BAD_NETPATH):
        return MediaErrorCode::SourceNotFound;
    case E_ACCESSDENIED:
    case HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION):
        return MediaErrorCode::PermissionDenied;
    case MF_E_UNSUPPORTED_BYTESTREAM_TYPE:
    case MF_E_INVALIDMEDIATYPE:
    case MF_E_UNSUPPORTED_FORMAT:
    case MF_E_UNSUPPORTED_REPRESENTATION:
    case MF_E_TOPO_CODEC_NOT_FOUND:
    case MF_E_TOPO_UNSUPPORTED:
    case MF_E_NO_MORE_TYPES:
    case MF_E_INVALIDSTREAMNUMBER:
    case MF_E_UNSUPPORTED_D3D_TYPE:
        return MediaErrorCode::UnsupportedFormat;
    default:
        return MediaErrorCode::DecodeFailed;
    }
}

} // namespace

bool is_device_loss(HRESULT result) noexcept {
    return result == DXGI_ERROR_DEVICE_REMOVED || result == DXGI_ERROR_DEVICE_RESET ||
           result == DXGI_ERROR_DEVICE_HUNG || result == DXGI_ERROR_NOT_FOUND ||
           result == DXGI_ERROR_DRIVER_INTERNAL_ERROR ||
           result == MF_E_DXGI_DEVICE_NOT_INITIALIZED || result == MF_E_DXGI_NEW_VIDEO_DEVICE;
}

ui::media::MediaError media_error(HRESULT result, const char* doing) {
    return {error_code(result), std::format("Media Foundation failed {} (0x{:08X})", doing,
                                            static_cast<std::uint32_t>(result))};
}

} // namespace tessera::platform::windows
