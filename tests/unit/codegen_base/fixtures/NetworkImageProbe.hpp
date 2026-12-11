// SPDX-License-Identifier: MIT
// Developer class of the `NetworkImageProbe` fixture (ADR-040, #1300): a literal https `Image` and
// a dynamic `src` from state, compiled from TSX by `codegen_image_tsx_emit` and driven by
// `codegen_image_remote_runtime_tests`.
#pragma once

#include "NetworkImageProbe.g.hpp"

namespace demo {

class NetworkImageProbe final : public gen::NetworkImageProbeBase<NetworkImageProbe> {
private:
    friend struct gen::NetworkImageProbeBase<NetworkImageProbe>;
};

} // namespace demo
