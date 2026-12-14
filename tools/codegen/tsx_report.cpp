// SPDX-License-Identifier: MIT

// tessera_tsx's two reports of one run: the JSON document (`--json`) and
// the human text. Both serialize the same `TsxRun`, so the two spellings
// cannot disagree; state cells reuse `state_cells_json` (the interaction
// document's serializer), and diagnostics reuse the record shape
// `diagnostics_json.cpp` writes, so a cell or a span reads identically in
// every document this repo produces.

#include "tsx_report.hpp"

#include "scene_interaction.hpp"
#include "tessera/compiler/eval/number_text.hpp"
#include "tessera/ui/scene/state_snapshot.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::cli {
namespace {

void append_quoted(std::string& out, std::string_view text) {
    out.push_back('"');
    for (const char character : text) {
        switch (character) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(character) < 0x20U) {
                constexpr std::string_view kHex = "0123456789abcdef";
                const auto code = static_cast<unsigned char>(character);
                out += "\\u00";
                out.push_back(kHex[code >> 4U]);
                out.push_back(kHex[code & 0x0FU]);
            } else {
                out.push_back(character);
            }
            break;
        }
    }
    out.push_back('"');
}

void append_string_array(std::string& out, const std::vector<std::string>& values) {
    out.push_back('[');
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) {
            out.push_back(',');
        }
        append_quoted(out, values[index]);
    }
    out.push_back(']');
}

void append_span(std::string& out, const DiagnosticSpan& span) {
    out += "{\"file\":";
    append_quoted(out, span.file);
    out += ",\"offset\":" + std::to_string(span.offset);
    out += ",\"length\":" + std::to_string(span.length);
    out += ",\"line\":" + std::to_string(span.line);
    out += ",\"column\":" + std::to_string(span.column);
    out += ",\"endLine\":" + std::to_string(span.end_line);
    out += ",\"endColumn\":" + std::to_string(span.end_column);
    out.push_back('}');
}

void append_record(std::string& out, const DiagnosticRecord& record) {
    out += "{\"code\":";
    append_quoted(out, record.code);
    out += ",\"severity\":";
    append_quoted(out, record.severity);
    out += ",\"message\":";
    append_quoted(out, record.message);
    if (record.span.has_location()) {
        out += ",\"span\":";
        append_span(out, record.span);
    }
    if (!record.suggestion.empty()) {
        out += ",\"suggestion\":";
        append_quoted(out, record.suggestion);
    }
    out.push_back('}');
}

// One scalar as `kind=value` for the human text. The JSON form is
// `state_cells_json`'s; this is its readable twin.
std::string scalar_text(const ui::StateScalar& scalar) {
    if (const bool* flag = std::get_if<bool>(&scalar)) {
        return *flag ? "true" : "false";
    }
    if (const int* whole = std::get_if<int>(&scalar)) {
        return std::to_string(*whole);
    }
    if (const double* number = std::get_if<double>(&scalar)) {
        return eval::float_text(*number);
    }
    return std::get<std::string>(scalar);
}

std::string join_names(const std::vector<std::string>& values) {
    std::string out;
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) {
            out += ", ";
        }
        out += values[index];
    }
    return out;
}

void append_profile_json(std::string& out, const TsxProfile& profile) {
    out += ",\"profile\":{\"stages\":[";
    for (std::size_t index = 0; index < profile.stages.size(); ++index) {
        if (index != 0) {
            out.push_back(',');
        }
        out += "{\"stage\":";
        append_quoted(out, profile.stages[index].stage);
        out += ",\"microseconds\":" + std::to_string(profile.stages[index].microseconds) + "}";
    }
    out += "],\"totalMicroseconds\":" + std::to_string(profile.total_microseconds) + "}";
}

void append_profile_text(std::string& out, const TsxProfile& profile) {
    out += "profile (microseconds, wall time, single run):\n";
    for (const TsxStageTime& stage : profile.stages) {
        out += "  " + stage.stage + " " + std::to_string(stage.microseconds) + "\n";
    }
    out += "  total " + std::to_string(profile.total_microseconds) + "\n";
}

} // namespace

