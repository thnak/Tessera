// SPDX-License-Identifier: MIT

// ADR-139: emits the generated presence state-machine tick (`tick_presence` and the per-item
// helpers). The apply-time transition lives in emit_presence_conditional.cpp; the keyed-list
// reconcile and tick live in emit_presence_list.cpp.

#include "emit_dynamic.hpp"
#include "emit_presence.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

std::string field_name(std::string_view branch_prefix, unsigned ordinal, std::string_view name,
                       std::string_view field_suffix) {
    return std::string(branch_prefix) + std::to_string(ordinal) + "_" + std::string(name) +
           std::string(field_suffix);
}

void open_else(CppWriter& writer) {
    writer.close("");
    writer.line("else {");
    ++writer.indent;
}

std::string skip_expr() {
    return "(this->scheduler_ != nullptr && this->scheduler_->skip_animations())";
}

std::string timeout_expr() {
    return "(this->scheduler_ != nullptr ? "
           "this->scheduler_->presence_limits().exit_timeout_ms : 1000u)";
}

std::string max_exiting_expr() {
    return "(this->scheduler_ != nullptr ? "
           "this->scheduler_->presence_limits().max_exiting : 32u)";
}

std::string animating_expr(const std::string& node) {
    return "(this->scheduler_ != nullptr && "
           "this->scheduler_->presence_animating(*" +
           node + "))";
}

void emit_remove_slot(CppWriter& writer, const std::string& pres, const std::string& node,
                      const std::string& owned) {
    writer.open("if (" + node + " != nullptr)");
    writer.line("tessera::ui::Node* tessera_presence_node = " + node + ";");
    writer.line("tessera::ui::presence_clear(*tessera_presence_node);");
    writer.open("if (tessera::ui::Node* tessera_presence_parent = "
                "tessera_presence_node->parent())");
    writer.line("detach_child(*tessera_presence_parent, " + owned + ", " + node + ");");
    writer.close("");
    writer.close("");
    writer.line(pres + ".phase = tessera::ui::PresencePhase::Absent;");
    writer.line(pres + ".await_style = false;");
    writer.line(pres + ".wait_hidden = false;");
    writer.line(pres + ".exit_ms = 0.0;");
    writer.line(pres + ".exit_order = 0;");
}

// Emits one presence group's cap, branch progress and wait activation. `branch_prefix` is
// `branch_` (component members) or `tessera_out.branch_` (item fields).
void emit_group_tick(CppWriter& writer, const PresenceGroup& group, std::string_view branch_prefix,
                     std::string_view field_suffix) {
    const std::string skip = skip_expr();
    const std::string timeout = timeout_expr();

    auto branch_node = [&](unsigned ordinal) {
        return field_name(branch_prefix, ordinal, "node", field_suffix);
    };
    auto branch_owned = [&](unsigned ordinal) {
        return field_name(branch_prefix, ordinal, "owned", field_suffix);
    };
    auto branch_pres = [&](unsigned ordinal) {
        return field_name(branch_prefix, ordinal, "presence", field_suffix);
    };

    // The count cap removes the oldest exiting branches once the group is over budget.
    if (group.children.size() > 1) {
        writer.open("for (;;)");
        writer.line("const std::uint32_t tessera_max_exiting = " + max_exiting_expr() + ";");
        writer.line("unsigned tessera_exiting_count = 0;");
        writer.line("unsigned tessera_oldest_ordinal = 0;");
        writer.line("std::uint64_t tessera_oldest_order = 0;");
        for (const unsigned ordinal : group.children) {
            const std::string pres = branch_pres(ordinal);
            const std::string node = branch_node(ordinal);
            writer.open("if (" + pres + ".phase == tessera::ui::PresencePhase::Exiting && " + node +
                        " != nullptr)");
            writer.line("++tessera_exiting_count;");
            writer.open("if (tessera_oldest_ordinal == 0 || " + pres +
                        ".exit_order < tessera_oldest_order)");
            writer.line("tessera_oldest_ordinal = " + std::to_string(ordinal) + ";");
            writer.line("tessera_oldest_order = " + pres + ".exit_order;");
            writer.close("");
            writer.close("");
        }
        writer.open("if (tessera_exiting_count <= tessera_max_exiting)");
        writer.line("break;");
        writer.close("");
        for (std::size_t i = 0; i < group.children.size(); ++i) {
            const unsigned ordinal = group.children[i];
            const std::string pres = branch_pres(ordinal);
            const std::string node = branch_node(ordinal);
            const std::string owned = branch_owned(ordinal);
            if (i == 0) {
                writer.open("if (tessera_oldest_ordinal == " + std::to_string(ordinal) + ")");
            } else {
                writer.close("");
                writer.line("else if (tessera_oldest_ordinal == " + std::to_string(ordinal) +
                            ") {");
                ++writer.indent;
            }
            emit_remove_slot(writer, pres, node, owned);
            writer.line("tessera_changed = true;");
        }
        writer.close("");
        writer.close("");
    }

    // Progress every branch: Entering completion, Exiting completion and the exit timeout.
    for (const unsigned ordinal : group.children) {
        const std::string pres = branch_pres(ordinal);
        const std::string node = branch_node(ordinal);
        const std::string owned = branch_owned(ordinal);
        writer.open("if (" + node + " != nullptr)");
        writer.open("if (" + pres + ".phase == tessera::ui::PresencePhase::Entering)");
        writer.line("if (style_synced) { " + pres + ".await_style = false; }");
        writer.open("if (!" + pres + ".wait_hidden && !" + pres + ".await_style)");
        writer.open("if (" + skip + " || !" + animating_expr(node) + ")");
        writer.line(pres + ".phase = tessera::ui::PresencePhase::Present;");
        writer.line("tessera::ui::presence_become_present(*" + node + ");");
        writer.line("tessera_changed = true;");
        writer.close("");
        writer.close("");
        open_else(writer);
        writer.open("if (" + pres + ".phase == tessera::ui::PresencePhase::Exiting)");
        writer.line("if (style_synced) { " + pres + ".await_style = false; }");
        writer.open("if (!" + pres + ".await_style)");
        writer.line("const std::uint32_t tessera_presence_timeout = " + timeout + ";");
        writer.line("if (!style_synced && tessera_presence_timeout > 0u) { " + pres +
                    ".exit_ms += dt * 1000.0; }");
        writer.line("const bool tessera_presence_animating = !(" + skip + ") && " +
                    animating_expr(node) + ";");
        writer.open("if (!tessera_presence_animating)");
        emit_remove_slot(writer, pres, node, owned);
        writer.line("tessera_changed = true;");
        open_else(writer);
        writer.open("if (tessera_presence_timeout == 0u || " + pres +
                    ".exit_ms >= static_cast<double>(tessera_presence_timeout))");
        writer.open("if (tessera_presence_timeout != 0u && this->scheduler_ != nullptr)");
        writer.line("this->scheduler_->report_diagnostic(\"TESSERA_PRESENCE_TIMEOUT\");");
        writer.close("");
        emit_remove_slot(writer, pres, node, owned);
        writer.line("tessera_changed = true;");
        writer.close(""); // timeout if
        writer.close(""); // !animating else
        writer.close(""); // !await_style if
        writer.close(""); // Exiting if
        writer.close(""); // Entering else
        writer.close(""); // node if
    }

    if (group.wait) {
        for (const unsigned ordinal : group.children) {
            const std::string pres = branch_pres(ordinal);
            const std::string node = branch_node(ordinal);
            std::string other_exiting;
            for (const unsigned sibling : group.children) {
                if (sibling == ordinal) {
                    continue;
                }
                const std::string sibling_expr =
                    "(" + branch_pres(sibling) +
                    ".phase == tessera::ui::PresencePhase::Exiting && " + branch_node(sibling) +
                    " != nullptr)";
                if (!other_exiting.empty()) {
                    other_exiting += " || ";
                }
                other_exiting += sibling_expr;
            }
            writer.open("if (" + node + " != nullptr && " + pres +
                        ".phase == tessera::ui::PresencePhase::Entering && " + pres +
                        ".wait_hidden)");
            writer.line("const bool tessera_other_exiting = " +
                        (other_exiting.empty() ? std::string("false") : other_exiting) + ";");
            writer.open("if (!tessera_other_exiting || (this->scheduler_ != nullptr && "
                        "this->scheduler_->reduced_motion()))");
            writer.line(pres + ".wait_hidden = false;");
            writer.line(pres + ".await_style = true;");
            writer.line("tessera::ui::presence_activate_enter(*" + node + ");");
            writer.line("tessera_changed = true;");
            writer.close("");
            writer.close("");
        }
    }
}

} // namespace

