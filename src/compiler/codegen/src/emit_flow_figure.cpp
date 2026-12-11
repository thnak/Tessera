// SPDX-License-Identifier: MIT

// ADR-135: see emit_flow_figure.hpp. This TU owns the plan-facing pieces (collection, members,
// declarations, accessors) and `build_flow_figure_<k>()`; the builder statements of the figure
// itself live in emit_flow_figure_emit.cpp.

#include "emit_flow_figure.hpp"
#include "emit_flow_figure_emit.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {

std::vector<const ir::Node*> collect_flow_figure_nodes(const ir::Node& root) {
    std::vector<const ir::Node*> out;
    const auto walk = [&](auto&& self, const ir::Node& node) -> void {
        if (node.kind == ir::NodeKind::FlowFigure) {
            out.push_back(&node);
            return;
        }
        for (const ir::Node& child : node.children) {
            self(self, child);
        }
        if (node.fallback) {
            self(self, *node.fallback);
        }
        if (node.item_template) {
            self(self, *node.item_template);
        }
    };
    walk(walk, root);
    return out;
}

void emit_flow_figure_fields(CppWriter& writer, const DynamicPlan& plan) {
    for (const FlowFigureSite& site : plan.flow_figures) {
        const std::string k = std::to_string(site.index);
        writer.line("// ADR-135: `<FlowFigure>` " + site.node->id +
                    ". The figure is compiled once by build_flow_figure_" + k + "().");
        writer.line("tessera::ui::figure::CompiledFlowFigure flow_figure_" + k + "_figure_;");
        writer.line("tessera::ui::animation::TimelinePlayer flow_figure_" + k + "_player_;");
        writer.line("tessera::ui::figure::FlowFigureError flow_figure_" + k + "_error_;");
        writer.line("bool flow_figure_" + k + "_built_ = false;");
    }
}

void emit_flow_figure_declarations(CppWriter& writer, const DynamicPlan& plan) {
    for (const FlowFigureSite& site : plan.flow_figures) {
        writer.line("void build_flow_figure_" + std::to_string(site.index) + "();");
    }
}

void emit_flow_figure_accessors(CppWriter& writer, const ir::Node& root) {
    const std::vector<const ir::Node*> figures = collect_flow_figure_nodes(root);
    for (std::size_t i = 0; i < figures.size(); ++i) {
        const std::string k = std::to_string(i);
        writer.line("// ADR-135: the compiled figure of `<FlowFigure>` " + figures[i]->id +
                    ". Its player starts playing in build().");
        writer.line("[[nodiscard]] const tessera::ui::figure::CompiledFlowFigure& flow_figure_" +
                    k + "() const { return flow_figure_" + k + "_figure_; }");
        writer.line("[[nodiscard]] tessera::ui::animation::TimelinePlayer& flow_figure_" + k +
                    "_player() { return flow_figure_" + k + "_player_; }");
        writer.line("[[nodiscard]] const tessera::ui::figure::FlowFigureError& flow_figure_" + k +
                    "_error() const { return flow_figure_" + k + "_error_; }");
    }
}

bool emit_flow_figure_sources(CppWriter& writer, const ir::Component& component,
                              const DynamicPlan& plan, std::string& error) {
    for (const FlowFigureSite& site : plan.flow_figures) {
        const std::string k = std::to_string(site.index);
        writer.open("void " + component.name + "::build_flow_figure_" + k + "()");
        writer.line("if (flow_figure_" + k + "_built_) {");
        ++writer.indent;
        writer.line("return;");
        --writer.indent;
        writer.line("}");
        writer.line("tessera::ui::figure::FlowFigureBuilder builder;");
        if (!emit_flow_figure_body(writer, *site.node, error)) {
            return false;
        }
        writer.line("const auto result = builder.build();");
        writer.line("if (!result) {");
        ++writer.indent;
        writer.line("flow_figure_" + k + "_error_ = result.error();");
        writer.line("return;");
        --writer.indent;
        writer.line("}");
        writer.line("flow_figure_" + k + "_figure_ = std::move(*result);");
        writer.line("flow_figure_" + k +
                    "_player_ = "
                    "tessera::ui::animation::TimelinePlayer(flow_figure_" +
                    k + "_figure_.timeline);");
        writer.line("flow_figure_" + k + "_player_.play();");
        writer.line("flow_figure_" + k + "_built_ = true;");
        writer.close("");
        writer.line("");
    }
    return true;
}

void emit_flow_figure_build(CppWriter& writer, const DynamicPlan& plan) {
    for (const FlowFigureSite& site : plan.flow_figures) {
        writer.line("build_flow_figure_" + std::to_string(site.index) + "();");
    }
}

} // namespace tessera::compiler::codegen::internal
