// SPDX-License-Identifier: MIT
// Developer class of the `MediaProbe` fixture (ADR-040, #1301): `codegen_media_tsx_runtime_tests`
// compiles the base `codegen_media_tsx_emit` generates at build time.
#pragma once

#include "MediaProbe.g.hpp"

namespace demo {

class MediaProbe final : public gen::MediaProbeBase<MediaProbe> {
private:
    friend struct gen::MediaProbeBase<MediaProbe>;
};

} // namespace demo
