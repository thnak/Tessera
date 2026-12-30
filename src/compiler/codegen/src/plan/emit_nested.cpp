// SPDX-License-Identifier: MIT

#include "emit_nested.hpp"

#include <algorithm>

namespace tessera::compiler::codegen::internal {

std::string outer_params(const ListTemplate& list) {
    if (list.outer_ordinal == 0) {
        return {};
    }
    return ", Item_" + std::to_string(list.outer_ordinal) + "& tessera_outer, const " +
           list.outer_element_cpp + "& " + list.outer_item + ", std::size_t tessera_outer_index";
}

std::string outer_args(const ListTemplate& list) {
    if (list.outer_ordinal == 0) {
        return {};
    }
    return ", tessera_outer, " + list.outer_item + ", tessera_outer_index";
}

void emit_inner_preamble(CppWriter& writer, const ListTemplate& list) {
    if (list.outer_ordinal == 0) {
        return;
    }
    const std::string table = "list_" + std::to_string(list.ordinal);
    writer.line("// This inner list's table is the outer item's own (one per outer item).");
    for (const char* field :
         {"_items", "_hashes", "_set", "_keys", "_count", "_order_hash", "_order_set"}) {
        writer.line("[[maybe_unused]] auto& " + table + field + "_ = tessera_outer." + table +
                    field + ";");
    }
    writer.line("(void)" + list.outer_item + ";");
    writer.line("(void)tessera_outer_index;");
}

void emit_inner_table_fields(CppWriter& writer, unsigned inner_ordinal) {
    const std::string inner = std::to_string(inner_ordinal);
    writer.line("// The `node::" + inner +
                "` list inside this item: one keyed table per outer item, freed with it.");
    writer.line("std::vector<Item_" + inner + "> list_" + inner + "_items;");
    writer.line("std::vector<std::uint64_t> list_" + inner + "_hashes;");
    writer.line("std::vector<bool> list_" + inner + "_set;");
    writer.line("std::vector<std::string> list_" + inner + "_keys;");
    writer.line("std::size_t list_" + inner + "_count = 0;");
    writer.line("std::uint64_t list_" + inner + "_order_hash = 0;");
    writer.line("bool list_" + inner + "_order_set = false;");
}

bool has_inner_instances(const ListTemplate& outer) {
    return std::any_of(
        outer.inner_lists.begin(), outer.inner_lists.end(),
        [](const ListTemplate::InnerList& inner) { return !inner.instance_ordinals.empty(); });
}

void for_each_inner_instance_row(
    CppWriter& writer, const ListTemplate& outer, std::string_view record,
    const std::function<void(const std::string& row, const std::vector<unsigned>& ordinals)>&
        body) {
    for (const ListTemplate::InnerList& inner : outer.inner_lists) {
        if (inner.instance_ordinals.empty()) {
            continue;
        }
        const std::string row = "tessera_inner_" + std::to_string(inner.ordinal);
        writer.open("for (auto& " + row + " : " + std::string(record) + ".list_" +
                    std::to_string(inner.ordinal) + "_items)");
        body(row, inner.instance_ordinals);
        writer.close("");
    }
}

} // namespace tessera::compiler::codegen::internal
