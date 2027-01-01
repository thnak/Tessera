// SPDX-License-Identifier: MIT
//
// The refresh rate a display really runs at under Windows Dynamic Refresh Rate (DRR). With DRR on,
// `EnumDisplaySettings` answers the virtualized rate (60 Hz on a 180 Hz signal), and a pacer fed
// that number holds the app to 60 presents per second although the swapchain can present faster.

#pragma once

#include <cstdint>

namespace tessera::hal {

// `signal_numerator / signal_denominator` is the active path's vertical sync rate, used only when
// `boost_enabled` says the path runs DRR and the signal is faster than `reported_hz`. Anything else
// keeps `reported_hz`, so a display without DRR reads as it always did.
[[nodiscard]] double dynamic_refresh_hz(double reported_hz, bool boost_enabled,
                                        std::uint32_t signal_numerator,
                                        std::uint32_t signal_denominator) noexcept;

// `reported_hz` corrected for DRR on the display named `gdi_device_name` (`\\.\DISPLAY1`). Returns
// `reported_hz` when the OS is older than Windows 11 or the display cannot be found.
[[nodiscard]] double query_win32_refresh_hz(const wchar_t* gdi_device_name,
                                            double reported_hz) noexcept;

} // namespace tessera::hal
