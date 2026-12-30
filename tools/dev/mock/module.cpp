// SPDX-License-Identifier: MIT

#include "mock/module.hpp"
#include "tessera/compiler/jsx/source_map.hpp"

#include <utility>

namespace tessera::dev::mock {
namespace {

constexpr std::size_t kLoadSteps = 200'000;

std::string mock_code(std::string_view code) {
    if (code.starts_with("TESSERA_MOCK_")) {
        return std::string(code);
    }
    if (code == "TESSERA_JSX_LEX_INVALID_UTF8") {
        return "TESSERA_MOCK_ENCODING";
    }
    if (code == "TESSERA_JSX_SUBSET_ASYNC") {
        return "TESSERA_MOCK_ASYNC_UNSUPPORTED";
    }
    if (code == "TESSERA_JSX_SUBSET_IMPORT") {
        return "TESSERA_MOCK_IMPORT_UNSUPPORTED";
    }
    return "TESSERA_MOCK_SYNTAX";
}

bool functions_only(const Object& object) {
    for (const auto& [name, value] : object.members) {
        if (value.function() == nullptr) {
            return false;
        }
    }
    return true;
}

} // namespace

Problem Module::problem(const Failure& failure) const {
    const jsx::Location at = jsx::SourceMap(source_).locate(failure.offset);
    return {failure.code, failure.message, at.line, at.column};
}

std::expected<std::unique_ptr<Module>, std::vector<Problem>> Module::load(std::string source,
                                                                          Random& random) {
    std::unique_ptr<Module> module(new Module());
    module->source_ = std::move(source);
    jsx::ScriptParseResult parsed = jsx::parse_script(module->source_);
    if (!parsed.ok()) {
        std::vector<Problem> problems;
        for (const jsx::Diagnostic& found : parsed.diagnostics) {
            if (found.severity != jsx::Severity::Error) {
                continue;
            }
            std::string code = mock_code(found.code);
            std::string message = found.message;
            if (code != found.code) {
                message += " (" + std::string(found.code) + ")";
            }
            problems.push_back({std::move(code), std::move(message), found.span.start.line,
                                found.span.start.column});
        }
        return std::unexpected(std::move(problems));
    }
    module->script_ = std::move(parsed.module);
    std::vector<Problem> problems;
    for (const Failure& failure : check_script(module->script_)) {
        problems.push_back(module->problem(failure));
    }
    if (!problems.empty()) {
        return std::unexpected(std::move(problems));
    }
    const auto refuse = [&](Failure failure) {
        return std::unexpected(std::vector<Problem>{module->problem(failure)});
    };
    const jsx::Expr* exported = module->script_.exported.get();
    const bool defined = exported != nullptr && exported->kind == jsx::ExprKind::Call &&
                         exported->operands.size() == 2 &&
                         exported->operands[0]->kind == jsx::ExprKind::Identifier &&
                         exported->operands[0]->text == "defineMock";
    const Failure missing{"TESSERA_MOCK_EXPORT_MISSING",
                          "the module must `export default defineMock({ interface, methods })`",
                          exported != nullptr ? exported->span.offset : 0};
    if (!defined) {
        return refuse(missing);
    }
    module->interpreter_ = std::make_unique<Interpreter>();
    module->interpreter_->set_random(&random);
    module->interpreter_->begin(kLoadSteps);
    Value spec;
    try {
        spec = module->interpreter_->run_module(module->script_);
    } catch (const Failure& failure) {
        return refuse(failure);
    }
    Object* object = spec.object();
    if (object == nullptr) {
        return refuse(missing);
    }
    for (const auto& [key, value] : object->members) {
        if (key != "interface" && key != "methods" && key != "observables") {
            return refuse({"TESSERA_MOCK_SYNTAX", "`defineMock` has no `" + key + "` field",
                           exported->span.offset});
        }
    }
    const Value interface = object->get("interface");
    const Value methods = object->get("methods");
    const Value observables = object->get("observables");
    if (interface.string() == nullptr || interface.string()->empty() ||
        methods.object() == nullptr ||
        (!observables.is_undefined() && observables.object() == nullptr)) {
        return refuse(missing);
    }
    module->interface_ = *interface.string();
    module->methods_ = std::get<std::shared_ptr<Object>>(methods.data);
    module->observables_ = observables.is_undefined()
                               ? make_object()
                               : std::get<std::shared_ptr<Object>>(observables.data);
    if (!functions_only(*module->methods_) || !functions_only(*module->observables_)) {
        return refuse({"TESSERA_MOCK_SYNTAX", "every method and observable is a function",
                       exported->span.offset});
    }
    return module;
}

} // namespace tessera::dev::mock
