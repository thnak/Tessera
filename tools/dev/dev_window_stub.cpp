// SPDX-License-Identifier: MIT

#include "dev_window.hpp"

#include <iostream>

namespace tessera::dev {

int serve_window(DevOptions /*options*/, bool /*watch*/, const std::string& /*state_name*/) {
    std::cerr << "tessera_dev: this build has no app window host, so --window is not available\n";
    return 2;
}

} // namespace tessera::dev
