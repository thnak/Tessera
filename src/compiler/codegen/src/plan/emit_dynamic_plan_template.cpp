// SPDX-License-Identifier: MIT

// Template collection of the dynamic-plan walk (docs/design/compiler.md section 11): list
// templates, virtual collections, and the per-template validation they need. Split out of
// emit_dynamic_plan.cpp, which stays the walk itself.

#include "core/painted_text.hpp"
#include "emit_dynamic_collect.hpp"
#include "emit_dynamic_plan_walk.hpp"
#include "emit_virtual_geometry.hpp"
#include "expr/emit_expr.hpp"
#include "expr/value_ops.hpp"
#include "media_sites.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {

LocalBindings PlanWalk::template_locals() const {
    const ListTemplate& list = plan.lists[current_list];
    LocalBindings locals;
    locals.push_back(LocalBinding{list.item, list.item, list.element_type});
    if (!list.index.empty()) {
        locals.push_back(LocalBinding{list.index, "static_cast<int>(tessera_index)", "int"});
    }
    return locals;
}

bool PlanWalk::validate_template_node(const ir::Node& node, unsigned node_ordinal,
                                      bool is_template_root) {
    if (node.kind == ir::NodeKind::Slot) {
        return fail(error, "`Slot` inside a list template (" + node.id +
                               ") is deferred; a per-item slot position has no caller content");
    }
    if (node.kind == ir::NodeKind::TextInput || node.kind == ir::NodeKind::TextArea) {
        return fail(error, "`" + std::string(ir::node_kind_name(node.kind)) +
                               "` inside a list template (" + node.id +
                               ") is deferred: a per-item edit controller needs per-item runtime "
                               "storage");
    }
    if (node.kind == ir::NodeKind::Markdown) {
        return fail(error, "`Markdown` inside a list template (" + node.id +
                               ") is deferred until a per-item Markdown binding lands; render the "
                               "document through a Markdown node outside the list");
    }
    if (is_media_node(node) || is_lottie_node(node)) {
        return fail(error, "`" + std::string(ir::node_kind_name(node.kind)) +
                               "` inside a list template (" + node.id +
                               ") is deferred: a per-item player needs per-item storage; put it in "
                               "a component and render that component per item");
    }
    if (node.condition && current_list < plan.lists.size() && plan.lists[current_list].is_virtual) {
        // A virtual collection recycles item records by absolute index, so per-item presence inside
        // its template needs the presence state machine (element-transitions-v1, post-V1).
        return fail(error, "a conditional node (`" + node.id +
                               "`) inside a virtual item template is deferred; use an eager list");
    }
    if (node.loop && !is_template_root) {
        // A retained per-item slot list (#1191) is registered by collect_slot_list before this
        // validation runs, with its table found through the enclosing template's `slot_lists`;
        // it is not a nested template in the rejected sense. `current_list` names the template
        // being validated (the retained template itself while its subtree is walked), so its
        // owner is found by scanning for the template whose `slot_lists` carry this ordinal.
        bool retained = false;
        for (const ListTemplate& candidate : plan.lists) {
            if (std::find(candidate.slot_lists.begin(), candidate.slot_lists.end(), node_ordinal) !=
                candidate.slot_lists.end()) {
                retained = true;
                break;
            }
        }
        if (!retained) {
            return fail(error, "a nested list template (`" + node.id +
                                   "`) is deferred (#1191); v1 generates one list level per "
                                   "template. Move the inner list into an element outside the "
                                   "template, or into its own component");
        }
    }
    // A conditional inside a template is per-item presence: the item record owns the branch slot
    // (docs/design/compiler-node-state.md section 4). Its expression is validated by walk().
    for (const ir::Ref& ref : component.refs) {
        if (ref.target == node.id) {
            return fail(error, "`useRef` `" + ref.name + "` targets `" + node.id +
                                   "`, which is inside a list template; one ref cannot name every "
                                   "generated item (deferred)");
        }
    }
    // Per-item metadata is re-applied by the per-item content pass out of the item record (issue
    // #1240): `collect_node_metadata_sites` records the dynamic
    // `id`/`className`/`role`/`focusGroup`/`aria-*`/inline-style values of this template into the
    // template's metadata sites. A component
    // instance's props are props of that component whatever their name (`id` included), not the
    // node's metadata, so only element nodes are checked (#1220).
    return collect_node_metadata_sites(node, component, records, template_locals(), node_ordinal,
                                       plan.lists[current_list].metadata_sites, error);
}

