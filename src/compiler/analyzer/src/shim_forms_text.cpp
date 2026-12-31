// SPDX-License-Identifier: MIT

// The text half of the forms codemod (forms_codemod.hpp): spelling of the pieces the shim
// synthesizes, and the application of the recorded edits to the source.

#include "shim_forms.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim::forms {

std::string js_string(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
        }
        out += c == '\n' ? std::string("\\n") : std::string(1, c);
    }
    return out + "\"";
}

std::string handler_text(std::string_view name, std::string_view setter, std::string_view kind) {
    std::string body = "e.value";
    if (kind == "flag") {
        body = "e.value === \"1\"";
    } else if (kind == "count") {
        body = "parseIntOr(e.value, 0)";
    }
    return "const " + std::string(name) + " = (e: TextChangeEvent) => " + std::string(setter) +
           "(" + body + ");";
}

std::string state_text(std::string_view state, std::string_view setter, std::string_view type,
                       std::string_view initial) {
    return "const [" + std::string(state) + ", " + std::string(setter) + "] = useState<" +
           std::string(type) + ">(" + std::string(initial) + ");";
}

std::string field_open_text(const FieldSpec& spec, std::string_view mirror_handler_name,
                            std::string_view form_value, std::string_view trigger) {
    std::string out = "<Field name=" + js_string(spec.name);
    if (spec.has_required) {
        out += " required";
    }
    if (!spec.validators.empty()) {
        out += " validators={[";
        for (std::size_t index = 0; index < spec.validators.size(); ++index) {
            out += (index == 0 ? "" : ", ") + js_string(spec.validators[index]);
        }
        out += "]}";
    }
    if (!mirror_handler_name.empty()) {
        out += " onValidate={" + std::string(mirror_handler_name) + "}";
    }
    if (!form_value.empty()) {
        out += " formValue={" + std::string(form_value) + "}";
    }
    if (!trigger.empty()) {
        out += " triggerKey={" + std::string(trigger) + "}";
    }
    return out + ">";
}

std::string form_attrs_text(const FormContext& context, const std::vector<std::string>& seeds) {
    std::string out = "initial={[";
    for (std::size_t index = 0; index < seeds.size(); ++index) {
        out += (index == 0 ? "" : ", ") + js_string(seeds[index]);
    }
    out += "]} validateOnSubmit";
    if (!context.reset_state.empty()) {
        out += " resetKey={" + context.reset_state + "}";
    }
    if (context.reset_values) {
        out += std::string(" resetValues={") + kResetValuesState + "}";
    }
    if (context.validate_key) {
        out += std::string(" validateKey={") + kValidateKeyState + "}";
    }
    for (const FlagState& flag : context.flags) {
        out += " " + flag.prop + "={" + flag.handler + "}";
    }
    return out + " onSubmit={";
}

std::string cut_text(std::string_view source, const Span& outer, std::vector<Span> cuts) {
    std::sort(cuts.begin(), cuts.end(),
              [](const Span& a, const Span& b) { return a.offset < b.offset; });
    std::string out;
    std::uint32_t at = outer.offset;
    for (const Span& cut : cuts) {
        std::uint32_t from = cut.offset;
        while (from > at && (source[from - 1] == ' ' || source[from - 1] == '\t')) {
            --from;
        }
        out.append(source.substr(at, from - at));
        at = cut.end();
    }
    out.append(source.substr(at, outer.end() - at));
    return out;
}

Span with_semicolon(std::string_view source, const Span& span) {
    Span widened = span;
    if (span.end() < source.size() && source[span.end()] == ';') {
        ++widened.length;
    }
    return widened;
}

Span with_line(std::string_view source, const Span& span) {
    Span widened = with_semicolon(source, span);
    std::uint32_t end = widened.end();
    if (end < source.size() && source[end] == '\r') {
        ++end;
    }
    if (end < source.size() && source[end] == '\n') {
        ++end;
    }
    widened.length = end - widened.offset;
    return widened;
}

std::optional<std::string> apply_edits(std::string_view source, std::vector<TextEdit> edits,
                                       std::string* why) {
    // An insertion at the offset where a deletion starts goes first.
    std::stable_sort(edits.begin(), edits.end(), [](const TextEdit& a, const TextEdit& b) {
        return a.offset < b.offset || (a.offset == b.offset && a.length == 0 && b.length != 0);
    });
    std::string out;
    std::uint32_t at = 0;
    for (const TextEdit& edit : edits) {
        if (edit.offset < at || edit.offset + edit.length > source.size()) {
            if (why != nullptr) {
                *why = "edit at " + std::to_string(edit.offset) + "+" +
                       std::to_string(edit.length) + " starts before " + std::to_string(at) +
                       "; edits:";
                for (const TextEdit& each : edits) {
                    *why += " [" + std::to_string(each.offset) + "+" + std::to_string(each.length) +
                            "]";
                }
            }
            return std::nullopt;
        }
        out.append(source.substr(at, edit.offset - at));
        out += edit.text;
        at = edit.offset + edit.length;
    }
    out.append(source.substr(at));
    return out;
}

} // namespace tessera::compiler::jsx::shim::forms
