// SPDX-License-Identifier: MIT

// The names a handler body can read from its parameters (split out of `emit_expr_actions.cpp`,
// which is at the 500-line hard limit): scalar callback payloads, the fields of the event records,
// loop items a handler captured, and the locals of an async effect (an awaited result, the caught
// error).

#include "emit_payload_fields.hpp"
#include "emit_payload_locals.hpp"
#include "emit_render_reads.hpp"
#include "events/emit_events.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// Issue #1239: true when `name` is a leaf-capture parameter name (`handler_leaf_param_name`
// output): a loop-item stem, then one or more `_member` segments, each a non-empty identifier
// chunk. A whole-name loop item whose own name contains `_` (e.g. `my_row`) is not mistaken for
// one unless its stem is also a declared loop name — the caller's param list carries only handler
// params and capture params, and a capture param reaches here only through `handler_action_params`.
bool handler_leaf_param(std::string_view name) {
    if (name.find('_') == std::string_view::npos || name.front() == '_' || name.back() == '_') {
        return false;
    }
    std::string_view rest = name;
    while (!rest.empty()) {
        const std::size_t next = rest.find('_');
        const std::string_view chunk = next == std::string_view::npos ? rest : rest.substr(0, next);
        if (chunk.empty()) {
            return false;
        }
        rest = next == std::string_view::npos ? std::string_view{} : rest.substr(next + 1);
    }
    return true;
}

// Issue #1239: a `_`-named capture param is a leaf capture (`n_id` for `n.id`), minted only by
// `handler_action_params` for a field-granular capture. A whole-name loop item whose own name
// contains `_` (`my_row`) is also `_`-named, so this predicate cannot distinguish the two from
// the name alone — and does not need to: the leaf binding (`my.row` -> `my_row`) never matches a
// body read of the whole item (`my_row.id` keeps its underscore), and the whole-name binding
// below resolves that read through the dotted fallback in `emit_expr` (exact root `my_row` plus
// `.id`). The leaf binding is therefore unconditional for `_`-named capture params.
bool handler_is_whole_capture(const ir::Param&, std::span<const ir::Param>) {
    return false;
}

} // namespace

// `e.width`, `e.contentHeight`, ...: the fields of a SizeChangeEvent parameter, spelled the way the
// C++ record names them, so an expression like `e.width >= 600` has a C++ form. `e.x`/`e.y` of a
// PointerEvent or ClickEvent are read the same way (issue #532).
LocalBindings payload_field_locals(std::span<const ir::Param> params) {
    LocalBindings locals;
    bool captures = false;
    bool loops = false;
    for (const ir::Param& param : params) {
        if (param.type == kActionLoopBoundary) {
            loops = true;
            continue;
        }
        if (loops) {
            locals.push_back({param.name, param.name, param.type});
            continue;
        }
        if (is_render_read(param)) {
            locals.push_back({param.name, render_copy_name(param.name), param.type});
            continue;
        }
        if (param.type == kActionCaptureBoundary) {
            captures = true;
            continue;
        }
        if (param.type == kActionCaptureEnd) {
            captures = false;
            continue;
        }
        if (captures) {
            // List-template captures appended by handler_action_params: either a field-granular
            // leaf named for its dotted path (`n_id` for `n.id`) or a whole item/index.
            if (!param.name.empty() && param.name.find('_') != std::string::npos &&
                handler_leaf_param(param.name) && find_payload(param.type) == nullptr &&
                !handler_is_whole_capture(param, params)) {
                std::string dotted = param.name;
                for (char& c : dotted) {
                    if (c == '_') {
                        c = '.';
                    }
                }
                locals.push_back({dotted, param.name, param.type});
            } else if (!param.name.empty()) {
                locals.push_back({param.name, param.name, param.type});
            }
            continue;
        }
        if (param.type.starts_with("settled<") && param.type.ends_with('>') &&
            !param.name.empty()) {
            // A member of `Promise.allSettled` (ADR-124 slice 6): `ok` first, then the value or
            // the error text of the child.
            locals.push_back({param.name + ".ok", param.name + ".ok", "bool"});
            locals.push_back({param.name + ".value", param.name + ".value",
                              param.type.substr(8, param.type.size() - 9)});
            locals.push_back({param.name + ".error", param.name + ".error", "string"});
            continue;
        }
        if ((param.type == "int" || ir::is_floating_type(param.type) || param.type == "bool" ||
             param.type == "string") &&
            !param.name.empty()) {
            locals.push_back({param.name, param.name, param.type}); // a scalar callback payload
            continue;
        }
        // Issue #1432 slice 6: a generated custom-element event payload record (`CustomElement_*`)
        // or the generic input `ElementEvent` record is an ordinary declared aggregate; bind the
        // parameter itself so `e.id` / `e.x` emits `e.id` / `e.x`.
        if ((param.type.starts_with("CustomElement_") || param.type == "ElementEvent") &&
            !param.name.empty()) {
            locals.push_back({param.name, param.name, param.type});
            continue;
        }
        if (param.type == "error" && !param.name.empty()) {
            // The caught error of an async effect's `catch (e)` (issue #1524): a string, the
            // error text; `e.message` reads the same string.
            locals.push_back({param.name, param.name, "string"});
            locals.push_back({param.name + ".message", param.name, "string"});
            continue;
        }
        if (find_payload(param.type) != nullptr && !param.name.empty()) {
            // Every event payload record exposes its readable fields (emit_payload_fields.cpp);
            // the base entry lets an unsupported field read report a named payload diagnostic.
            append_payload_record_locals(param.type, param.name, locals);
            continue;
        }
        // An awaited or decoded value of an async body (issue #1524, ADR-075): a list, record or
        // optional local of the coroutine, read by its own name.
        if (!param.name.empty() && !param.type.empty()) {
            locals.push_back({param.name, param.name, param.type});
        }
    }
    return locals;
}

} // namespace tessera::compiler::codegen::internal
