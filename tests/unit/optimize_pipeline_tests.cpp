// SPDX-License-Identifier: MIT

// ADR-097 slice 0: the pass pipeline runs a fixed ordered list, skips what the config switches off,
// and offers the validate-after-each-pass and dump-after hooks.

#include "optimize_test_util.hpp"

namespace {

using namespace optimize_test;

std::unique_ptr<opt::Pass> scripted(const char* name, std::vector<std::string>& log,
                                    opt::PassResult result = opt::PassResult::Unchanged,
                                    Body body = {}) {
    return std::make_unique<ScriptedPass>(name, &log, result, opt::PreservedAnalyses::none(),
                                          std::move(body));
}

opt::PassPipeline abc(std::vector<std::string>& log) {
    std::vector<std::unique_ptr<opt::Pass>> passes;
    passes.push_back(scripted("alpha", log));
    passes.push_back(scripted("beta", log));
    passes.push_back(scripted("gamma", log));
    return opt::PassPipeline(std::move(passes));
}

ir::IrModule module_named(const char* name) {
    ir::IrModule module;
    module.name = name;
    return module;
}

void test_order_and_switches() {
    std::vector<std::string> log;
    const opt::PassPipeline pipeline = abc(log);
    ir::IrModule module = module_named("m");

    (void)pipeline.run(module, {}, {});
    check_eq(join(log), "alpha,beta,gamma", "the passes run in list order");

    log.clear();
    opt::PipelineConfig config;
    config.passes = {{"beta", false}};
    (void)pipeline.run(module, {}, config);
    check_eq(join(log), "alpha,beta:off,gamma", "a pass that is off runs its disabled form");

    log.clear();
    config.passes = {{"beta", false}, {"beta", true}};
    (void)pipeline.run(module, {}, config);
    check_eq(join(log), "alpha,beta,gamma", "the last setting of a pass wins");

    log.clear();
    config = {};
    config.optimize = false;
    config.passes = {{"beta", true}};
    (void)pipeline.run(module, {}, config);
    check_eq(join(log), "alpha:off,beta:off,gamma:off",
             "optimize off switches every pass off, whatever compiler.passes says");
}

void test_standard_list() {
    const std::vector<std::string_view> names = opt::standard_pass_names();
    check(names.size() == 2 && names[0] == "windowing" && names[1] == "dead-hooks",
          "the standard pipeline is windowing, then dead-hooks");
    const opt::PassPipeline standard = opt::PassPipeline::standard();
    check(standard.passes()[0]->code() == "TESSERA_OPT_WINDOWING" &&
              standard.passes()[1]->code() == "TESSERA_OPT_DEAD_HOOKS",
          "both codes are in the TESSERA_OPT_ space");
}

void test_validate_after_each_pass() {
    std::vector<std::string> log;
    std::vector<std::unique_ptr<opt::Pass>> passes;
    passes.push_back(scripted("fine", log));
    passes.push_back(scripted("breaks", log, opt::PassResult::Changed,
                              [](ir::IrModule& module, opt::AnalysisManager&, opt::RemarkSink&) {
                                  module.ir_version = 99;
                              }));
    const opt::PassPipeline pipeline(std::move(passes));

    ir::IrModule module = module_named("m");
    opt::PipelineConfig config;
    opt::PipelineReport quiet = pipeline.run(module, {}, config);
    check(quiet.validation_failures.empty(), "validation is off unless asked for");

    module = module_named("m");
    config.validate_after_each_pass = true;
    const opt::PipelineReport report = pipeline.run(module, {}, config);
    check(report.validation_failures.size() == 1 &&
              report.validation_failures.front().pass == "breaks",
          "the pass that leaves invalid IR is named");
    check(!report.validation_failures.empty() &&
              !report.validation_failures.front().diagnostics.empty() &&
              report.validation_failures.front().diagnostics.front().code == "TESSERA_IR_VERSION",
          "with the validator's own diagnostic");
}

void test_dump_after() {
    std::vector<std::string> log;
    const opt::PassPipeline pipeline = abc(log);
    ir::IrModule module = module_named("dumped");
    opt::PipelineConfig config;
    config.dump_ir_after = "beta";
    const opt::PipelineReport report = pipeline.run(module, {}, config);
    check(report.dumps.size() == 1 && report.dumps.front().pass == "beta",
          "one dump, after the named pass");
    check(!report.dumps.empty() &&
              report.dumps.front().json.find("\"dumped\"") != std::string::npos,
          "it is the module's IR JSON");
    config.dump_ir_after.clear();
    check(pipeline.run(module, {}, config).dumps.empty(), "no flag, no dump");
}

} // namespace

int main() {
    test_order_and_switches();
    test_standard_list();
    test_validate_after_each_pass();
    test_dump_after();
    return finish("optimize pipeline tests");
}