void emit_presence_header_include(CppWriter& writer, const DynamicPlan& plan) {
    if (plan_has_presence(plan)) {
        writer.line("#include \"tessera/ui/presence.hpp\"");
    }
}

bool emit_presence_sources(CppWriter& writer, const ir::Component& component,
                           const DynamicPlan& plan, const std::vector<ComponentInstance>& instances,
                           std::span<const CustomElementSite> custom_elements, std::string& error) {
    (void)error;
    if (!plan_has_presence(plan)) {
        return true;
    }
    writer.open("bool " + component.name + "::tick_presence(double dt, bool style_synced)");
    writer.line("bool tessera_changed = false;");
    for (const PresenceGroup& group : plan.presence_groups) {
        if (group.template_ordinal != 0 || group.list_ordinal != 0) {
            continue;
        }
        emit_group_tick(writer, group, "branch_", "_");
    }
    for (const ListTemplate& list : plan.lists) {
        if (list.presence) {
            emit_presence_list_tick(writer, plan, list, instances, custom_elements);
        }
    }
    writer.open("if (tessera_changed)");
    writer.line("schedule_update();");
    writer.close("");
    writer.line("return tessera_changed;");
    writer.close("");
    writer.line("");

    for (const DynamicGroup& group : plan.groups) {
        if (!group.in_template()) {
            continue;
        }
        std::vector<const PresenceGroup*> groups;
        for (const PresenceGroup& presence : plan.presence_groups) {
            if (presence.template_ordinal == group.template_ordinal && presence.list_ordinal == 0 &&
                presence.parent_ordinal == group.parent_ordinal) {
                groups.push_back(&presence);
            }
        }
        if (groups.empty()) {
            continue;
        }
        const std::string ord = std::to_string(group.parent_ordinal);
        writer.open("bool " + component.name + "::tick_item_presence_" + ord + "(Item_" +
                    std::to_string(group.template_ordinal) +
                    "& tessera_out, double dt, bool style_synced)");
        writer.line("(void)tessera_out;");
        writer.line("(void)dt;");
        writer.line("(void)style_synced;");
        writer.line("bool tessera_changed = false;");
        for (const PresenceGroup* presence : groups) {
            emit_group_tick(writer, *presence, "tessera_out.branch_", "");
        }
        writer.line("return tessera_changed;");
        writer.close("");
        writer.line("");
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
