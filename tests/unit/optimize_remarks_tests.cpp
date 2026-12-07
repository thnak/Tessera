// SPDX-License-Identifier: MIT

// ADR-097 section 4: remarks are collected from every pass in pass order, and the same run gives
// the same remarks and the same text.

#include "optimize_test_util.hpp"

namespace {

using namespace optimize_test;

opt::Remark remark(std::string pass, opt::RemarkKind kind, std::string message) {
    opt::Remark out;
    out.pass = std::move(pass);
    out.kind = kind;
    out.code = "TESSERA_OPT_TEST";
    out.span.file = "ui/App.tsx";
    out.span.line = 3;
    out.span.column = 7;
    out.message = std::move(message);
    return out;
}

opt::PassPipeline reporting_pipeline() {
    std::vector<std::unique_ptr<opt::Pass>> passes;
    for (const char* name : {"first", "second"}) {
        passes.push_back(std::make_unique<ScriptedPass>(
            name, nullptr, opt::PassResult::Unchanged, opt::PreservedAnalyses::none(),
            [name](ir::IrModule&, opt::AnalysisManager&, opt::RemarkSink& sink) {
                sink.add(remark(name, opt::RemarkKind::Applied, "rewrote it"));
                opt::Remark missed = remark(name, opt::RemarkKind::Missed, "did not rewrite");
                missed.reason = "the key is not stable";
                sink.add(std::move(missed));
            }));
    }
    return opt::PassPipeline(std::move(passes));
}

void test_collection_order() {
    ir::IrModule module;
    const opt::PipelineReport report = reporting_pipeline().run(module, {}, {});
    check(report.remarks.size() == 4, "every pass's remarks are collected");
    if (report.remarks.size() == 4) {
        check(report.remarks[0].pass == "first" && report.remarks[1].pass == "first" &&
                  report.remarks[2].pass == "second",
              "in pass order, then the order a pass reported them");
        check(report.remarks[0].kind == opt::RemarkKind::Applied &&
                  report.remarks[1].kind == opt::RemarkKind::Missed,
              "with their kinds");
    }
}

void test_text_and_determinism() {
    ir::IrModule module;
    const opt::PassPipeline pipeline = reporting_pipeline();
    const opt::PipelineReport first = pipeline.run(module, {}, {});
    const opt::PipelineReport second = pipeline.run(module, {}, {});
    std::string a;
    std::string b;
    for (const opt::Remark& r : first.remarks) {
        a += opt::format_remark(r) + "\n";
    }
    for (const opt::Remark& r : second.remarks) {
        b += opt::format_remark(r) + "\n";
    }
    check_eq(a, b, "two runs over the same module give the same remarks");
    check(first.remarks.size() == 4 &&
              opt::format_remark(first.remarks[1]) ==
                  "ui/App.tsx:3:7: remark[first] missed: did not rewrite: the key is not stable "
                  "[TESSERA_OPT_TEST]",
          "the text names the place, the pass, the kind, the message, the reason and the code");
    opt::Remark whole = remark("p", opt::RemarkKind::Note, "about the module");
    whole.span = {};
    whole.code = {};
    check_eq(opt::format_remark(whole), "remark[p] note: about the module",
             "a remark with no span and no code leaves both out");
    check(opt::remark_kind_name(opt::RemarkKind::Applied) == "applied" &&
              opt::remark_kind_name(opt::RemarkKind::Missed) == "missed" &&
              opt::remark_kind_name(opt::RemarkKind::Note) == "note",
          "the kind names are the documented ones");
}

} // namespace

int main() {
    test_collection_order();
    test_text_and_determinism();
    return finish("optimize remarks tests");
}
