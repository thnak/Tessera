// SPDX-License-Identifier: MIT

// tessera_dev: the dev session without an app's C++ (dev_cli.cpp).

#include "tessera/dev/run.hpp"

int main(int argc, char** argv) {
    return tessera::dev::run_cli(argc, argv, {});
}