// Issue #1191: register a list directly in the slot content of a per-item (template-root)
// instance as a retained inner template of the enclosing outer list. The inner table lives in the
// outer item record, so the loop is validated with the outer locals visible: a derived source
// (which needs the component-level cache) and a windowed loop (which needs the host's scroll
// sync) stay rejected with the limitation named.
bool PlanWalk::collect_slot_list(const ir::Node& node, unsigned node_ordinal,
                                 unsigned parent_ordinal, const SlotHost& host) {
    const ir::Loop& loop = *node.loop;
    if (loop.source == nullptr || loop.source->kind != ir::ExprKind::Ref) {
        return fail(error, "the loop source of `" + node.id +
                               "` inside a per-item instance's slot must be a list reference; a "
                               "`filter`/`slice` source needs the component-level derived-source "
                               "cache, which a retained per-item list does not have (#1191)");
    }
    if (!loop.windowing.empty()) {
        return fail(error, "the list `" + node.id +
                               "` inside a per-item instance's slot cannot be windowed (#1191); "
                               "only an eager retained list is generated there -- drop the "
                               "windowing, or move the list into an element outside the template");
    }
    if (node.kind == ir::NodeKind::Component) {
        const auto& instances = plan.lists[current_list].instance_ordinals;
        if (std::find(instances.begin(), instances.end(), node_ordinal) == instances.end()) {
            return fail(error, "the list template `" + node.id +
                                   "` inside a per-item instance's slot is a component instance "
                                   "whose instances are not collected for the outer template");
        }
    }
    ListTemplate list;
    list.ordinal = node_ordinal;
    list.parent_ordinal = parent_ordinal;
    list.node = &node;
    list.item = loop.item;
    list.index = loop.index;
    if (!validate_template_loop(node, loop, list.element_type, list.element_cpp)) {
        return false;
    }
    plan.lists[current_list].slot_lists.push_back(node_ordinal);
    plan.lists[current_list].slot_host_ordinal = host.ordinal;
    plan.lists[current_list].slot_name = host.slot_name;
    plan.lists.push_back(std::move(list));
    plan.has_lists = true;
    current_list = plan.lists.size() - 1;
    return true;
}

bool PlanWalk::collect_text_site(const ir::Node& node, unsigned node_ordinal) {
    const ir::Expr* text = painted_text(node);
    if (text == nullptr || static_text_value(text)) {
        return true; // no interpolation: the item builder paints the static payload once
    }
    ListTemplate& list = plan.lists[current_list];
    const LocalBindings locals = template_locals();
    if (!printable_text_expression(*text, component, records, locals)) {
        return fail(error, "the text of `" + node.id +
                               "` inside the list template has no printable C++ type");
    }
    int wrap_mode = -1;
    if (node.kind == ir::NodeKind::TextArea) {
        const auto found = node.props.find("wrap");
        if (found != node.props.end()) {
            wrap_mode = 1;
            if (const auto* mode = std::get_if<std::string>(&found->second->literal)) {
                wrap_mode = *mode == "none" ? 0 : 1;
            }
        }
    }
    list.text_sites.push_back(
        ListTextSite{node_ordinal, static_cast<unsigned>(list.text_sites.size()), text, wrap_mode});
    return true;
}

// Shared validation of an eager list template and a virtual item template: the loop locals, the
// source list and its element type, and the key expression. Fills `element_type`/`element_cpp`.

