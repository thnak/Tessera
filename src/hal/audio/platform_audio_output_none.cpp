// SPDX-License-Identifier: MIT

#include "tessera/hal/platform_audio_output.hpp"

namespace tessera::hal {

std::unique_ptr<AudioOutput> create_audio_output() {
    return nullptr;
}

} // namespace tessera::hal
