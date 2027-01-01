// SPDX-License-Identifier: MIT

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif

#include "window_refresh_win.hpp"

#include <array>
#include <cwchar>
#include <windows.h>

namespace tessera::hal {
namespace {

// Newer than some SDKs: QDC_VIRTUAL_REFRESH_RATE_AWARE and DISPLAYCONFIG_PATH_BOOST_REFRESH_RATE.
constexpr UINT32 kQueryRefreshRateAware = 0x00000040;
constexpr UINT32 kPathBoostRefreshRate = 0x00000010;
// Fixed storage: a display query runs on the window thread and must not allocate. A desktop with
// more active paths than this keeps the reported rate.
constexpr UINT32 kMaxPaths = 16;
constexpr UINT32 kMaxModes = 64;

bool is_source(const DISPLAYCONFIG_PATH_INFO& path, const wchar_t* gdi_device_name) noexcept {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
    name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    name.header.size = sizeof(name);
    name.header.adapterId = path.sourceInfo.adapterId;
    name.header.id = path.sourceInfo.id;
    return DisplayConfigGetDeviceInfo(&name.header) == ERROR_SUCCESS &&
           std::wcscmp(name.viewGdiDeviceName, gdi_device_name) == 0;
}

} // namespace

double dynamic_refresh_hz(double reported_hz, bool boost_enabled, std::uint32_t signal_numerator,
                          std::uint32_t signal_denominator) noexcept {
    if (!boost_enabled || signal_denominator == 0) {
        return reported_hz;
    }
    const double signal_hz =
        static_cast<double>(signal_numerator) / static_cast<double>(signal_denominator);
    return signal_hz > reported_hz ? signal_hz : reported_hz;
}

double query_win32_refresh_hz(const wchar_t* gdi_device_name, double reported_hz) noexcept {
    std::array<DISPLAYCONFIG_PATH_INFO, kMaxPaths> paths{};
    std::array<DISPLAYCONFIG_MODE_INFO, kMaxModes> modes{};
    UINT32 path_count = kMaxPaths;
    UINT32 mode_count = kMaxModes;
    // Windows 10 rejects the flag, which leaves the reported rate: it has no DRR to correct.
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS | kQueryRefreshRateAware, &path_count,
                           paths.data(), &mode_count, modes.data(), nullptr) != ERROR_SUCCESS) {
        return reported_hz;
    }
    for (UINT32 i = 0; i < path_count; ++i) {
        const DISPLAYCONFIG_PATH_INFO& path = paths[i];
        const UINT32 mode = path.targetInfo.modeInfoIdx;
        if (mode >= mode_count || modes[mode].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_TARGET ||
            !is_source(path, gdi_device_name)) {
            continue;
        }
        const DISPLAYCONFIG_RATIONAL& rate = modes[mode].targetMode.targetVideoSignalInfo.vSyncFreq;
        return dynamic_refresh_hz(reported_hz, (path.flags & kPathBoostRefreshRate) != 0,
                                  rate.Numerator, rate.Denominator);
    }
    return reported_hz;
}

} // namespace tessera::hal