bool PlanWalk::validate_template_loop(const ir::Node& node, const ir::Loop& loop,
                                      std::string& element_type, std::string& element_cpp) {
    if (loop.item.empty()) {
        return fail(error, "a list template needs a loop item name");
    }
    if (reserved_loop_local(loop.item) ||
        (!loop.index.empty() && reserved_loop_local(loop.index))) {
        return fail(error, "the list callback parameters `" + loop.item + "`/`" + loop.index +
                               "` must not shadow generated code names (`node_*`, `tessera_*`, "
                               "`format_value`, ...); rename them");
    }
    if (loop.index == loop.item && !loop.index.empty()) {
        return fail(error, "a list callback index must differ from its item name");
    }
    // Section 5: a source is a list ref or a derivation of one; a derived list keeps its
    // innermost list's element type, so the declared `list<T>` comes from that ref or from the
    // expression's own type (`Object.keys(map)` -> `list<string>`, issue #1533).
    if (node.key == nullptr) {
        return fail(error, "the list template `" + node.id + "` needs a `key` expression");
    }
    const ir::Expr* source_ref =
        loop.source == nullptr ? nullptr : ir::list_source_ref(*loop.source);
    const std::optional<std::string> source_type =
        loop_source_type(component, *loop.source, records);
    if (!source_type) {
        if (source_ref == nullptr) {
            return fail(error,
                        "the list source of `" + node.id + "` has no declared `list<T>` type");
        }
        const bool observable = source_ref->id.rfind("obs::", 0) == 0;
        return fail(error, "the list source `" + source_ref->id +
                               (observable ? "` is a service observable, which a list template "
                                             "cannot iterate yet (#1138); copy it into a state "
                                             "`list<T>` in an effect, or "
                                           : "` has no declared type; ") +
                               "v1 lists are backed by a state or prop `list<T>`");
    }
    const std::string label =
        source_ref != nullptr ? source_ref->id : std::string("the loop source");
    const std::optional<std::string> element = list_element_type(*source_type);
    if (!element) {
        return fail(error, "the list source `" + label + "` has type `" + *source_type +
                               "`, not `list<T>`");
    }
    // A printable primitive element (`bool`, `int`, `float`, `length`, `string`, `color`), or a
    // declared record whose fields the template reads (issue #834). Anything else has no C++ form.
    if (!text_value_type(*element)) {
        const bool is_record_element = [&] {
            for (const ir::RecordType& record : records) {
                if (record.name == *element) {
                    return true;
                }
            }
            return false;
        }();
        if (!is_record_element) {
            // The innermost list names the element type: a derived source's own id is not a
            // declaration, so `source_ref` is what a diagnostic can point at (issue #830).
            return fail(error, "the element type `" + *element + "` of `" + label +
                                   "` has no printable C++ form in this slice; only bool/int/float/"
                                   "string/length/color element lists and declared records are "
                                   "generated");
        }
    }
    const std::optional<std::string> cpp = cpp_type(*element, records);
    if (!cpp) {
        return fail(error, "the element type `" + *element + "` has no C++ form in this slice");
    }
    element_type = *element;
    element_cpp = *cpp;
    LocalBindings locals;
    locals.push_back(LocalBinding{loop.item, loop.item, element_type});
    if (!loop.index.empty()) {
        locals.push_back(LocalBinding{loop.index, "static_cast<int>(tessera_index)", "int"});
    }
    const ExprEmission key = emit_expr(*node.key, component, locals);
    if (!key.error.empty()) {
        return fail(error, "the key of `" + node.id + "`: " + key.error);
    }
    if (!printable_text_expression(*node.key, component, records, locals)) {
        return fail(error, "the key of `" + node.id + "` has no printable C++ type");
    }
    if (!mentions_loop_local(*node.key, loop.item, loop.index)) {
        return fail(error, "the key of `" + node.id +
                               "` must read the loop item or index; a constant key gives every "
                               "item the same identity");
    }
    return true;
}

bool PlanWalk::collect_template(const ir::Node& node, unsigned node_ordinal,
                                unsigned parent_ordinal) {
    const ir::Loop& loop = *node.loop;
    ListTemplate list;
    list.ordinal = node_ordinal;
    list.parent_ordinal = parent_ordinal;
    list.node = &node;
    list.item = loop.item;
    list.index = loop.index;
    list.presence = node.presence.has_value();
    if (!validate_template_loop(node, loop, list.element_type, list.element_cpp)) {
        return false;
    }
    plan.lists.push_back(std::move(list));
    plan.has_lists = true;
    current_list = plan.lists.size() - 1;
    return true;
}

// ir-v1 section 3.5: a VirtualList/VirtualGrid owns exactly one static item template; it is not a
// child, so the plan registers it as a list template whose table is a bounded realized window.
bool PlanWalk::collect_virtual_collection(const ir::Node& node, unsigned node_ordinal) {
    if (!node.item_template) {
        return fail(error, "`" + std::string(ir::node_kind_name(node.kind)) + "` (`" + node.id +
                               "`) needs an itemTemplate");
    }
    const ir::Node& item = *node.item_template;
    if (!item.loop) {
        return fail(error, "the item template of `" + node.id +
                               "` carries the loop that names the item and the data source");
    }
    // Section 3.5: a virtual collection's item template still requires a list reference. A derived
    // source is accepted for an eager `.map` loop but is a follow-up for a realized window, so it
    // is rejected here rather than silently materializing the whole list.
    if (item.loop->source == nullptr || item.loop->source->kind != ir::ExprKind::Ref) {
        return fail(error, "the item template of `" + node.id +
                               "` must repeat over a list reference; a `filter`/`slice` source is "
                               "not supported by a virtual collection yet");
    }
    VirtualGeometrySpec geometry;
    if (!virtual_geometry_spec(component, node, geometry, error)) {
        return false;
    }
    ListTemplate list;
    list.ordinal = node_ordinal + 1; // the template is walked right after its collection
    list.parent_ordinal = node_ordinal;
    list.is_virtual = true;
    list.container_ordinal = node_ordinal;
    list.container = &node;
    list.geometry = std::move(geometry);
    list.node = &item;
    list.item = item.loop->item;
    list.index = item.loop->index;
    if (!validate_template_loop(item, *item.loop, list.element_type, list.element_cpp)) {
        return false;
    }
    plan.lists.push_back(std::move(list));
    plan.has_lists = true;
    plan.has_virtual = true;
    current_list = plan.lists.size() - 1;
    return true;
}

} // namespace tessera::compiler::codegen::internal
