// SPDX-License-Identifier: MIT
//
// Entry point of the MediaCaptureService suite (issue #455; docs/specs/media-capture-v1.md).
// One binary, one exit code, two TUs sharing `media_capture_test_support.hpp`.

#include "media_capture_test_support.hpp"

namespace media_capture_test {
int run_service_tests();
int run_failure_tests();
} // namespace media_capture_test

int main() {
    (void)media_capture_test::run_service_tests();
    (void)media_capture_test::run_failure_tests();
    if (media_capture_test::failures != 0) {
        tessera::testing::err() << "appfw_media_capture: " << media_capture_test::failures
                                << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "appfw_media_capture: ok\n";
    return 0;
}
