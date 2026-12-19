// SPDX-License-Identifier: MIT

// The generated header declarations of `<CustomElement>` bindings (issue #1432): host/frame
// members, per-site node pointers, dynamic-site holders (registry/manifest borrows and the
// lifecycle helpers) and the public mount/update/unmount/sync API.

#include "emit_custom_elements.hpp"

namespace tessera::compiler::codegen::internal {

void emit_custom_element_declarations(CppWriter& writer,
                                      const std::vector<CustomElementSite>& sites) {
    if (sites.empty()) {
        return;
    }
    const bool dynamic = custom_elements_have_dynamic(sites);
    writer.line(
        "// Custom native elements (docs/specs/custom-elements-v1.md): mounted through the");
    writer.line("// app's ElementSceneHost; the node pointers are captured in build(), the sinks");
    writer.line("// dispatch manifest events and generic input to the generated handlers.");
    writer.line("tessera::element::ElementSceneHost* element_host_ = nullptr;");
    writer.line("tessera::element::FrameInfo element_frame_ = {};");
    for (const CustomElementSite& site : sites) {
        if (!site.in_template) {
            writer.line("tessera::ui::Node* " + site.node_field + " = nullptr;");
        }
    }
    if (dynamic) {
        writer.line(
            "// Dynamic sites (conditional branches and list items) attach later, so the base");
        writer.line("// keeps the borrowed registry/manifests from mount_elements() for them.");
        writer.line("const tessera::element::ElementRegistry* element_registry_ = nullptr;");
        writer.line("std::span<const tessera::element::ElementManifest> element_manifests_{};");
        writer.line("[[nodiscard]] const tessera::element::ElementManifest* element_manifest_("
                    "std::string_view id) const;");
        writer.line("[[nodiscard]] bool element_apply_site_(tessera::ui::Node* node, "
                    "std::string_view id,");
        writer.line("    const tessera::element::PropertyBag& props, "
                    "const tessera::element::FrameInfo& frame,");
        writer.line("    bool active);");
        writer.line("void element_park_site_(tessera::ui::Node* node);");
        writer.line("void element_detach_site_(tessera::ui::Node* node);");
        writer.line("[[nodiscard]] bool element_sync_all_(const tessera::element::FrameInfo& "
                    "frame);");
    }
    writer.line(
        "// Mount every CustomElement node of the current tree into `host` (manifest ids are");
    writer.line(
        "// resolved in `manifests`), install the custom-event and input sinks, and send the");
    writer.line("// initial props, frame facts and resize. Returns false when any site failed.");
    writer.line("[[nodiscard]] bool mount_elements("
                "tessera::element::ElementSceneHost& host,");
    writer.line("    const tessera::element::ElementRegistry& registry,");
    writer.line("    std::span<const tessera::element::ElementManifest> manifests,");
    writer.line("    const tessera::element::FrameInfo& frame = {});");
    writer.line(
        "// Refresh the mount frame facts, forward the current props and pixel scale to every");
    writer.line("// hosted element, and return false never: element failures stay on the host.");
    writer.line("void update_elements(const tessera::element::FrameInfo& frame = {});");
    writer.line(
        "// Detach every hosted element before its node is destroyed, clear the sinks and forget");
    writer.line("// the host. Idempotent; safe when mount_elements never ran.");
    writer.line("void unmount_elements();");
    writer.line("[[nodiscard]] tessera::element::ElementSceneHost* elements_host() noexcept {");
    ++writer.indent;
    writer.line("return element_host_;");
    --writer.indent;
    writer.line("}");
    writer.line("[[nodiscard]] const tessera::element::ElementSceneHost* elements_host() const "
                "noexcept {");
    ++writer.indent;
    writer.line("return element_host_;");
    --writer.indent;
    writer.line("}");
    writer.line(
        "// Re-send every site's prop bag after apply_state(); no-op before mount_elements.");
    writer.line("void sync_elements();");
    writer.line("// The two ElementSceneHost sink dispatch methods (generated per node/site).");
    writer.line("void dispatch_custom_element_event("
                "tessera::ui::Node& node, const tessera::element::EmittedEvent& event);");
    writer.line("void dispatch_input_event(tessera::ui::Node& node, "
                "const tessera::element::ElementEvent& event);");
    for (const CustomElementSite& site : sites) {
        if (!site.in_template) {
            writer.line("[[nodiscard]] tessera::element::PropertyBag " + site.props_field + "();");
        }
    }
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal
