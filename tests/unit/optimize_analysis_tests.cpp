// SPDX-License-Identifier: MIT

// ADR-097 section 2: an analysis is computed on first request, cached, and dropped only when a
// pass that changed the module does not preserve it.

#include "optimize_test_util.hpp"

namespace {

using namespace optimize_test;

void add_component(ir::IrModule& module) {
    module.components.emplace_back();
}

void test_compute_on_demand_and_cache() {
    ir::IrModule module;
    opt::AnalysisManager analyses(module, {});
    check(!analyses.cached(ComponentCount::kName), "nothing is computed before it is asked for");
    check(analyses.compute_count(ComponentCount::kName) == 0, "and the count says so");

    check(analyses.get<ComponentCount>() == 0, "the first request computes");
    add_component(module); // the manager is not told: the cache is not a view of the module
    check(analyses.get<ComponentCount>() == 0, "the second request is the cached result");
    check(analyses.compute_count(ComponentCount::kName) == 1, "computed once");
    check(analyses.get<OtherFact>() == 7, "analyses are keyed apart");
}

void test_invalidation_by_preservation() {
    ir::IrModule module;
    opt::AnalysisManager analyses(module, {});
    (void)analyses.get<ComponentCount>();
    (void)analyses.get<OtherFact>();
    add_component(module);

    analyses.invalidate(opt::PreservedAnalyses().keep<OtherFact>());
    check(analyses.revision() == 1, "a change starts a new module revision");
    check(!analyses.cached(ComponentCount::kName),
          "what a changing pass does not preserve is dropped");
    check(analyses.cached(OtherFact::kName), "what it preserves stays");
    check(analyses.get<ComponentCount>() == 1, "and is recomputed against the new module");
    check(analyses.compute_count(ComponentCount::kName) == 2, "computed again, once");
    check(analyses.compute_count(OtherFact::kName) == 1, "the preserved one never was");

    analyses.invalidate(opt::PreservedAnalyses::all());
    check(analyses.cached(ComponentCount::kName), "preserving all drops nothing");
    analyses.invalidate(opt::PreservedAnalyses::none());
    check(!analyses.cached(ComponentCount::kName) && !analyses.cached(OtherFact::kName),
          "preserving none drops everything");
}

// The pipeline invalidates after a pass that reports a change and not after one that does not.
void test_pipeline_invalidates_on_change_only() {
    std::vector<std::string> log;
    std::size_t seen_after_unchanged = 99;
    std::size_t seen_after_dropping = 99;
    std::size_t seen_after_preserving = 99;

    std::vector<std::unique_ptr<opt::Pass>> passes;
    passes.push_back(std::make_unique<ScriptedPass>(
        "warm", &log, opt::PassResult::Unchanged, opt::PreservedAnalyses::none(),
        [](ir::IrModule&, opt::AnalysisManager& analyses, opt::RemarkSink&) {
            (void)analyses.get<ComponentCount>();
        }));
    // Changes the module but reports Unchanged: nothing is invalidated, the contract is the report.
    passes.push_back(std::make_unique<ScriptedPass>(
        "quiet", &log, opt::PassResult::Unchanged, opt::PreservedAnalyses::none(),
        [&](ir::IrModule& module, opt::AnalysisManager& analyses, opt::RemarkSink&) {
            add_component(module);
            seen_after_unchanged = analyses.get<ComponentCount>();
        }));
    // Reports a change and preserves nothing: the next request sees the new module.
    passes.push_back(std::make_unique<ScriptedPass>(
        "drops", &log, opt::PassResult::Changed, opt::PreservedAnalyses::none(),
        [](ir::IrModule& module, opt::AnalysisManager&, opt::RemarkSink&) {
            add_component(module);
        }));
    passes.push_back(std::make_unique<ScriptedPass>(
        "reads", &log, opt::PassResult::Unchanged, opt::PreservedAnalyses::none(),
        [&](ir::IrModule&, opt::AnalysisManager& analyses, opt::RemarkSink&) {
            seen_after_dropping = analyses.get<ComponentCount>();
        }));
    // Reports a change and preserves the analysis: the result is deliberately kept.
    passes.push_back(std::make_unique<ScriptedPass>(
        "keeps", &log, opt::PassResult::Changed, opt::PreservedAnalyses().keep<ComponentCount>(),
        [](ir::IrModule& module, opt::AnalysisManager&, opt::RemarkSink&) {
            add_component(module);
        }));
    passes.push_back(std::make_unique<ScriptedPass>(
        "reads-again", &log, opt::PassResult::Unchanged, opt::PreservedAnalyses::none(),
        [&](ir::IrModule&, opt::AnalysisManager& analyses, opt::RemarkSink&) {
            seen_after_preserving = analyses.get<ComponentCount>();
        }));
    const opt::PassPipeline pipeline(std::move(passes));

    ir::IrModule module;
    (void)pipeline.run(module, {}, {});
    check(seen_after_unchanged == 0, "an Unchanged pass leaves the cache alone");
    check(seen_after_dropping == 2, "a Changed pass that preserves nothing drops the cache");
    check(seen_after_preserving == 2, "a Changed pass that preserves the analysis keeps it");
}

} // namespace

int main() {
    test_compute_on_demand_and_cache();
    test_invalidation_by_preservation();
    test_pipeline_invalidates_on_change_only();
    return finish("optimize analysis tests");
}
