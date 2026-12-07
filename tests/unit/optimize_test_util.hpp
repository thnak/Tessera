// SPDX-License-Identifier: MIT

// Shared helpers of the optimize_* tests (ADR-097): a pass whose behavior the test scripts and an
// analysis that counts how the module looked when it was computed.

#pragma once

#include "ir_test_util.hpp"
#include "tessera/compiler/ir/optimize/pipeline.hpp"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace optimize_test {

using namespace ir_test;
namespace ir = tessera::compiler::ir;
namespace opt = tessera::compiler::ir::optimize;

// Reports the number of components of the module at the time it was computed, so a test can tell a
// fresh result from a cached one.
struct ComponentCount {
    static constexpr std::string_view kName = "component-count";
    using Result = std::size_t;
    static Result compute(const ir::IrModule& module, const opt::ProjectInputs&) {
        return module.components.size();
    }
};

struct OtherFact {
    static constexpr std::string_view kName = "other-fact";
    using Result = int;
    static Result compute(const ir::IrModule&, const opt::ProjectInputs&) {
        return 7;
    }
};

using Body = std::function<void(ir::IrModule&, opt::AnalysisManager&, opt::RemarkSink&)>;

class ScriptedPass final : public opt::Pass {
public:
    ScriptedPass(std::string name, std::vector<std::string>* log,
                 opt::PassResult result = opt::PassResult::Unchanged,
                 opt::PreservedAnalyses preserved = opt::PreservedAnalyses::none(), Body body = {})
        : name_(std::move(name)),
          log_(log),
          result_(result),
          preserved_(std::move(preserved)),
          body_(std::move(body)) {}

    std::string_view name() const override {
        return name_;
    }
    std::string_view code() const override {
        return "TESSERA_OPT_TEST";
    }
    opt::PreservedAnalyses preserves() const override {
        return preserved_;
    }

    opt::PassResult run(ir::IrModule& module, opt::AnalysisManager& analyses,
                        opt::RemarkSink& remarks) override {
        if (log_ != nullptr) {
            log_->push_back(name_);
        }
        if (body_) {
            body_(module, analyses, remarks);
        }
        return result_;
    }

    opt::PassResult run_disabled(ir::IrModule&, opt::AnalysisManager&, opt::RemarkSink&) override {
        if (log_ != nullptr) {
            log_->push_back(name_ + ":off");
        }
        return opt::PassResult::Unchanged;
    }

private:
    std::string name_;
    std::vector<std::string>* log_;
    opt::PassResult result_;
    opt::PreservedAnalyses preserved_;
    Body body_;
};

inline std::string join(const std::vector<std::string>& parts) {
    std::string text;
    for (const std::string& part : parts) {
        text += (text.empty() ? "" : ",") + part;
    }
    return text;
}

} // namespace optimize_test
