// SPDX-License-Identifier: MIT
//
// QR code encoding for the library's `QRCode` component and the TSX builtin `qrPath`
// (docs/specs/components/QRCode.md). The symbol is built by Project Nayuki's qrcodegen (MIT); this
// header keeps that type out of the public surface.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui {

// Error correction: the share of the symbol that may be damaged (about 7, 15, 25 and 30 %).
enum class QrLevel : std::uint8_t { Low, Medium, Quartile, High };

// The quiet zone the path keeps around the symbol, in modules (ISO/IEC 18004 asks for four).
inline constexpr int kQrQuietZone = 4;
// The side of the square `qr_path` draws in; a `Path` shows it with `viewBox="0 0 1000 1000"`.
inline constexpr int kQrViewBox = 1000;

struct QrMatrix {
    int size = 0;                      // modules per side, 21 to 177
    std::vector<std::uint8_t> modules; // row major, 1 = dark

    [[nodiscard]] bool dark(int x, int y) const {
        return modules[static_cast<std::size_t>(y * size + x)] != 0;
    }
};

// The symbol for `value` in the smallest version that holds it at `level` (the level is raised when
// that costs no extra version). Empty for an empty value and for one that no version holds.
[[nodiscard]] std::optional<QrMatrix> qr_encode(std::string_view value, QrLevel level);

// The dark modules as SVG path data in a `kQrViewBox` square, one rectangle per horizontal run, the
// quiet zone included. `level` is "L", "M", "Q" or "H"; anything else reads as "M". Empty when
// `qr_encode` is.
[[nodiscard]] std::string qr_path(std::string_view value, std::string_view level);

} // namespace tessera::ui
