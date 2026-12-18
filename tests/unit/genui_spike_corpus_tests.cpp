// SPDX-License-Identifier: MIT
//
// ADR-140 section 5 (#1802): every reference-corpus fixture (the three genui-spike fixtures plus
// the model-written and server-shipped widget samples) compiles and builds a non-empty scene.
// Deterministic; the timing/allocation numbers live in `genui_eval_bench`, not here.

#include "genui_spike_support.hpp"

#include <string>

namespace {

using namespace genui_test;

void test_the_reference_corpus_fixtures_build() {
    for (const char* name : {"card", "form", "dashboard", "model_written", "server_widget"}) {
        const std::string source = gs::fixture(name);
        check(!source.empty(), std::string(name) + " fixture is readable");
        Sandbox box = make(source);
        check(box.ok(), std::string(name) + " builds: " + box.error.code + " " + box.error.detail);
        if (box.ok()) {
            check(box.instance->node_count() > 0,
                  std::string(name) + " produced a non-empty scene");
        }
    }
}

} // namespace

int main() {
    test_the_reference_corpus_fixtures_build();
    return finish("genui_spike_corpus_tests");
}
