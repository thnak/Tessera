// SPDX-License-Identifier: MIT

// Baseline plus the whole spike: the front end, the evaluator and the scene build with its layout
// glue (the `Instance`), the caches and the service broker.

#include "genui_cache.hpp"
#include "genui_fixtures.hpp"
#include "genui_instance.hpp"
#include "genui_service.hpp"

#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    namespace gs = tessera::genui_spike;
    const std::string text = argc > 1 ? argv[1] : "";
    const auto style = gs::HostStyle::create({}, 320.0f, 240.0f);
    gs::CompileCache compiled(1 << 20);
    gs::StateCache states(1 << 20);
    gs::Host host(gs::repository_package(), style, compiled, states);
    gs::WakeReport report;
    auto instance = host.wake("a", text, gs::CompileOptions{}, gs::Instance::Options{}, report);
    std::printf("%d %zu\n", instance ? 1 : 0, instance ? instance->node_count() : 0);
    return 0;
}
