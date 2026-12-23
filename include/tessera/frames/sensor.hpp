// SPDX-License-Identifier: MIT
//
// What a grey or Bayer sample is (docs/design/gpu/frame-conversion.md, issue #1836): the layout a
// source declares, so the GPU conversion stage converts it or refuses it, never guesses.

#pragma once

#include <cstddef>
#include <cstdint>

namespace tessera::frames {

// The colour filter of the top-left 2x2 block, read left to right, top to bottom.
enum class CfaPattern : std::uint8_t { Rggb, Bggr, Grbg, Gbrg };

enum class SamplePacking : std::uint8_t {
    LsbAligned, // one sample per 8- or 16-bit word, value in the low bits
    MsbAligned, // one sample per word, value in the high bits
    Packed,     // GenICam PFNC "p" forms: 10 or 12 bits back to back, lowest bit first
};

// How a grey or Bayer sample is stored. Zeros mean the plain case: the full width of the word,
// black at 0 and white at the largest value of the depth.
struct SensorInfo {
    std::uint8_t bit_depth = 0;
    CfaPattern cfa = CfaPattern::Rggb;
    SamplePacking packing = SamplePacking::LsbAligned;
    std::uint16_t black_level = 0;
    std::uint16_t white_level = 0;
};

} // namespace tessera::frames
