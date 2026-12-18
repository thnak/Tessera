// SPDX-License-Identifier: MIT

// The names a handler body can read from its parameters (split out of `emit_expr_actions.cpp`,
// which is at the 500-line hard limit): scalar callback payloads, the fields of the event records,
// loop items a handler captured, and the locals of an async effect (an awaited result, the caught
// error).

#include "codegen_internal.hpp"
#include "emit_events.hpp"
#include "emit_handler_captures.hpp"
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
    for (const ir::Param& param : params) {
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
            !param.name.empty() && !handler_leaf_param(param.name)) {
            locals.push_back({param.name, param.name, param.type}); // a scalar callback payload
            continue;
        }
        // Issue #1432 slice 6: a generated custom-element event payload record (`CustomElement_*`)
        // is an ordinary declared aggregate; bind the parameter itself so `e.id` emits `e.id`.
        if (param.type.starts_with("CustomElement_") && !param.name.empty()) {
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
        if ((param.type == "TextChangeEvent" || param.type == "TextSubmitEvent") &&
            !param.name.empty()) {
            // `e.value` of a text field's edit (or submit, the same record): the same string a
            // setter handler stores, so a service call or a condition can read it too (#1221,
            // completed for submit by #1235).
            locals.push_back(
                {param.name + ".value", "std::string(" + param.name + ".value)", "string"});
            // The React-compatible spelling (react-compat.md section 2, #1884): target.value reads
            // the same borrowed text; the C++ record carries it as `target_value`.
            locals.push_back({param.name + ".target.value",
                              "std::string(" + param.name + ".target_value)", "string"});
            continue;
        }
        if ((param.type == "AnimationEvent" || param.type == "TransitionEvent") &&
            !param.name.empty()) {
            // `e.elapsedTime` in seconds; `e.animationName` / `e.propertyName` is the borrowed
            // name, copied to a string for a state setter or a comparison.
            locals.push_back({param.name + ".elapsedTime", param.name + ".elapsed_time", "float"});
            locals.push_back(
                {param.name + (param.type == "AnimationEvent" ? ".animationName" : ".propertyName"),
                 "std::string(" + param.name + ".name)", "string"});
            continue;
        }
        if (param.type == "KeyEvent" && !param.name.empty()) {
            locals.push_back({param.name + ".key", param.name, "KeyName"});
            // The modifier and repeat fields of the record (event_payloads.hpp): a chord test
            // such as Ctrl/Cmd+V reads them directly. `code` stays unexposed: the scene event
            // carries no physical code yet, so the field is always the empty default.
            locals.push_back({param.name + ".ctrl", param.name + ".ctrl", "bool"});
            locals.push_back({param.name + ".meta", param.name + ".meta", "bool"});
            locals.push_back({param.name + ".shift", param.name + ".shift", "bool"});
            locals.push_back({param.name + ".alt", param.name + ".alt", "bool"});
            locals.push_back({param.name + ".repeat", param.name + ".repeat", "bool"});
            continue;
        }
        if ((param.type == "PointerEvent" || param.type == "ClickEvent") && !param.name.empty()) {
            // Node-local logical px (the binding adapter maps the position into the bound node's
            // box space), so `e.x / e.width` is a fraction of the node's own box (issue #1729).
            locals.push_back({param.name + ".x", param.name + ".x", "float"});
            locals.push_back({param.name + ".y", param.name + ".y", "float"});
            locals.push_back({param.name + ".width", param.name + ".width", "float"});
            locals.push_back({param.name + ".height", param.name + ".height", "float"});
            // The pointer identity and modifier state of the record (#1728): `pointerId` is the
            // uint32 device id, `button` the schema's code (0 left, 1 middle, 2 right, 3 back,
            // 4 forward, 5 other; `common-and-events.md` section 2). The C++ `PointerButton`
            // enumerator order differs (Left, Right, Middle), so the code is spelled out rather
            // than cast. A callback prop carries the same record, so a drag that crosses a
            // component boundary keeps the id it started with.
            locals.push_back({param.name + ".pointerId",
                              "static_cast<int>(" + param.name + ".pointer_id)", "int"});
            locals.push_back(
                {param.name + ".button",
                 "(" + param.name +
                     ".button == tessera::ui::PointerButton::Left ? 0 : " + param.name +
                     ".button == tessera::ui::PointerButton::Middle ? 1 : " + param.name +
                     ".button == tessera::ui::PointerButton::Right ? 2 : " + param.name +
                     ".button == tessera::ui::PointerButton::Back ? 3 : " + param.name +
                     ".button == tessera::ui::PointerButton::Forward ? 4 : " + param.name +
                     ".button == tessera::ui::PointerButton::Other ? 5 : -1)",
                 "int"});
            locals.push_back({param.name + ".shift", param.name + ".shift", "bool"});
            locals.push_back({param.name + ".ctrl", param.name + ".ctrl", "bool"});
            locals.push_back({param.name + ".alt", param.name + ".alt", "bool"});
            locals.push_back({param.name + ".meta", param.name + ".meta", "bool"});
            continue;
        }
        if (param.type == "ContextMenuEvent" && !param.name.empty()) {
            // Issue #1327: the request position (node centre for a keyboard request, where there
            // is no pointer) and whether the keyboard asked. `sceneX`/`sceneY` are the same point
            // in scene (window logical px) coordinates -- what `<Overlay anchorPoint>` wants --
            // carried on the event because `x`/`y` reach a binding already mapped into box space.
            locals.push_back({param.name + ".x", param.name + ".x", "float"});
            locals.push_back({param.name + ".y", param.name + ".y", "float"});
            locals.push_back({param.name + ".sceneX", param.name + ".scene_x", "float"});
            locals.push_back({param.name + ".sceneY", param.name + ".scene_y", "float"});
            // The handler node's extent (issue #1729), like the pointer records.
            locals.push_back({param.name + ".width", param.name + ".width", "float"});
            locals.push_back({param.name + ".height", param.name + ".height", "float"});
            locals.push_back({param.name + ".keyboard", param.name + ".keyboard", "bool"});
            continue;
        }
        if (param.type == "LongPressEvent" && !param.name.empty()) {
            // The press position in node-local logical px and the held duration in seconds when
            // the long press fired (issue #1328); `width`/`height` are the bound node's extent
            // (issue #1729), like the pointer records.
            locals.push_back({param.name + ".x", param.name + ".x", "float"});
            locals.push_back({param.name + ".y", param.name + ".y", "float"});
            locals.push_back({param.name + ".width", param.name + ".width", "float"});
            locals.push_back({param.name + ".height", param.name + ".height", "float"});
            locals.push_back({param.name + ".duration", param.name + ".duration", "float"});
            continue;
        }

        if (param.type == "ScrollEvent" && !param.name.empty()) {
            // Issue #1617: the live offset/metrics a scroll-spy or a paging control reads
            // (Carousel's nav buttons and fade edges). The C++ record spells them snake_case;
            // the TSX record spells camelCase.
            locals.push_back({param.name + ".offsetX", param.name + ".offset_x", "float"});
            locals.push_back({param.name + ".offsetY", param.name + ".offset_y", "float"});
            locals.push_back(
                {param.name + ".viewportWidth", param.name + ".viewport_width", "float"});
            locals.push_back(
                {param.name + ".viewportHeight", param.name + ".viewport_height", "float"});
            locals.push_back(
                {param.name + ".contentWidth", param.name + ".content_width", "float"});
            locals.push_back(
                {param.name + ".contentHeight", param.name + ".content_height", "float"});
            continue;
        }
        if (param.type == "WheelEvent" && !param.name.empty()) {
            // The platform wheel delta in wheel units (web sign); the default scroll is suppressed
            // by a native handler's `prevent_default` only.
            locals.push_back({param.name + ".deltaX", param.name + ".delta_x", "float"});
            locals.push_back({param.name + ".deltaY", param.name + ".delta_y", "float"});
            continue;
        }
        if (param.type == "ImageLoadEvent" && !param.name.empty()) {
            // `e.index` of an Image onLoad result: the winning candidate index (#1358).
            locals.push_back({param.name + ".index", param.name + ".index", "int"});
            continue;
        }
        if (!param.name.empty() && param.name.find('_') != std::string::npos &&
            handler_leaf_param(param.name) && param.type != "SizeChangeEvent" &&
            find_payload(param.type) == nullptr && !handler_is_whole_capture(param, params)) {
            // Issue #1239: a field-granular loop capture. The handler parameter is named for the
            // dotted path it stands for (`n_id` for `n.id`, `n_meta_id` for `n.meta.id`), so the
            // dotted read in the body resolves to the parameter of that name. A whole-name loop
            // item whose own name contains `_` (`my_row`) keeps the whole-name binding below: it
            // is the sole capture param for its stem, while a leaf capture's stem also appears as
            // the root of the dotted reads the body performs — distinguished here because the
            // whole capture's param type is the item type itself.
            std::string dotted = param.name;
            for (char& c : dotted) {
                if (c == '_') {
                    c = '.';
                }
            }
            locals.push_back({dotted, param.name, param.type});
            continue;
        }
        if (param.type != "SizeChangeEvent" && !param.name.empty() &&
            find_payload(param.type) == nullptr) {
            // A loop item of a record or list type captured by a handler (issue #1196).
            locals.push_back({param.name, param.name, param.type});
            continue;
        }
        if (param.type != "SizeChangeEvent" || param.name.empty()) {
            continue;
        }
        locals.push_back({param.name + ".width", param.name + ".width", "float"});
        locals.push_back({param.name + ".height", param.name + ".height", "float"});
        locals.push_back({param.name + ".contentWidth", param.name + ".content_width", "float"});
        locals.push_back({param.name + ".contentHeight", param.name + ".content_height", "float"});
    }
    return locals;
}

} // namespace tessera::compiler::codegen::internal
