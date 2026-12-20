// SPDX-License-Identifier: MIT

// Per-item state of list-template `<CustomElement>` sites (issue #1432 dynamic sites): the
// Item_<n> members (node pointer, prop bag and handler capture values), the per-item prop/capture
// refresh inside apply_item_<n>, and the park/detach calls for parked or removed rows.

#include "core/emit_common.hpp"
#include "emit_custom_elements.hpp"
#include "plan/emit_dynamic_plan_query.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

std::vector<const CustomElementSite*> items_of(std::span<const CustomElementSite> sites,
                                               const ListTemplate& list) {
    std::vector<const CustomElementSite*> found;
    for (const CustomElementSite& site : sites) {
        if (site.in_template && site.template_ordinal == list.ordinal) {
            found.push_back(&site);
        }
    }
    return found;
}

// The read expression of one handler capture from the item's loop locals.
const LocalBinding* capture_read(const LocalBindings& locals, const HandlerCapture& capture,
                                 std::string& read) {
    if (capture.leaf_path.empty()) {
        const LocalBinding* local = find_local(locals, capture.name);
        if (local != nullptr) {
            read = local->cpp;
        }
        return local;
    }
    const std::string root = capture.leaf_path.substr(0, capture.leaf_path.find('.'));
    const LocalBinding* local = find_local(locals, root);
    if (local != nullptr) {
        read = local->cpp + capture.leaf_path.substr(root.size());
    }
    return local;
}

} // namespace

void emit_custom_element_parked_struct(CppWriter& writer, const ListTemplate& list,
                                       std::span<const CustomElementSite> sites) {
    if (!list_parks_rows(list)) {
        return;
    }
    const std::string ordinal = std::to_string(list.ordinal);
    const std::string item = "Item_" + ordinal;
    const std::string parked = "Parked_" + ordinal;
    const std::vector<const CustomElementSite*> list_sites = items_of(sites, list);
    if (list_sites.empty()) {
        writer.line(
            "// A row the list removed, kept for its key's return (issue #1450). The node is "
            "declared first so the item (and its instance) is destroyed before it.");
        writer.line("struct " + parked + " {");
        ++writer.indent;
        writer.line("std::unique_ptr<tessera::ui::Node> node;");
        writer.line(item + " item{};");
        writer.line("std::uint64_t hash = 0;");
        writer.line("bool set = false;");
        --writer.indent;
        writer.line("};");
        return;
    }
    const std::string count = std::to_string(list_sites.size());
    writer.line(
        "// A row the list removed, kept for its key's return (issue #1450). A CustomElement "
        "inside it is parked; the guard detaches the row's elements before an evicted row dies.");
    writer.line("struct " + parked + " {");
    ++writer.indent;
    writer.line("std::unique_ptr<tessera::ui::Node> node;");
    writer.line(item + " item{};");
    writer.line("std::uint64_t hash = 0;");
    writer.line("bool set = false;");
    writer.line("std::array<tessera::ui::Node*, " + count + "> element_nodes{};");
    writer.line("tessera::element::ElementSceneHost* element_host = nullptr;");
    writer.line(parked + "() = default;");
    writer.line("~" + parked + "() { release_elements(); }");
    writer.line(parked + "(const " + parked + "&) = delete;");
    writer.line(parked + "& operator=(const " + parked + "&) = delete;");
    writer.line(parked + "(" + parked + "&& other) noexcept");
    writer.line("    : node(std::move(other.node)), item(std::move(other.item)),");
    writer.line("      hash(other.hash), set(other.set), element_nodes(other.element_nodes),");
    writer.line("      element_host(other.element_host) {");
    writer.line("    other.element_host = nullptr;");
    writer.line("    other.element_nodes = {};");
    writer.line("}");
    writer.line(parked + "& operator=(" + parked + "&& other) noexcept {");
    writer.line("    if (this != &other) {");
    writer.line("        release_elements();");
    writer.line("        node = std::move(other.node);");
    writer.line("        item = std::move(other.item);");
    writer.line("        hash = other.hash;");
    writer.line("        set = other.set;");
    writer.line("        element_nodes = other.element_nodes;");
    writer.line("        element_host = other.element_host;");
    writer.line("        other.element_host = nullptr;");
    writer.line("        other.element_nodes = {};");
    writer.line("    }");
    writer.line("    return *this;");
    writer.line("}");
    writer.line("void release_elements() noexcept {");
    writer.line("    if (element_host != nullptr) {");
    writer.line("        for (tessera::ui::Node* element : element_nodes) {");
    writer.line("            if (element != nullptr) {");
    writer.line("                (void)element_host->detach(*element);");
    writer.line("            }");
    writer.line("        }");
    writer.line("    }");
    writer.line("    element_host = nullptr;");
    writer.line("    element_nodes = {};");
    writer.line("}");
    writer.line("void keep_elements() noexcept { element_host = nullptr; element_nodes = {}; }");
    --writer.indent;
    writer.line("};");
}

