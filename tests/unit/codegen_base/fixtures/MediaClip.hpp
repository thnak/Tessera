// SPDX-License-Identifier: MIT
// Developer class of the `MediaClip` fixture (ADR-040, #1301): `codegen_media_tsx_runtime_tests`
// compiles the base `codegen_media_tsx_emit` generates at build time.
#pragma once

#include "MediaClip.g.hpp"

namespace demo {

class MediaClip final : public gen::MediaClipBase<MediaClip> {
private:
    friend struct gen::MediaClipBase<MediaClip>;
};

} // namespace demo
