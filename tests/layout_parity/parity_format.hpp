// SPDX-License-Identifier: MIT
//
// Text form of a layout result for the layout parity corpus (ADR-143 slice 1). Every number is
// printed from a quantized integer (sixty-fourths of a pixel), never through printf or iostream
// float formatting, so a snapshot is byte-identical on every compiler and platform.

#pragma once

#include "tessera/ui/layout/layout_engine.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::layout_parity {

// `value` rounded to 1/64 and printed exactly with no trailing zeros ("12", "12.5", "-0.015625").
// Non-finite values print as "nan", "inf" or "-inf".
[[nodiscard]] std::string quantize(float value);

// One box per line: "<id> <x> <y> <w> <h> ins=<l>,<t>,<r>,<b> fit=<U|F|O>", in result order.
[[nodiscard]] std::string format_boxes(const ui::layout::LayoutResult& result,
                                       std::string_view indent = "  ");

// FNV-1a 64 over bytes, as 16 lowercase hex digits. Used for digests of long outputs.
class Digest {
public:
    void add(std::string_view bytes);
    [[nodiscard]] std::string hex() const;

private:
    std::uint64_t hash_ = 0xcbf29ce484222325ULL;
};

[[nodiscard]] std::string digest_hex(std::string_view bytes);

} // namespace tessera::layout_parity