void emit_custom_element_parked_nodes(CppWriter& writer, std::span<const CustomElementSite> sites,
                                      const ListTemplate& list) {
    if (!list_parks_rows(list)) {
        return;
    }
    const std::vector<const CustomElementSite*> list_sites = items_of(sites, list);
    for (std::size_t i = 0; i < list_sites.size(); ++i) {
        writer.line("tessera_parked.element_nodes[" + std::to_string(i) +
                    "] = "
                    "tessera_parked.item." +
                    list_sites[i]->node_field + ";");
    }
    if (!list_sites.empty()) {
        writer.line("tessera_parked.element_host = element_host_;");
    }
}

void emit_custom_element_item_members(CppWriter& writer, std::span<const CustomElementSite> sites,
                                      const ListTemplate& list) {
    for (const CustomElementSite* site : items_of(sites, list)) {
        writer.line("// CustomElement `" + site->element_id + "` row state (issue #1432).");
        writer.line("tessera::ui::Node* " + site->node_field + " = nullptr;");
        writer.line("tessera::element::PropertyBag " + site->props_field + ";");
        for (const CustomElementBinding* binding : [&] {
                 std::vector<const CustomElementBinding*> all;
                 for (const CustomElementBinding& entry : site->custom_events) {
                     all.push_back(&entry);
                 }
                 for (const CustomElementBinding& entry : site->input_events) {
                     all.push_back(&entry);
                 }
                 return all;
             }()) {
            for (std::size_t i = 0; i < binding->captures.size(); ++i) {
                const HandlerCapture& capture = binding->captures[i];
                writer.line(capture.cpp_type + " " +
                            custom_element_capture_field(site->ordinal, binding->slot, i) +
                            "{}; // `" + capture.name + "`");
            }
        }
    }
}

bool emit_custom_element_item_apply(CppWriter& writer, const ir::Component& component,
                                    std::span<const CustomElementSite> sites,
                                    const ListTemplate& list, std::string_view record,
                                    const LocalBindings& locals,
                                    std::span<const ir::RecordType> records, std::string& error) {
    for (const CustomElementSite* site : items_of(sites, list)) {
        writer.line("// CustomElement `" + site->element_id +
                    "` props for this item (issue #1432).");
        writer.line("{");
        ++writer.indent;
        writer.line("tessera::element::PropertyBag bag;");
        for (const CustomElementPropValue& prop : site->props) {
            if (!emit_custom_element_prop_setter(writer, prop, component, locals, records, error)) {
                return false;
            }
        }
        writer.line(std::string(record) + "." + site->props_field + " = std::move(bag);");
        --writer.indent;
        writer.line("}");
        for (const CustomElementBinding* binding : [&] {
                 std::vector<const CustomElementBinding*> all;
                 for (const CustomElementBinding& entry : site->custom_events) {
                     all.push_back(&entry);
                 }
                 for (const CustomElementBinding& entry : site->input_events) {
                     all.push_back(&entry);
                 }
                 return all;
             }()) {
            for (std::size_t i = 0; i < binding->captures.size(); ++i) {
                const HandlerCapture& capture = binding->captures[i];
                std::string read;
                if (capture_read(locals, capture, read) == nullptr) {
                    return fail(error, "the custom-element event handler of `" + binding->jsx_name +
                                           "` reads `" + capture.name +
                                           "`, which is not a loop name of its list template");
                }
                writer.line(std::string(record) + "." +
                            custom_element_capture_field(site->ordinal, binding->slot, i) + " = " +
                            read + ";");
            }
        }
    }
    return true;
}

void emit_custom_element_item_park(CppWriter& writer, std::span<const CustomElementSite> sites,
                                   const ListTemplate& list, std::string_view item) {
    for (const CustomElementSite* site : items_of(sites, list)) {
        writer.line("element_park_site_(" + std::string(item) + "." + site->node_field + ");");
    }
}

void emit_custom_element_item_detach(CppWriter& writer, std::span<const CustomElementSite> sites,
                                     const ListTemplate& list, std::string_view item) {
    for (const CustomElementSite* site : items_of(sites, list)) {
        writer.line("element_detach_site_(" + std::string(item) + "." + site->node_field + ");");
    }
}

} // namespace tessera::compiler::codegen::internal
