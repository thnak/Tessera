// SPDX-License-Identifier: MIT

// Stands in for a CLI test on platforms without `system()` (see tessera_skip_without_subprocess).

#include "tessera/testing/err_stream.hpp"

int main() {
    tessera::testing::out() << "skipped: this platform cannot start a subprocess\n";
    return 0;
}
