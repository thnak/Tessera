// SPDX-License-Identifier: MIT
//
// The capture contract suite entry point (design compute-dataflow S2): tests 1-13 of
// docs/specs/media-capture-v1.md section 12 against FakeCaptureDevice + CapturePipeline, plus
// the pipeline-service proofs. One binary, one exit code, like appfw_permission.

#include "capture_test_support.hpp"
#include "tessera/testing/err_stream.hpp"

namespace capture_test {

int run_capture_contract_tests();
int run_capture_pipeline_tests();
// Defined in capture_allocation.cpp: true when every measured window stayed off the heap.
[[nodiscard]] bool capture_steady_state_allocates_nothing();

} // namespace capture_test

int main() {
    (void)capture_test::run_capture_contract_tests();
    (void)capture_test::run_capture_pipeline_tests();
    (void)capture_test::capture_steady_state_allocates_nothing();
    if (capture_test::failures != 0) {
        tessera::testing::err() << "appfw_capture: " << capture_test::failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "appfw_capture: ok\n";
    return 0;
}
