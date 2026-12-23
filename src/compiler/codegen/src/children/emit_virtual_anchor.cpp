// SPDX-License-Identifier: MIT

#include "emit_virtual_anchor.hpp"
#include "expr/value_ops.hpp"
#include "plan/emit_dynamic_plan_query.hpp"

namespace tessera::compiler::codegen::internal {
namespace {

std::string columns_of(const ListTemplate& collection) {
    return collection.container->kind == ir::NodeKind::VirtualGrid ? " / tessera_columns" : "";
}

} // namespace

bool emit_virtual_anchor_find(CppWriter& writer, const ir::Component& component,
                              std::span<const ir::RecordType> records,
                              const ListTemplate& collection, std::string& error) {
    const std::string table = item_table_prefix(collection);
    LocalBindings locals;
    locals.push_back(LocalBinding{collection.item, collection.item, collection.element_type});
    if (!collection.index.empty()) {
        locals.push_back(LocalBinding{collection.index, "static_cast<int>(tessera_i)", "int"});
    }
    writer.line("// Key anchoring (virtualization-v1.md section 6): find the item that was at the");
    writer.line("// viewport top, or the next one that survived.");
    writer.open("const auto tessera_key_hash = [&](std::size_t tessera_i)");
    writer.line("const " + collection.element_cpp + "& " + collection.item +
                " = tessera_source[tessera_i];");
    writer.line("std::uint64_t tessera_key_bits = tessera::ui::kEffectHashSeed;");
    if (!emit_value_ops(writer, *collection.node->key, component, records, locals,
                        "tessera_key_bits", "", error)) {
        return false;
    }
    writer.line("return tessera_key_bits;");
    writer.close(";");
    writer.line("std::size_t tessera_anchor_from = 0;");
    writer.line("std::size_t tessera_anchor_to = 0;");
    writer.line("float tessera_anchor_old_offset = 0.0f;");
    writer.line("bool tessera_anchor_moved = false;");
    writer.open("if (" + table + "_anchor_count_ > 0 && tessera_scroll > 0.0f && " + table +
                "_->overflow_anchor() != tessera::ui::OverflowAnchor::None && !(" + table +
                "_anchor_item_ < tessera_total && tessera_key_hash(" + table +
                "_anchor_item_) == " + table + "_anchor_keys_[0]))");
    writer.open("for (std::size_t tessera_k = 0; tessera_k < " + table +
                "_anchor_count_ && !tessera_anchor_moved; ++tessera_k)");
    writer.open("for (std::size_t tessera_i = 0; tessera_i < tessera_total; ++tessera_i)");
    writer.open("if (tessera_key_hash(tessera_i) == " + table + "_anchor_keys_[tessera_k])");
    writer.line("tessera_anchor_from = " + table + "_anchor_item_ + tessera_k;");
    writer.line("tessera_anchor_to = tessera_i;");
    writer.line("tessera_anchor_old_offset =");
    writer.line("    " + table + "_geometry_.item_offset(tessera_anchor_from" +
                columns_of(collection) + ");");
    writer.line("tessera_anchor_moved = true;");
    writer.line("break;");
    writer.close("");
    writer.close("");
    writer.close("");
    writer.close("");
    return true;
}

void emit_virtual_anchor_apply(CppWriter& writer, const ListTemplate& collection) {
    const std::string table = item_table_prefix(collection);
    const std::string columns = columns_of(collection);
    writer.open("if (tessera_anchor_moved)");
    writer.line("// The measured sizes move with their items, so do the window's slots.");
    writer.line("const std::size_t tessera_row_from = tessera_anchor_from" + columns + ";");
    writer.line("const std::size_t tessera_row_to = tessera_anchor_to" + columns + ";");
    writer.open("if (tessera_row_to > tessera_row_from)");
    writer.line("(void)" + table + "_geometry_.insert(0, tessera_row_to - tessera_row_from);");
    writer.close("");
    writer.open("else if (tessera_row_to < tessera_row_from)");
    writer.line("(void)" + table + "_geometry_.remove(0, tessera_row_from - tessera_row_to);");
    writer.close("");
    writer.line(table + "_geometry_count_ = " + table + "_geometry_.item_count();");
    writer.line(table + "_first_ = tessera_anchor_to + " + table + "_first_ > tessera_anchor_from");
    writer.line("    ? tessera_anchor_to + " + table + "_first_ - tessera_anchor_from");
    writer.line("    : 0;");
    writer.close("");
    writer.open("if (tessera_rows != " + table + "_geometry_count_)");
    writer.open("if (!" + table + "_geometry_.set_count(tessera_rows))");
    writer.line("return false;");
    writer.close("");
    writer.line(table + "_geometry_count_ = tessera_rows;");
    writer.close("");
    writer.open("if (tessera_anchor_moved)");
    writer.line("tessera_scroll +=");
    writer.line("    " + table + "_geometry_.item_offset(tessera_anchor_to" + columns +
                ") - tessera_anchor_old_offset;");
    writer.open("if (tessera_scroll < 0.0f)");
    writer.line("tessera_scroll = 0.0f;");
    writer.close("");
    writer.close("");
}

void emit_virtual_anchor_record(CppWriter& writer, const ListTemplate& collection) {
    const std::string table = item_table_prefix(collection);
    const std::string scale =
        collection.container->kind == ir::NodeKind::VirtualGrid ? " * tessera_columns" : "";
    writer.line(table + "_anchor_item_ =");
    writer.line("    " + table + "_geometry_.index_at_offset(tessera_scroll)" + scale + ";");
    writer.line(table + "_anchor_count_ = 0;");
    writer.open("for (std::size_t tessera_i = " + table +
                "_anchor_item_; tessera_i < tessera_total && " + table + "_anchor_count_ < " +
                table + "_anchor_keys_.size(); ++tessera_i)");
    writer.line(table + "_anchor_keys_[" + table +
                "_anchor_count_++] = tessera_key_hash(tessera_i);");
    writer.close("");
}

} // namespace tessera::compiler::codegen::internal
