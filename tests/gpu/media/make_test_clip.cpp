// SPDX-License-Identifier: MIT
//
// Writes a playback test clip (test_clip.hpp): make_test_clip OUT.mp4 [seconds [width height]].
// Exits 0 with a skip line on a Windows without the encoders.

#include "tessera/testing/err_stream.hpp"
#include "test_clip.hpp"

#include <cstdint>
#include <cstdlib>

int main(int argc, char** argv) {
    namespace media = tessera::testing::media;
    if (argc != 2 && argc != 3 && argc != 5) {
        tessera::testing::err() << "usage: make_test_clip OUT.mp4 [seconds [width height]]\n";
        return 2;
    }
    media::ClipSpec spec;
    if (argc >= 3) {
        spec.seconds = std::atof(argv[2]);
    }
    if (argc == 5) {
        spec.width = static_cast<std::uint32_t>(std::atoi(argv[3]));
        spec.height = static_cast<std::uint32_t>(std::atoi(argv[4]));
    }
    switch (media::write_test_clip(argv[1], spec)) {
    case media::ClipResult::Written:
        return 0;
    case media::ClipResult::Unavailable:
        tessera::testing::out() << "make_test_clip: skipped (no encoder)\n";
        return 0;
    case media::ClipResult::Failed:
        break;
    }
    return 1;
}
