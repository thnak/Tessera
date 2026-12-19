// SPDX-License-Identifier: MIT

// ADR-139: the generated per-branch transition of a presence-controlled conditional child. This is
// the C++ state machine of element-transitions-v1.md section 3.2; it runs only when the lowered
// condition actually changed, so an unchanged branch costs its hash comparison and nothing else.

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

void emit_present(CppWriter& writer, const std::string& pres, const std::string& node) {
    writer.line(pres + ".phase = tessera::ui::PresencePhase::Present;");
    writer.line(pres + ".exit_ms = 0.0;");
    writer.line(pres + ".exit_order = 0;");
    writer.line(pres + ".await_style = false;");
    writer.line(pres + ".wait_hidden = false;");
    writer.line("tessera::ui::presence_become_present(*" + node + ");");
}

void emit_absent(CppWriter& writer, const std::string& pres, const std::string& owned,
                 const std::string& node) {
    writer.line("tessera::ui::presence_clear(*" + node + ");");
    writer.line("detach_child(parent, " + owned + ", " + node + ");");
    writer.line(pres + ".phase = tessera::ui::PresencePhase::Absent;");
    writer.line(pres + ".await_style = false;");
    writer.line(pres + ".wait_hidden = false;");
    writer.line(pres + ".exit_ms = 0.0;");
    writer.line(pres + ".exit_order = 0;");
}

void open_else(CppWriter& writer) {
    writer.close("");
    writer.line("else {");
    ++writer.indent;
}

} // namespace

void emit_presence_branch_transition(CppWriter& writer, const DynamicPlan& plan,
                                     const DynamicChild& child, std::string_view branch_prefix,
                                     std::string_view field_suffix, std::string_view show,
                                     std::string_view exit_seq) {
    const unsigned ordinal = child.ordinal;
    const PresenceGroup* group = plan.presence_group(child.presence_group);
    const std::string node = field_name(branch_prefix, ordinal, "node", field_suffix);
    const std::string owned = field_name(branch_prefix, ordinal, "owned", field_suffix);
    const std::string pres = field_name(branch_prefix, ordinal, "presence", field_suffix);
    const bool initial =
        child.node != nullptr && child.node->presence.has_value() && child.node->presence->initial;
    const bool pop = (group != nullptr && group->wait) ||
                     (child.node != nullptr && child.node->presence.has_value() &&
                      child.node->presence->layout == ir::PresenceLayout::Pop);

    // A wait-mode sibling is hidden until every other alternative has left. Checking the sibling
    // node field (not its phase) also sees the branch whose condition turns false later in this
    // same walk.
    std::vector<std::string> siblings;
    if (group != nullptr && group->wait) {
        for (const unsigned sibling : group->children) {
            if (sibling != ordinal) {
                siblings.push_back(field_name(branch_prefix, sibling, "node", field_suffix) +
                                   " != nullptr");
            }
        }
    }

    writer.open("if (" + std::string(show) + ")");
    writer.open("if (" + pres + ".phase == tessera::ui::PresencePhase::Exiting)");
    writer.line(pres + ".phase = tessera::ui::PresencePhase::Present;");
    writer.line(pres + ".exit_ms = 0.0;");
    writer.line(pres + ".exit_order = 0;");
    writer.line(pres + ".await_style = false;");
    writer.line(pres + ".wait_hidden = false;");
    writer.open("if (" + node + " != nullptr)");
    writer.line("tessera::ui::presence_reverse(*" + node + ");");
    writer.close("");
    open_else(writer);
    writer.open("if (" + pres + ".phase == tessera::ui::PresencePhase::Absent)");
    if (child.lazy && field_suffix == "_") {
        writer.line("if (!branch_" + std::to_string(ordinal) + "_built_) { build_branch_" +
                    std::to_string(ordinal) + "(); }");
    }
    if (siblings.empty()) {
        writer.line("const bool tessera_presence_wait_hidden = false;");
    } else {
        std::string joined;
        for (std::size_t i = 0; i < siblings.size(); ++i) {
            if (i != 0) {
                joined += " || ";
            }
            joined += siblings[i];
        }
        writer.line("const bool tessera_presence_wait_hidden = !tessera_presence_first && "
                    "(this->scheduler_ != nullptr && !this->scheduler_->reduced_motion()) && (" +
                    joined + ");");
    }
    writer.line("const bool tessera_presence_skip = this->scheduler_ != nullptr && "
                "this->scheduler_->skip_animations();");
    writer.line("attach_child_at(parent, position, " + owned + ", " + node + ");");
    writer.open("if (tessera_presence_first && !" + std::string(initial ? "true" : "false") + ")");
    emit_present(writer, pres, node);
    open_else(writer);
    writer.open("if (tessera_presence_skip)");
    emit_present(writer, pres, node);
    open_else(writer);
    writer.line(pres + ".phase = tessera::ui::PresencePhase::Entering;");
    writer.line(pres + ".exit_ms = 0.0;");
    writer.line(pres + ".exit_order = 0;");
    writer.line(pres + ".await_style = !tessera_presence_wait_hidden;");
    writer.line(pres + ".wait_hidden = tessera_presence_wait_hidden;");
    writer.line("tessera::ui::presence_enter(*" + node + ", tessera_presence_wait_hidden);");
    writer.close(""); // skip else
    writer.close(""); // first else
    writer.close(""); // phase == Absent
    writer.close(""); // exiting else
    writer.close(""); // show if
    writer.line("else {");
    ++writer.indent;
    writer.open("if (" + node + " != nullptr)");
    writer.line("const bool tessera_presence_skip = this->scheduler_ != nullptr && "
                "this->scheduler_->skip_animations();");
    writer.line("const std::uint32_t tessera_presence_timeout_ms = "
                "this->scheduler_ != nullptr ? "
                "this->scheduler_->presence_limits().exit_timeout_ms : 1000u;");
    writer.open("if (" + pres + ".phase == tessera::ui::PresencePhase::Entering && " + pres +
                ".wait_hidden)");
    emit_absent(writer, pres, owned, node);
    open_else(writer);
    writer.open("if (tessera_presence_skip || tessera_presence_timeout_ms == 0u)");
    emit_absent(writer, pres, owned, node);
    open_else(writer);
    writer.line(pres + ".phase = tessera::ui::PresencePhase::Exiting;");
    writer.line(pres + ".exit_ms = 0.0;");
    writer.line(pres + ".exit_order = ++" + std::string(exit_seq) + ";");
    writer.line(pres + ".await_style = true;");
    writer.line(pres + ".wait_hidden = false;");
    writer.line("tessera::ui::presence_begin_exit(*" + node +
                ", tessera::ui::PresenceLayout::" + std::string(pop ? "Pop" : "Keep") + ");");
    writer.close(""); // exit else (skip else)
    writer.close(""); // entering else
    open_else(writer);
    writer.line(pres + ".phase = tessera::ui::PresencePhase::Absent;");
    writer.line(pres + ".await_style = false;");
    writer.line(pres + ".wait_hidden = false;");
    writer.line(pres + ".exit_ms = 0.0;");
    writer.line(pres + ".exit_order = 0;");
    writer.close(""); // node else
    writer.close(""); // show else
}

} // namespace tessera::compiler::codegen::internal
