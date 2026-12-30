// SPDX-License-Identifier: MIT

// The readable fields of each event payload record (jsx-intrinsics-v1 common-and-events.md section
// 2 and section 3 rule 3): every field the schema promises is exposed to handler expressions as a
// C++ expression naming the generated record member. Split from `emit_payload_locals.cpp` so each
// table stays small. A field that has no expression form yet is an explicit `error` entry, so the
// diagnostic names the record and field rather than failing as an undeclared cell (#1235).

#include "emit_payload_fields.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

// The schema's `pointerType` string-literal union: mouse/touch/pen from the pointer kind, plus
// keyboard/assistive for a synthesized click (event_payloads.hpp).
std::string pointer_type_expr(const std::string& name, bool click) {
    std::string out = "std::string(";
    if (click) {
        out += name + ".source == tessera::ui::ClickSource::Keyboard ? \"keyboard\" : " + name +
               ".source == tessera::ui::ClickSource::Accessibility ? \"assistive\" : ";
    }
    out += name + ".pointer_kind == tessera::ui::PointerKind::Touch ? \"touch\" : " + name +
           ".pointer_kind == tessera::ui::PointerKind::Pen ? \"pen\" : \"mouse\")";
    return out;
}

// The schema's numeric `button` code (0 left, 1 middle, 2 right, 3 back, 4 forward, 5 other): the
// C++ `PointerButton` enumerator order differs (Left, Right, Middle), so the code is spelled out
// rather than cast.
std::string button_code_expr(const std::string& name) {
    return "(" + name + ".button == tessera::ui::PointerButton::Left ? 0 : " + name +
           ".button == tessera::ui::PointerButton::Middle ? 1 : " + name +
           ".button == tessera::ui::PointerButton::Right ? 2 : " + name +
           ".button == tessera::ui::PointerButton::Back ? 3 : " + name +
           ".button == tessera::ui::PointerButton::Forward ? 4 : " + name +
           ".button == tessera::ui::PointerButton::Other ? 5 : -1)";
}

void add_modifiers(LocalBindings& locals, std::string_view name) {
    const std::string param(name);
    locals.push_back({param + ".shift", param + ".shift", "bool"});
    locals.push_back({param + ".ctrl", param + ".ctrl", "bool"});
    locals.push_back({param + ".alt", param + ".alt", "bool"});
    locals.push_back({param + ".meta", param + ".meta", "bool"});
}

// JSX field, MediaEventInfo member.
constexpr std::pair<std::string_view, std::string_view> kMediaNumbers[] = {
    {"position", "position"},
    {"duration", "duration"},
    {"buffered", "buffered"},
    {"seekableStart", "seekable_start"},
    {"seekableEnd", "seekable_end"},
    {"liveLatency", "live_latency"},
    {"rate", "rate"},
    {"volume", "volume"},
};
constexpr std::pair<std::string_view, std::string_view> kMediaFlags[] = {
    {"isLive", "is_live"},  {"playing", "playing"}, {"buffering", "buffering"},
    {"stalled", "stalled"}, {"muted", "muted"},
};
constexpr std::pair<std::string_view, std::string_view> kMediaTexts[] = {
    {"quality", "quality"}, {"variant", "variant"}, {"audioTrack", "audio_track"},
    {"code", "code"},       {"message", "message"},
};

} // namespace

