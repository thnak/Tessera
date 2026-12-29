// SPDX-License-Identifier: MIT

#include "qrcodegen.hpp"
#include "tessera/ui/qr/qr_code.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>

namespace tessera::ui {
namespace {

// Version 40 capacities per level (L, M, Q, H). Checked before encoding, so the encoder never
// reaches its `data_too_long` throw (the web build does not catch exceptions).
constexpr std::array<std::size_t, 4> kNumericCapacity = {7089, 5596, 3993, 3057};
constexpr std::array<std::size_t, 4> kAlphanumericCapacity = {4296, 3391, 2420, 1852};
constexpr std::array<std::size_t, 4> kByteCapacity = {2953, 2331, 1663, 1273};

[[nodiscard]] bool fits(const std::string& text, QrLevel level) {
    const auto index = static_cast<std::size_t>(level);
    if (qrcodegen::QrSegment::isNumeric(text.c_str())) {
        return text.size() <= kNumericCapacity[index];
    }
    if (qrcodegen::QrSegment::isAlphanumeric(text.c_str())) {
        return text.size() <= kAlphanumericCapacity[index];
    }
    return text.size() <= kByteCapacity[index];
}

[[nodiscard]] qrcodegen::QrCode::Ecc ecc_of(QrLevel level) {
    switch (level) {
    case QrLevel::Low:
        return qrcodegen::QrCode::Ecc::LOW;
    case QrLevel::Medium:
        return qrcodegen::QrCode::Ecc::MEDIUM;
    case QrLevel::Quartile:
        return qrcodegen::QrCode::Ecc::QUARTILE;
    case QrLevel::High:
        return qrcodegen::QrCode::Ecc::HIGH;
    }
    return qrcodegen::QrCode::Ecc::MEDIUM;
}

void append_number(std::string& out, double value) {
    std::array<char, 24> buffer{};
    // Hundredths of a view box unit: finer than a device pixel at any size the box is drawn.
    const double rounded = std::round(value * 100.0) / 100.0;
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), rounded);
    out.append(buffer.data(), result.ptr);
}

} // namespace

std::optional<QrMatrix> qr_encode(std::string_view value, QrLevel level) {
    if (value.empty() || value.size() > kNumericCapacity[0]) {
        return std::nullopt;
    }
    const std::string text(value);
    // The text segments are C strings, so a value holding NUL is encoded as bytes.
    const bool binary = text.find('\0') != std::string::npos;
    if (binary ? text.size() > kByteCapacity[static_cast<std::size_t>(level)]
               : !fits(text, level)) {
        return std::nullopt;
    }
    const qrcodegen::QrCode code =
        binary ? qrcodegen::QrCode::encodeBinary(
                     std::vector<std::uint8_t>(text.begin(), text.end()), ecc_of(level))
               : qrcodegen::QrCode::encodeText(text.c_str(), ecc_of(level));
    QrMatrix matrix;
    matrix.size = code.getSize();
    matrix.modules.reserve(static_cast<std::size_t>(matrix.size) *
                           static_cast<std::size_t>(matrix.size));
    for (int y = 0; y < matrix.size; ++y) {
        for (int x = 0; x < matrix.size; ++x) {
            matrix.modules.push_back(code.getModule(x, y) ? 1 : 0);
        }
    }
    return matrix;
}

std::string qr_path(std::string_view value, std::string_view level) {
    const QrLevel ecc = level == "L"   ? QrLevel::Low
                        : level == "Q" ? QrLevel::Quartile
                        : level == "H" ? QrLevel::High
                                       : QrLevel::Medium;
    const std::optional<QrMatrix> matrix = qr_encode(value, ecc);
    if (!matrix) {
        return {};
    }
    const double unit =
        static_cast<double>(kQrViewBox) / static_cast<double>(matrix->size + 2 * kQrQuietZone);
    const auto at = [unit](int module) {
        return static_cast<double>(module + kQrQuietZone) * unit;
    };
    std::string path;
    for (int y = 0; y < matrix->size; ++y) {
        for (int x = 0; x < matrix->size;) {
            if (!matrix->dark(x, y)) {
                ++x;
                continue;
            }
            int end = x + 1;
            while (end < matrix->size && matrix->dark(end, y)) {
                ++end;
            }
            path += 'M';
            append_number(path, at(x));
            path += ' ';
            append_number(path, at(y));
            path += 'H';
            append_number(path, at(end));
            path += 'V';
            append_number(path, at(y + 1));
            path += 'H';
            append_number(path, at(x));
            path += 'Z';
            x = end;
        }
    }
    return path;
}

} // namespace tessera::ui
