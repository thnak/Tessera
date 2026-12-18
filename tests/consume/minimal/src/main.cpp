// SPDX-License-Identifier: MIT
//
// Headless check of the consumed app: build the generated component into a scene node, attach a
// scheduler, run mount/unmount, and assert the root has children. No GPU or window is needed, so
// the same executable runs in the installed-package, FetchContent, vcpkg and Conan lanes.
#include "App.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <iostream>

int main() {
    tessera::ui::Node root{900};
    minimal::App app;
    app.build(root);
    app.mount();
    tessera::ui::UpdateScheduler scheduler;
    app.attach_scheduler(scheduler);
    const std::size_t children = root.children().size();
    app.unmount();
    if (children == 0) {
        std::cerr << "consume_minimal_app: generated component built no nodes\n";
        return 1;
    }
    std::cout << "consume_minimal_app: ok (" << children << " node(s))\n";
    return 0;
}
