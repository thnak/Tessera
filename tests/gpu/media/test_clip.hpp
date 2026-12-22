// SPDX-License-Identifier: MIT
//
// The clips the playback tests decode (issue #1303, Windows), written at test time by the system's
// own encoders: H.264 and AAC in MP4, or MP3. None is committed.
//
// Every picture carries its number: eight bars in the upper half, dark for 0 and light for 1, the
// lowest bit on the left. The lower half is a flat color. Once a second, for 0.1 s, it turns white
// and a 1 kHz tone sounds, so an eye and an ear can check the sync too.

#pragma once

#include "tessera/rendering/gpu/quarter_turn.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tessera::testing::media {

struct ClipSpec {
    // Of the stored picture. With a turn, that is the upright one lying on its side, and the MP4
    // has the display matrix a phone writes.
    std::uint32_t width = 320;
    std::uint32_t height = 180;
    rendering::gpu::QuarterTurn turn = rendering::gpu::QuarterTurn::None;
    std::uint32_t frame_rate = 30;
    double seconds = 3.0;
    bool video = true;
    bool audio = true;
    // HEVC Main 10, which needs an encoder few machines have.
    bool ten_bit = false;
    // With `ten_bit`: the stream says BT.2020 and PQ. The numbers in it stay the same.
    bool pq = false;
};

inline constexpr std::uint32_t kClipSampleRate = 48000;
inline constexpr double kBeepSeconds = 0.1;

enum class ClipResult : std::uint8_t {
    Written,
    Unavailable, // this Windows has no Media Foundation or no encoder; the caller skips
    Failed,
};

// Writes an `.mp4`, `.m4a` or `.mp3` by the extension of `path`; a reason goes to the error stream.
[[nodiscard]] ClipResult write_test_clip(const std::string& path, const ClipSpec& spec);

// A stored luma plane turned upright, without padding.
struct UprightLuma {
    std::vector<std::uint8_t> bytes;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};
[[nodiscard]] UprightLuma upright_luma(const std::uint8_t* luma, std::size_t pitch,
                                       std::uint32_t width, std::uint32_t height,
                                       rendering::gpu::QuarterTurn turn);

// The number in a decoded luma plane of an upright clip picture.
[[nodiscard]] std::uint32_t picture_number(const std::uint8_t* luma, std::size_t pitch,
                                           std::uint32_t width, std::uint32_t height);

} // namespace tessera::testing::media
