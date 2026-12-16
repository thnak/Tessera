// SPDX-License-Identifier: MIT

#include "parity_format.hpp"

#include <cmath>
#include <cstddef>

namespace tessera::layout_parity {

std::string quantize(float value) {
    if (std::isnan(value)) {
        return "nan";
    }
    if (std::isinf(value)) {
        return value < 0.0f ? "-inf" : "inf";
    }
    const long long scaled = std::llround(static_cast<double>(value) * 64.0);
    const bool negative = scaled < 0;
    const unsigned long long magnitude =
        static_cast<unsigned long long>(negative ? -scaled : scaled);
    std::string out = negative && magnitude != 0 ? "-" : "";
    out += std::to_string(magnitude / 64);
    const unsigned long long fraction = magnitude % 64;
    if (fraction != 0) {
        // 1/64 = 0.015625, so a fraction of n/64 is exactly six decimal digits.
        std::string digits = std::to_string(fraction * 15625ULL);
        digits.insert(0, 6 - digits.size(), '0');
        while (digits.back() == '0') {
            digits.pop_back();
        }
        out += '.';
        out += digits;
    }
    return out;
}

namespace {

char fit_letter(ui::layout::TextFit fit) {
    switch (fit) {
    case ui::layout::TextFit::Fits:
        return 'F';
    case ui::layout::TextFit::Overflows:
        return 'O';
    case ui::layout::TextFit::Unknown:
        break;
    }
    return 'U';
}

} // namespace

std::string format_boxes(const ui::layout::LayoutResult& result, std::string_view indent) {
    std::string out;
    for (const ui::layout::LayoutBox& box : result.boxes) {
        out += indent;
        out += std::to_string(box.id);
        out += ' ';
        out += quantize(box.bounds.x);
        out += ' ';
        out += quantize(box.bounds.y);
        out += ' ';
        out += quantize(box.bounds.width);
        out += ' ';
        out += quantize(box.bounds.height);
        out += " ins=";
        out += quantize(box.content_insets.left);
        out += ',';
        out += quantize(box.content_insets.top);
        out += ',';
        out += quantize(box.content_insets.right);
        out += ',';
        out += quantize(box.content_insets.bottom);
        out += " fit=";
        out += fit_letter(box.text_fit);
        out += '\n';
    }
    return out;
}

void Digest::add(std::string_view bytes) {
    for (const char c : bytes) {
        hash_ ^= static_cast<unsigned char>(c);
        hash_ *= 0x100000001b3ULL;
    }
}

std::string Digest::hex() const {
    std::uint64_t hash = hash_;
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(16, '0');
    for (std::size_t i = 0; i < 16; ++i) {
        out[15 - i] = kHex[hash & 0xFU];
        hash >>= 4U;
    }
    return out;
}

std::string digest_hex(std::string_view bytes) {
    Digest digest;
    digest.add(bytes);
    return digest.hex();
}

} // namespace tessera::layout_parity
