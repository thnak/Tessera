// SPDX-License-Identifier: MIT

#include "emit_markdown.hpp"
#include "plan/emit_dynamic_collect.hpp"
#include "plan/emit_metadata.hpp"

#include <optional>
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

void walk(const ir::Node& node, unsigned& ordinal, std::vector<MarkdownSite>& out) {
    const unsigned self = ++ordinal;
    if (node.kind == ir::NodeKind::Markdown) {
        out.push_back(MarkdownSite{self, &node});
    }
    for (const ir::Node& child : node.children) {
        walk(child, ordinal, out);
    }
    if (node.item_template) {
        walk(*node.item_template, ordinal, out);
    }
    if (node.fallback) {
        walk(*node.fallback, ordinal, out);
    }
}

const DynamicMetadata* dynamic_source(const NodeEmitState& state, unsigned ordinal) {
    for (const DynamicMetadata& entry : state.dynamic_metadata) {
        if (entry.ordinal == ordinal && entry.field == MetadataField::MarkdownSource) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace

std::vector<MarkdownSite> collect_markdown_sites(const ir::Node& root) {
    std::vector<MarkdownSite> sites;
    unsigned ordinal = 0;
    walk(root, ordinal, sites);
    return sites;
}

void emit_markdown_header_include(CppWriter& writer, const std::vector<MarkdownSite>& sites) {
    if (!sites.empty()) {
        writer.line("#include \"tessera/ui/markdown/markdown_binding.hpp\"");
    }
}

void emit_markdown_declarations(CppWriter& writer, const std::vector<MarkdownSite>& sites) {
    for (const MarkdownSite& site : sites) {
        writer.line("// Markdown document for the node with pre-order index " +
                    std::to_string(site.ordinal) + " (parses once per distinct source).");
        writer.line("std::optional<tessera::ui::markdown::MarkdownBinding> " +
                    markdown_member(site.ordinal) + ";");
    }
}

std::string markdown_member(unsigned ordinal) {
    return "markdown_" + std::to_string(ordinal) + "_";
}

bool emit_markdown_node(NodeEmitContext& context) {
    if (context.node.kind != ir::NodeKind::Markdown) {
        return true;
    }
    const std::string member = markdown_member(context.ordinal);
    const DynamicMetadata* dynamic = dynamic_source(context.state, context.ordinal);
    const ir::Expr* source = context.prop("source");
    std::optional<std::string> literal;
    if (dynamic == nullptr) {
        literal = static_text_value(source);
        if (!literal) {
            return fail(context.error, "`Markdown` node `" + context.node.id +
                                           "` has a dynamic source with no metadata entry");
        }
    }
    context.writer.line("this->" + member + ".emplace(" + context.variable + ".get());");
    if (dynamic != nullptr) {
        context.writer.line("this->" + member + "->set_source(this->" + metadata_member(*dynamic) +
                            "_value_);");
    } else {
        context.writer.line("this->" + member + "->set_source(" + escape_string(*literal) + ");");
    }
    for (const EventAdapter& adapter : context.state.adapters) {
        if (adapter.ordinal == context.ordinal && adapter.markdown_link) {
            context.writer.line("this->" + member + "->set_link_callback(&" + adapter.function +
                                ", this);");
            break;
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
