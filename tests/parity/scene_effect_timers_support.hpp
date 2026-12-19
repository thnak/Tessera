// SPDX-License-Identifier: MIT
//
// Shared fixture of the preview effect-timer tests (ADR-104, issue #1526): evaluate one TSX
// source into a `PreviewSession`, read its state cells and painted text, and feed the source
// through the real front end for a readable diagnostic when evaluation fails.

#pragma once

#include "scene_evaluate.hpp"
#include "scene_preview.hpp"
#include "scene_session.hpp"
#include "scene_session_slots.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/state_snapshot.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace scene_timer_support {

namespace cli = tessera::compiler::codegen::cli;
namespace ui = tessera::ui;

inline int failures = 0;

inline bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "scene_effect_timers: " << message << "\n";
        ++failures;
    }
    return condition;
}
inline std::string analyze_error(std::string_view text) {
    namespace jsx = tessera::compiler::jsx;
    namespace rules = tessera::compiler::rules;
    auto parsed = jsx::parse_module(text);
    if (!parsed.ok()) {
        return "parse";
    }
    jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            return std::string(diagnostic.code) + ": " + diagnostic.message;
        }
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    for (const jsx::Diagnostic& diagnostic : analyzed.diagnostics) {
        return std::string(diagnostic.code) + ": " + diagnostic.message;
    }
    return "no analyzed diagnostics (lowering?)";
}

// One evaluated source and the session built on it, in that lifetime order (the scene
// borrows the IR's strings, so the evaluation must outlive the session).
struct Fixture {
    std::optional<cli::EvaluatedScene> scene;
    std::optional<cli::PreviewSession> session;

    bool build(std::string_view source, std::string_view component,
               cli::PreviewSession::Options options = {}) {
        cli::ScenePreviewOptions preview;
        preview.file = "ui/Preview.tsx";
        preview.salt = "preview";
        auto evaluated = cli::evaluate_source(source, preview.file, preview.salt, component);
        if (!evaluated) {
            expect(false, "the source evaluates: " + analyze_error(source));
            return false;
        }
        scene = std::move(*evaluated);
        const ui::style::CompiledStyleSheet sheet = ui::style::compile_stylesheet(
            "View { display: flex; flex-direction: column; }\n"
            "Text { display: block; height: 24px; font-size: 16px; }\n"
            "Button { width: 120px; height: 32px; }\n");
        session.emplace(scene->module, scene->selected(), sheet, std::move(options));
        return expect(session->built(), "the scene builds: " + std::string(session->build_error()));
    }

    [[nodiscard]] std::uint64_t button(std::uint64_t ordinal = 0) const {
        struct Walk {
            static std::uint64_t find(const tessera::compiler::ir::Node& node,
                                      std::uint64_t& left) {
                if (node.kind == tessera::compiler::ir::NodeKind::Button &&
                    !node.automation_id.empty()) {
                    if (left == 0) {
                        return std::stoull(node.automation_id);
                    }
                    --left;
                }
                for (const auto& child : node.children) {
                    if (const std::uint64_t found = find(child, left); found != 0) {
                        return found;
                    }
                }
                return 0;
            }
        };
        std::uint64_t left = ordinal;
        return Walk::find(scene->selected().root, left);
    }
};

inline std::string text_cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& cell : state) {
        if (cell.name == name) {
            if (const std::string* value = std::get_if<std::string>(&cell.value)) {
                return *value;
            }
            return "(not a string)";
        }
    }
    return "(missing)";
}

inline std::int64_t int_cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& cell : state) {
        if (cell.name == name) {
            if (const int* value = std::get_if<int>(&cell.value)) {
                return *value;
            }
            return -999999;
        }
    }
    return -999999;
}

inline double float_cell(const ui::StateSnapshot& state, std::string_view name) {
    for (const ui::StateCell& cell : state) {
        if (cell.name == name) {
            if (const double* value = std::get_if<double>(&cell.value)) {
                return *value;
            }
            if (const int* value = std::get_if<int>(&cell.value)) {
                return static_cast<double>(*value);
            }
            return -1.0;
        }
    }
    return -1.0;
}

inline std::string painted_texts(const ui::Node& node) {
    std::string out;
    const auto& paint = node.paint_data();
    if (paint.has_value()) {
        out += paint->text;
    }
    for (const auto& child : node.children()) {
        out += painted_texts(*child);
    }
    return out;
}

} // namespace scene_timer_support
