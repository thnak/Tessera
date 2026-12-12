// SPDX-License-Identifier: MIT

// The names a handler body can read from its parameters (split out of `emit_expr_actions.cpp`,
// which is at the 500-line hard limit): scalar callback payloads, the fields of the event records,
// loop items a handler captured, and the locals of an async effect (an awaited result, the caught
// error).

#include "codegen_internal.hpp"
#include "emit_events.hpp"

#include <span>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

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
        if ((param.type == "int" || param.type == "float" || param.type == "bool" ||
             param.type == "string") &&
            !param.name.empty()) {
            locals.push_back({param.name, param.name, param.type}); // a scalar callback payload
            continue;
        }
        if (param.type == "error" && !param.name.empty()) {
            // The caught error of an async effect's `catch (e)` (issue #1524): a string, the
            // error text; `e.message` reads the same string.
            locals.push_back({param.name, param.name, "string"});
            locals.push_back({param.name + ".message", param.name, "string"});
            continue;
        }
        if (param.type == "TextChangeEvent" && !param.name.empty()) {
            // `e.value` of a text field's edit: the same string a setter handler stores, so a
            // service call or a condition can read it too (#1221).
            locals.push_back(
                {param.name + ".value", "std::string(" + param.name + ".value)", "string"});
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
            // box space), so `e.x / width` is a fraction of the node's own box.
            locals.push_back({param.name + ".x", param.name + ".x", "float"});
            locals.push_back({param.name + ".y", param.name + ".y", "float"});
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
            locals.push_back({param.name + ".keyboard", param.name + ".keyboard", "bool"});
            continue;
        }
        if (param.type == "LongPressEvent" && !param.name.empty()) {
            // The press position in node-local logical px and the held duration in seconds when
            // the long press fired (issue #1328).
            locals.push_back({param.name + ".x", param.name + ".x", "float"});
            locals.push_back({param.name + ".y", param.name + ".y", "float"});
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