void append_payload_record_locals(std::string_view record, std::string_view name,
                                  LocalBindings& locals) {
    const std::string param(name);
    // The bare parameter is not a value expression (whole-record use is a callback prop or a
    // setter reference's action); the entry lets expression emission name the record when a bare
    // `e` or an unexposed `e.field` reaches it.
    locals.push_back({param, {}, std::string(record), {}, true});
    const auto field = [&](std::string_view jsx_name, std::string cpp, std::string ir_type) {
        locals.push_back({param + "." + std::string(jsx_name), std::move(cpp), std::move(ir_type)});
    };

    if (record == "TextChangeEvent" || record == "TextSubmitEvent") {
        // `value` is the Tessera form and `target.value` the React form (#1221, #1235, #1884).
        field("value", "std::string(" + param + ".value)", "string");
        field("target.value", "std::string(" + param + ".target_value)", "string");
        return;
    }
    if (record == "TextSelection") {
        field("anchor", "static_cast<int>(" + param + ".anchor)", "int");
        field("focus", "static_cast<int>(" + param + ".focus)", "int");
        return;
    }
    if (record == "CompositionEvent") {
        field("text", "std::string(" + param + ".text)", "string");
        field("start", "static_cast<int>(" + param + ".start)", "int");
        field("end", "static_cast<int>(" + param + ".end)", "int");
        return;
    }
    if (record == "AnimationEvent" || record == "TransitionEvent") {
        field("elapsedTime", param + ".elapsed_time", "float");
        field(record == "AnimationEvent" ? "animationName" : "propertyName",
              "std::string(" + param + ".name)", "string");
        return;
    }
    if (record == "KeyEvent") {
        // `e.key == "Escape"` is special-cased in emit_expr through the KeyName local.
        locals.push_back({param + ".key", param, "KeyName"});
        field("repeat", param + ".repeat", "bool");
        field("rtl", param + ".rtl", "bool");
        // `e.target === e.currentTarget` is special-cased in emit_expr the same way.
        for (const char* node : {".target", ".currentTarget"}) {
            locals.push_back({param + node, param, "KeyTarget",
                              "`" + param + node +
                                  "` of `KeyEvent` can only be compared with the other of "
                                  "`target` and `currentTarget`"});
        }
        add_modifiers(locals, name);
        locals.push_back(
            {param + ".code",
             {},
             "string",
             "the `code` field of `KeyEvent` cannot be read in an expression: the scene "
             "event does not carry the physical key code yet"});
        return;
    }
    if (record == "PointerEvent" || record == "ClickEvent") {
        // Node-local logical px, width/height the bound node's border box (#1729), pointerId and
        // button (#1728).
        for (const char* axis : {"x", "y", "width", "height"}) {
            field(axis, param + "." + axis, "float");
        }
        field("pointerId", "static_cast<int>(" + param + ".pointer_id)", "int");
        field("pointerType", pointer_type_expr(param, record == "ClickEvent"), "string");
        field("button", button_code_expr(param), "int");
        field("rtl", param + ".rtl", "bool");
        add_modifiers(locals, name);
        return;
    }
    if (record == "ContextMenuEvent") {
        field("x", param + ".x", "float");
        field("y", param + ".y", "float");
        field("width", param + ".width", "float");
        field("height", param + ".height", "float");
        field("sceneX", param + ".scene_x", "float");
        field("sceneY", param + ".scene_y", "float");
        field("keyboard", param + ".keyboard", "bool");
        return;
    }
    if (record == "LongPressEvent") {
        field("x", param + ".x", "float");
        field("y", param + ".y", "float");
        field("width", param + ".width", "float");
        field("height", param + ".height", "float");
        field("pointerId", "static_cast<int>(" + param + ".pointer_id)", "int");
        field("pointerType", pointer_type_expr(param, false), "string");
        field("button", button_code_expr(param), "int");
        field("duration", param + ".duration", "float");
        field("isPrimary", param + ".is_primary", "bool");
        add_modifiers(locals, name);
        return;
    }
    if (record == "GestureEvent") {
        field("phase", "std::string(tessera::ui::gesture_phase_name(" + param + ".phase))",
              "string");
        field("x", param + ".x", "float");
        field("y", param + ".y", "float");
        field("velocityX", param + ".velocity_x", "float");
        field("velocityY", param + ".velocity_y", "float");
        field("scale", param + ".scale", "float");
        field("rotation", param + ".rotation", "float");
        field("pointerKind",
              "std::string(tessera::ui::pointer_kind_name(" + param + ".pointer_kind))", "string");
        return;
    }
    if (record == "ScrollEvent") {
        field("offsetX", param + ".offset_x", "float");
        field("offsetY", param + ".offset_y", "float");
        field("viewportWidth", param + ".viewport_width", "float");
        field("viewportHeight", param + ".viewport_height", "float");
        field("contentWidth", param + ".content_width", "float");
        field("contentHeight", param + ".content_height", "float");
        return;
    }
    if (record == "WheelEvent") {
        field("deltaX", param + ".delta_x", "float");
        field("deltaY", param + ".delta_y", "float");
        add_modifiers(locals, name);
        return;
    }
    if (record == "ImageLoadEvent") {
        field("index", param + ".index", "int");
        return;
    }
    if (record == "SizeChangeEvent") {
        field("width", param + ".width", "float");
        field("height", param + ".height", "float");
        field("contentWidth", param + ".content_width", "float");
        field("contentHeight", param + ".content_height", "float");
        return;
    }
    if (record == "MediaEvent") {
        for (const auto& [jsx_name, member] : kMediaNumbers) {
            field(jsx_name, param + "." + std::string(member), "double");
        }
        field("width", "static_cast<int>(" + param + ".width)", "int");
        field("height", "static_cast<int>(" + param + ".height)", "int");
        for (const auto& [jsx_name, member] : kMediaFlags) {
            field(jsx_name, param + "." + std::string(member), "bool");
        }
        for (const auto& [jsx_name, member] : kMediaTexts) {
            field(jsx_name, "std::string(" + param + "." + std::string(member) + ")", "string");
        }
        return;
    }
    if (record == "ErrorInfo") {
        field("code", "std::string(" + param + ".code)", "string");
        field("message", "std::string(" + param + ".message)", "string");
    }
    // FocusEvent has no fields; any other payload record keeps only the base entry.
}

} // namespace tessera::compiler::codegen::internal
