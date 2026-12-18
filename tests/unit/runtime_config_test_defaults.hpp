// SPDX-License-Identifier: MIT

// The documented runtime-config defaults (docs/specs/runtime-config-v1.md section 3), written out
// positionally in RuntimeConfig struct order: the drift guard between the header and the spec.
// Shared test data kept out of `runtime_config_tests.cpp` so its unit stays inside the size limit.

#pragma once

#include "tessera/runtime/config.hpp"

namespace runtime_config_test {

constexpr tessera::RuntimeConfig kDocumentedDefaults{60.0,
                                                     0,
                                                     tessera::VsyncMode::On,
                                                     tessera::RefreshMode::Auto,
                                                     0,
                                                     tessera::FramePacing::Auto,
                                                     2,
                                                     false,
                                                     250.0,
                                                     5,
                                                     1.0f,
                                                     true,
                                                     tessera::PowerPolicy::Adaptive,
                                                     true,
                                                     0.6f,
                                                     0.0,
                                                     true,
                                                     false,
                                                     0,
                                                     tessera::ResizeMode::Adaptive,
                                                     16.0,
                                                     16.0,
                                                     1,
                                                     4,
                                                     0,
                                                     1,
                                                     4096,
                                                     2.0,
                                                     false,
                                                     tessera::DirtyMode::Auto,
                                                     true,
                                                     16,
                                                     0.6f,
                                                     64,
                                                     32,
                                                     64,
                                                     2,
                                                     true,
                                                     0.0625f,
                                                     false,
                                                     64.0f,
                                                     4,
                                                     4'000'000,
                                                     true};

} // namespace runtime_config_test
