// SPDX-License-Identifier: MIT

// Generated lifecycle of dynamic `<CustomElement>` sites (issue #1432): conditional branches and
// list-template items mount/unmount/park as they enter and leave the live tree. All three public
// sync entry points funnel through `element_sync_all_`: each site is active only while its node
// exists and every enclosing conditional branch is attached; an active site is registered (same
// id = update, different id = a fresh instance) and resized, an inactive hosted site is parked,
// and rows removed from a list either park (keyed parking) or detach before their node dies.

#include "emit_custom_elements.hpp"
#include "emit_dynamic.hpp"
#include "emit_events.hpp"
#include "emit_virtual.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

struct ListSites {
    const ListTemplate* list = nullptr;
    std::vector<const CustomElementSite*> sites;
};

std::vector<ListSites> collect_list_sites(const std::vector<CustomElementSite>& sites,
                                          const DynamicPlan& plan) {
    std::vector<ListSites> groups;
    for (const ListTemplate& list : plan.lists) {
        ListSites group;
        group.list = &list;
        for (const CustomElementSite& site : sites) {
            if (site.in_template && site.template_ordinal == list.ordinal) {
                group.sites.push_back(&site);
            }
        }
        if (!group.sites.empty()) {
            groups.push_back(std::move(group));
        }
    }
    return groups;
}

std::string active_expression(const CustomElementSite& site, const std::string& item_record) {
    std::vector<std::string> parts;
    for (const unsigned branch : site.outer_branches) {
        parts.push_back("this->branch_" + std::to_string(branch) + "_node_ != nullptr");
    }
    if (!item_record.empty()) {
        for (const unsigned branch : site.item_branches) {
            parts.push_back(item_record + ".branch_" + std::to_string(branch) + "_node != nullptr");
        }
    }
    if (parts.empty()) {
        return "true";
    }
    std::string out;
    for (const std::string& part : parts) {
        if (!out.empty()) {
            out += " && ";
        }
        out += part;
    }
    return out;
}

std::string element_id_text(const CustomElementSite& site) {
    return literal_text(ir::LiteralValue{site.element_id});
}

void emit_sync_all(CppWriter& writer, const ir::Component& component,
                   const std::vector<CustomElementSite>& sites, const DynamicPlan& plan) {
    const std::vector<ListSites> groups = collect_list_sites(sites, plan);
    writer.open("bool " + component.name +
                "::element_sync_all_(const tessera::element::FrameInfo& frame)");
    writer.line("if (element_host_ == nullptr) {");
    ++writer.indent;
    writer.line("return true;");
    --writer.indent;
    writer.line("}");
    writer.line("bool ok = true;");
    for (const CustomElementSite& site : sites) {
        if (site.in_template) {
            continue;
        }
        const std::string node = "this->" + site.node_field;
        writer.open("if (" + node + " != nullptr)");
        writer.line("ok = element_apply_site_(" + node + ", " + element_id_text(site) + ", " +
                    site.props_field + "(), frame, " + active_expression(site, std::string()) +
                    ") && ok;");
        writer.close("");
    }
    for (const ListSites& group : groups) {
        const ListTemplate& list = *group.list;
        const std::string table = item_table_prefix(list);
        writer.open("for (auto& tessera_item : " + table + "_items_)");
        for (const CustomElementSite* site : group.sites) {
            writer.open("if (tessera_item." + site->node_field + " != nullptr)");
            writer.line("ok = element_apply_site_(tessera_item." + site->node_field + ", " +
                        element_id_text(*site) + ", tessera_item." + site->props_field +
                        ", frame, " + active_expression(*site, "tessera_item") + ") && ok;");
            writer.close("");
        }
        writer.close("");
        if (list.presence) {
            writer.open("for (auto& tessera_row : list_" + std::to_string(list.ordinal) +
                        "_exiting_)");
            for (const CustomElementSite* site : group.sites) {
                writer.open("if (tessera_row.item." + site->node_field + " != nullptr)");
                writer.line("ok = element_apply_site_(tessera_row.item." + site->node_field + ", " +
                            element_id_text(*site) + ", tessera_row.item." + site->props_field +
                            ", frame, " + active_expression(*site, "tessera_row.item") +
                            ") && ok;");
                writer.close("");
            }
            writer.close("");
        }
    }
    writer.line("return ok;");
    writer.close("");
    writer.line("");
}