std::string tsx_run_json(const TsxRun& run, const std::optional<TsxProfile>& profile) {
    std::string out = "{\"tsxVersion\":1,\"module\":";
    append_quoted(out, run.module);
    out += ",\"component\":";
    append_quoted(out, run.component);
    out += ",\"built\":";
    out += run.built ? "true" : "false";
    out += ",\"sceneNodes\":" + std::to_string(run.scene_nodes);
    if (!run.build_error.empty()) {
        out += ",\"buildError\":";
        append_quoted(out, run.build_error);
    }
    // The rendered nodes: the ids and labels a script names. A failed run
    // lists none, so `[]` here means "no scene", never "an empty one ran".
    out += ",\"nodes\":[";
    for (std::size_t index = 0; index < run.nodes.size(); ++index) {
        if (index != 0) {
            out.push_back(',');
        }
        const TsxNodeInfo& node = run.nodes[index];
        out += "{\"kind\":";
        append_quoted(out, node.kind);
        out += ",\"uiId\":";
        append_quoted(out, std::to_string(node.ui_id));
        out += ",\"text\":";
        append_quoted(out, node.text);
        out += ",\"name\":";
        append_quoted(out, node.name);
        out.push_back('}');
    }
    out += "],\"diagnostics\":[";
    for (std::size_t index = 0; index < run.diagnostics.size(); ++index) {
        if (index != 0) {
            out.push_back(',');
        }
        append_record(out, run.diagnostics[index]);
    }
    out += "],\"steps\":[";
    for (std::size_t index = 0; index < run.steps.size(); ++index) {
        if (index != 0) {
            out.push_back(',');
        }
        const TsxStepResult& step = run.steps[index];
        out += "{\"step\":" + std::to_string(step.step) + ",\"kind\":";
        append_quoted(out, step.kind);
        out += ",\"found\":";
        out += step.found ? "true" : "false";
        out += ",\"dispatched\":";
        out += step.dispatched ? "true" : "false";
        out += ",\"ran\":";
        append_string_array(out, step.ran);
        out += ",\"unrun\":";
        append_string_array(out, step.unrun);
        if (!step.unrun_reason.empty()) {
            out += ",\"unrunReason\":";
            append_quoted(out, step.unrun_reason);
        }
        out += ",\"changed\":";
        append_string_array(out, step.changed);
        out += ",\"state\":";
        out += state_cells_json(step.state);
        out.push_back('}');
    }
    out += "],\"state\":";
    out += state_cells_json(run.state);
    if (profile.has_value()) {
        append_profile_json(out, *profile);
    }
    out += "}\n";
    return out;
}

std::string tsx_run_text(const TsxRun& run, const std::optional<TsxProfile>& profile) {
    std::string out;
    out += run.component.empty() ? std::string("module ") + run.module + "\n"
                                 : run.module + "/" + run.component + "\n";
    if (!run.built) {
        out += "no scene";
        if (!run.build_error.empty()) {
            out += ": " + run.build_error;
        }
        out += "\n";
    } else {
        out += "scene: " + std::to_string(run.scene_nodes) + " nodes";
        if (!run.steps.empty()) {
            out += ", " + std::to_string(run.steps.size()) + " steps";
        }
        out += "\n";
    }
    for (const TsxStepResult& step : run.steps) {
        out += "step " + std::to_string(step.step) + " " + step.kind;
        if (!step.found) {
            out += " (not found)";
        }
        if (!step.ran.empty()) {
            out += " ran " + join_names(step.ran);
        }
        if (!step.unrun.empty()) {
            out += " unrun " + join_names(step.unrun);
        }
        if (!step.unrun_reason.empty()) {
            out += " (" + step.unrun_reason + ")";
        }
        if (!step.changed.empty()) {
            out += " changed " + join_names(step.changed);
        }
        out += "\n";
    }
    for (const ui::StateCell& cell : run.state) {
        out += cell.name + " = ";
        if (cell.is_list) {
            out += "[";
            for (std::size_t index = 0; index < cell.items.size(); ++index) {
                if (index != 0) {
                    out += ", ";
                }
                out += scalar_text(cell.items[index]);
            }
            out += "]\n";
        } else {
            out += scalar_text(cell.value) + "\n";
        }
    }
    for (const DiagnosticRecord& record : run.diagnostics) {
        out += record.severity + " " + record.code + ": " + record.message + "\n";
    }
    if (profile.has_value()) {
        append_profile_text(out, *profile);
    }
    return out;
}

} // namespace tessera::compiler::codegen::cli
