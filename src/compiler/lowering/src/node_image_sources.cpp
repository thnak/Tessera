// SPDX-License-Identifier: MIT

// ADR-092 (#1299): an `Image` `sources` attribute -- the structured responsive source list the
// `<picture>` rewrite writes -- fills `Node::image_sources` directly. It is not a generic prop
// because a record-value array has no plain expression form. Split from node_attributes.cpp, which
// is at its size budget.

#include "node_lowering_internal.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

// The `{ key: value }` member `key`, or null when absent.
const jsx::Expr* object_member(const jsx::Expr& object, std::string_view key) {
    for (const jsx::ObjectProperty& property : object.properties) {
        if (property.key == key) {
            return property.value.get();
        }
    }
    return nullptr;
}

// A string-literal member `key`, or null when absent or not a string.
std::optional<std::string> string_member(const jsx::Expr& object, std::string_view key) {
    const jsx::Expr* value = object_member(object, key);
    if (value == nullptr || value->kind != jsx::ExprKind::String) {
        return std::nullopt;
    }
    return value->text;
}

} // namespace

bool try_apply_sources(NodeState& state, const jsx::Expr& value, jsx::Span span, ir::Node& node) {
    if (value.kind != jsx::ExprKind::Array) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`sources` takes an array of source groups (ADR-092)", span);
        return false;
    }
    for (const jsx::ExprPtr& group_expr : value.operands) {
        if (!group_expr || group_expr->kind != jsx::ExprKind::Object) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED", "each `sources` group is an object literal",
                      span);
            return false;
        }
        ir::ImageSourceGroup group;
        if (const jsx::Expr* media = object_member(*group_expr, "media")) {
            if (media->kind != jsx::ExprKind::String) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED", "a group's `media` is a string literal",
                          span);
                return false;
            }
            group.media = media->text;
        }
        if (const auto text = string_member(*group_expr, "sizes")) {
            group.sizes = *text;
        }
        if (const auto text = string_member(*group_expr, "type")) {
            group.type = *text;
        }
        const jsx::Expr* candidates = object_member(*group_expr, "candidates");
        if (candidates == nullptr || candidates->kind != jsx::ExprKind::Array) {
            fail_node(state, "TESSERA_IR_MALFORMED", "a group needs a `candidates` array", span);
            return false;
        }
        for (const jsx::ExprPtr& file_expr : candidates->operands) {
            if (!file_expr || file_expr->kind != jsx::ExprKind::Object) {
                fail_node(state, "TESSERA_IR_MALFORMED",
                          "each source candidate is an object literal", span);
                return false;
            }
            const auto src = string_member(*file_expr, "src");
            if (!src) {
                fail_node(state, "TESSERA_IR_MALFORMED", "a source candidate needs a `src` string",
                          span);
                return false;
            }
            ir::ImageSourceFile file;
            file.src = *src;
            if (const jsx::Expr* x = object_member(*file_expr, "x"); x != nullptr) {
                if (x->kind != jsx::ExprKind::Number || !(x->number > 0.0)) {
                    fail_node(state, "TESSERA_IR_MALFORMED", "a candidate `x` is a positive number",
                              span);
                    return false;
                }
                file.x = static_cast<float>(x->number);
            }
            if (const jsx::Expr* w = object_member(*file_expr, "w"); w != nullptr) {
                if (w->kind != jsx::ExprKind::Number || !(w->number >= 1.0)) {
                    fail_node(state, "TESSERA_IR_MALFORMED",
                              "a candidate `w` is a positive integer", span);
                    return false;
                }
                file.w = static_cast<std::uint32_t>(w->number);
            }
            group.candidates.push_back(std::move(file));
        }
        node.image_sources.push_back(std::move(group));
    }
    return true;
}

} // namespace tessera::compiler::lowering::internal