void emit_unmount(CppWriter& writer, const ir::Component& component,
                  const std::vector<CustomElementSite>& sites, const DynamicPlan& plan) {
    const std::vector<ListSites> groups = collect_list_sites(sites, plan);
    writer.open("void " + component.name + "::unmount_elements()");
    writer.line("if (element_host_ == nullptr) {");
    ++writer.indent;
    writer.line("return;");
    --writer.indent;
    writer.line("}");
    for (const CustomElementSite& site : sites) {
        if (site.in_template) {
            continue;
        }
        writer.open("if (this->" + site.node_field + " != nullptr)");
        writer.line("element_detach_site_(this->" + site.node_field + ");");
        writer.line("this->" + site.node_field + " = nullptr;");
        writer.close("");
    }
    for (const ListSites& group : groups) {
        const ListTemplate& list = *group.list;
        const std::string table = item_table_prefix(list);
        writer.open("for (auto& tessera_item : " + table + "_items_)");
        for (const CustomElementSite* site : group.sites) {
            writer.line("element_detach_site_(tessera_item." + site->node_field + ");");
        }
        writer.close("");
        if (list.presence) {
            writer.open("for (auto& tessera_row : list_" + std::to_string(list.ordinal) +
                        "_exiting_)");
            for (const CustomElementSite* site : group.sites) {
                writer.line("element_detach_site_(tessera_row.item." + site->node_field + ");");
            }
            writer.close("");
        }
        if (list_parks_rows(list)) {
            writer.open(table + "_parked_.for_each_mut([&](Parked_" + std::to_string(list.ordinal) +
                        "& tessera_row) {");
            writer.line("tessera_row.release_elements();");
            writer.close("});");
        }
    }
    writer.line("element_host_->set_custom_event_sink({});");
    writer.line("element_host_->set_input_event_sink({});");
    writer.line("element_host_ = nullptr;");
    writer.line("element_registry_ = nullptr;");
    writer.line("element_manifests_ = {};");
    writer.close("");
    writer.line("");
}

} // namespace

