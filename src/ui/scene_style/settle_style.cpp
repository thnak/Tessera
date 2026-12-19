// SPDX-License-Identifier: MIT

#include "tessera/ui/scene_style/settle_style.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

namespace tessera::ui::layout {
namespace {

struct StylePass {
    style::SceneStyleTree* tree = nullptr;
    const style::CompiledStyleSheet* sheet = nullptr;
};

style::ComputedStyle compute_style_of(void* context, const Node& node) {
    const auto* pass = static_cast<const StylePass*>(context);
    return pass->tree->compute(*pass->sheet, node);
}

} // namespace

void install_container_source(LayoutSettle& settle, style::SceneStyleTree& tree) {
    const ContainerBinding binding = settle.container_binding();
    if (binding.size == nullptr) {
        return;
    }
    tree.set_container_source(binding.size, binding.context);
}

void register_containers(LayoutSettle& settle, const Node& root, style::SceneStyleTree& tree,
                         const style::CompiledStyleSheet& sheet, bool tree_rebuilt) {
    StylePass pass{&tree, &sheet};
    ContainerSheet container;
    container.has_container_queries = sheet.has_container_queries();
    container.has_container_units = sheet.has_container_units();
    container.queries = sheet.container_queries();
    container.style_of = &compute_style_of;
    container.context = &pass;
    settle.register_containers(root, container, tree_rebuilt);
    // The gate may have opened or closed on this pass: the tree follows it (null when closed).
    const ContainerBinding binding = settle.container_binding();
    tree.set_container_source(binding.size, binding.context);
}

} // namespace tessera::ui::layout
