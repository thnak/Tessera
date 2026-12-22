// SPDX-License-Identifier: MIT

#include "Sample.hpp"

// The generated base checks its bindings where it fills the core's slot table, in its constructor,
// so creating the component is the test (ADR-149; the default base checks in build()).
demo::Sample make_core_sample() {
    return demo::Sample{};
}