bool emit_custom_element_dynamic_lifecycle(CppWriter& writer, const ir::Component& component,
                                           const std::vector<CustomElementSite>& sites,
                                           const DynamicPlan& plan, const ir::IrModule& module,
                                           std::string& error) {
    (void)module;
    (void)error;
    writer.open("const tessera::element::ElementManifest* " + component.name +
                "::element_manifest_(std::string_view id) const");
    writer.open("for (const tessera::element::ElementManifest& candidate : "
                "element_manifests_)");
    writer.line("if (candidate.id == id) {");
    ++writer.indent;
    writer.line("return &candidate;");
    --writer.indent;
    writer.line("}");
    writer.close("");
    writer.line("return nullptr;");
    writer.close("");
    writer.line("");
    writer.open("bool " + component.name +
                "::element_apply_site_(tessera::ui::Node* node, std::string_view id, "
                "const tessera::element::PropertyBag& props, "
                "const tessera::element::FrameInfo& frame, bool active)");
    writer.line("if (element_host_ == nullptr || node == nullptr) {");
    ++writer.indent;
    writer.line("return true;");
    --writer.indent;
    writer.line("}");
    writer.line("if (element_registry_ == nullptr) {");
    ++writer.indent;
    writer.line("return false;");
    --writer.indent;
    writer.line("}");
    writer.line("const tessera::element::ElementManifest* manifest = element_manifest_(id);");
    writer.line("if (manifest == nullptr) {");
    ++writer.indent;
    writer.line("return false;");
    --writer.indent;
    writer.line("}");
    writer.line("if (!active) {");
    ++writer.indent;
    writer.line("if (element_host_->hosts(*node)) {");
    ++writer.indent;
    writer.line("(void)element_host_->park(*node);");
    --writer.indent;
    writer.line("}");
    writer.line("return true;");
    --writer.indent;
    writer.line("}");
    writer.line("if (element_host_->hosts(*node)) {");
    ++writer.indent;
    writer.line("(void)element_host_->unpark(*node);");
    --writer.indent;
    writer.line("}");
    writer.line("if (!element_host_->register_element(*node, *element_registry_, *manifest, "
                "props, frame)) {");
    ++writer.indent;
    writer.line("return false;");
    --writer.indent;
    writer.line("}");
    writer.line("if (!element_host_->resize(*node, frame.scale)) {");
    ++writer.indent;
    writer.line("return false;");
    --writer.indent;
    writer.line("}");
    writer.line("return true;");
    writer.close("");
    writer.line("");
    writer.open("void " + component.name + "::element_park_site_(tessera::ui::Node* node)");
    writer.line("if (element_host_ == nullptr || node == nullptr) {");
    ++writer.indent;
    writer.line("return;");
    --writer.indent;
    writer.line("}");
    writer.line("if (element_host_->hosts(*node)) {");
    ++writer.indent;
    writer.line("(void)element_host_->park(*node);");
    --writer.indent;
    writer.line("}");
    writer.close("");
    writer.line("");
    writer.open("void " + component.name + "::element_detach_site_(tessera::ui::Node* node)");
    writer.line("if (element_host_ == nullptr || node == nullptr) {");
    ++writer.indent;
    writer.line("return;");
    --writer.indent;
    writer.line("}");
    writer.line("if (element_host_->hosts(*node)) {");
    ++writer.indent;
    writer.line("(void)element_host_->detach(*node);");
    --writer.indent;
    writer.line("}");
    writer.close("");
    writer.line("");
    emit_sync_all(writer, component, sites, plan);

    writer.open("bool " + component.name +
                "::mount_elements("
                "tessera::element::ElementSceneHost& host, "
                "const tessera::element::ElementRegistry& registry, "
                "std::span<const tessera::element::ElementManifest> manifests, "
                "const tessera::element::FrameInfo& frame)");
    writer.line("if (element_host_ != nullptr) {");
    ++writer.indent;
    writer.line("return element_host_ == &host;");
    --writer.indent;
    writer.line("}");
    writer.line("element_host_ = &host;");
    writer.line("element_registry_ = &registry;");
    writer.line("element_manifests_ = manifests;");
    writer.line("element_frame_ = frame;");
    writer.line("host.set_custom_event_sink([this](tessera::element::ElementSceneHost&, "
                "tessera::ui::Node& node, const tessera::element::EmittedEvent& event) {");
    ++writer.indent;
    writer.line("this->dispatch_custom_element_event(node, event);");
    --writer.indent;
    writer.line("});");
    writer.line("host.set_input_event_sink([this](tessera::element::ElementSceneHost&, "
                "tessera::ui::Node& node, const tessera::element::ElementEvent& event) {");
    ++writer.indent;
    writer.line("this->dispatch_input_event(node, event);");
    --writer.indent;
    writer.line("});");
    writer.line("bool ok = element_sync_all_(frame);");
    for (const CustomElementSite& site : sites) {
        if (!site.in_template && site.outer_branches.empty()) {
            writer.line("if (this->" + site.node_field + " == nullptr) { ok = false; }");
        }
    }
    writer.line("return ok;");
    writer.close("");
    writer.line("");
    writer.open("void " + component.name +
                "::update_elements(const tessera::element::FrameInfo& frame)");
    writer.line("element_frame_ = frame;");
    writer.line("if (element_host_ == nullptr) {");
    ++writer.indent;
    writer.line("return;");
    --writer.indent;
    writer.line("}");
    writer.line("(void)element_sync_all_(frame);");
    writer.close("");
    writer.line("");
    emit_unmount(writer, component, sites, plan);
    writer.open("void " + component.name + "::sync_elements()");
    writer.line("if (element_host_ == nullptr) {");
    ++writer.indent;
    writer.line("return;");
    --writer.indent;
    writer.line("}");
    writer.line("(void)element_sync_all_(element_frame_);");
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
