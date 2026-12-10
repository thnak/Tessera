// SPDX-License-Identifier: MIT
//
// ADR-112 live service entry point (docs/specs/live-v1.md): codecs, service, opt-in cookie jar, one
// TU per component, all on the data-layer suite's deterministic stack.

#include "appfw_live_support.hpp"
#include "tessera/testing/err_stream.hpp"

namespace live_test {
int run_codec_tests();
int run_service_tests();
int run_cookie_tests();
int run_hub_tests();
int run_websocket_tests();
} // namespace live_test

int main() {
    (void)live_test::run_codec_tests();
    (void)live_test::run_service_tests();
    (void)live_test::run_cookie_tests();
    (void)live_test::run_hub_tests();
    (void)live_test::run_websocket_tests();
    if (net_test::g_failures != 0) {
        tessera::testing::err() << "appfw_live: " << net_test::g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "appfw_live: ok\n";
    return 0;
}
