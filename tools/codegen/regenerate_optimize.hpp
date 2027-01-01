// SPDX-License-Identifier: MIT

#pragma once

#include "diagnostic_record.hpp"
#include "project_identity.hpp"
#include "regenerate.hpp"
#include "regenerate_stylesheets.hpp"
#include "tessera/compiler/ir/optimize/pipeline.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/harness/json_parse.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The codegen CLI's side of the optimize stage (ADR-097): the `compiler` object of tessera.json,
// the pipeline settings of a run, and the remarks and IR dumps it asks for. Header-only so the
// driver sources that several targets list one by one do not change.
namespace tessera::compiler::codegen::cli::internal {

[[nodiscard]] inline bool known_pass(std::string_view name) {
    const std::vector<std::string_view> names = ir::optimize::standard_pass_names();
    return std::ranges::find(names, name) != names.end();
}

[[nodiscard]] inline std::string known_pass_list() {
    std::string list;
    for (const std::string_view name : ir::optimize::standard_pass_names()) {
        list += (list.empty() ? "" : ", ") + std::string(name);
    }
    return list;
}

// Reads the optional `compiler` object: `optimize` is a boolean and `passes` maps a pass name to
// "on" or "off". An unknown key, an unknown pass or any other value is an error rather than a
// setting that silently does nothing (project-config-v1.md `compiler`).
[[nodiscard]] inline bool read_compiler(const tessera::harness::JsonValue& config,
                                        ProjectIdentity& identity, std::string& why) {
    const tessera::harness::JsonValue* compiler = config.find("compiler");
    if (compiler == nullptr || compiler->is_null()) {
        return true;
    }
    const tessera::harness::JsonValue::Object* entries = compiler->as_object();
    if (entries == nullptr) {
        why = "`compiler` must be an object";
        return false;
    }
    for (const auto& [key, value] : *entries) {
        if (key == "optimize") {
            const std::optional<bool> on = value.as_bool();
            if (!on) {
                why = "`compiler.optimize` must be true or false";
                return false;
            }
            identity.optimize = *on;
        } else if (key == "passes") {
            const tessera::harness::JsonValue::Object* passes = value.as_object();
            if (passes == nullptr) {
                why = "`compiler.passes` must be an object";
                return false;
            }
            for (const auto& [name, setting] : *passes) {
                if (!known_pass(name)) {
                    why = "`compiler.passes." + std::string(name) +
                          "` is not a pass; the passes are " + known_pass_list();
                    return false;
                }
                const std::optional<std::string_view> text = setting.as_string();
                if (!text || (*text != "on" && *text != "off")) {
                    why = "`compiler.passes." + std::string(name) + "` must be \"on\" or \"off\"";
                    return false;
                }
                identity.passes.emplace_back(std::string(name), *text == "on");
            }
        } else {
            why = "`compiler." + std::string(key) + "` is not a compiler setting";
            return false;
        }
    }
    return true;
}

// A flag that names a pass names one the pipeline has; empty when it is fine, else the message.
[[nodiscard]] inline std::string check_optimize_flags(const Options& options) {
    for (const std::string* name : {&options.remarks_pass, &options.dump_ir_after}) {
        if (!name->empty() && !known_pass(*name)) {
            return "tessera_codegen: `" + *name + "` is not a pass; the passes are " +
                   known_pass_list();
        }
    }
    return {};
}

// Reports a bad flag as a usage error (exit code 2); false when the run must stop.
[[nodiscard]] inline bool optimize_flags_ok(const Options& options, Outcome& outcome) {
    const std::string error = check_optimize_flags(options);
    if (error.empty()) {
        return true;
    }
    report(outcome, true, error);
    outcome.exit_code = 2;
    return false;
}

// The project's stylesheets in the form lowering takes them (windowing reads their selectors).
[[nodiscard]] inline std::vector<tessera::compiler::lowering::StylesheetFile>
lowering_stylesheets(const std::vector<StylesheetSource>& sheets) {
    std::vector<tessera::compiler::lowering::StylesheetFile> files;
    files.reserve(sheets.size());
    for (const StylesheetSource& sheet : sheets) {
        if (sheet.attached) {
            continue;
        }
        files.push_back(tessera::compiler::lowering::StylesheetFile{sheet.path, sheet.file_text});
    }
    return files;
}

[[nodiscard]] inline ir::optimize::PipelineConfig pipeline_config(const ProjectIdentity& identity,
                                                                  const Options& options) {
    ir::optimize::PipelineConfig config;
    config.optimize = identity.optimize;
    config.passes = identity.passes;
    config.dump_ir_after = options.dump_ir_after;
    return config;
}

// `--remarks[=<pass>]` reports the remarks, `--dump-ir-after=<pass>` keeps the IR; both are
// otherwise silent (ADR-097 section 4).
inline void report_optimize(const Options& options, const ir::optimize::PipelineReport& optimized,
                            Outcome& outcome) {
    if (options.remarks) {
        for (const ir::optimize::Remark& remark : optimized.remarks) {
            if (!options.remarks_pass.empty() && remark.pass != options.remarks_pass) {
                continue;
            }
            report(outcome, false, ir::optimize::format_remark(remark), to_record(remark));
            outcome.messages.back().is_remark = true;
        }
    }
    for (const ir::optimize::IrDump& dump : optimized.dumps) {
        outcome.ir_dumps.push_back(dump.json);
    }
}

} // namespace tessera::compiler::codegen::cli::internal
