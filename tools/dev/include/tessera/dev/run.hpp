// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/dev/app.hpp"
#include "tessera/dev/bridge.hpp"

// The command line of a dev binary: `tessera_dev` itself (no app) and each `<app>_dev`, whose
// generated `main` passes the app's composition root and service bridge.
namespace tessera::dev {

struct Program {
    AppFactory make_app = nullptr;
    bridge::Register register_bridges = nullptr;
    const char* project = nullptr; // the folder used when the command line names none
};

int run_cli(int argc, char** argv, const Program& program);

} // namespace tessera::dev
