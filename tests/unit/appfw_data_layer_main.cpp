// SPDX-License-Identifier: MIT
//
// ADR-108 typed data layer entry point (docs/specs/query-v1.md): queries, mutations and
// interceptors, one TU per component, all on the net suite's deterministic stack.

#include "appfw_data_layer_support.hpp"
#include "tessera/testing/err_stream.hpp"

namespace data_test {
int run_query_tests();
int run_mutation_tests();
int run_interceptor_tests();
int run_port_tests();
int run_fetch_tests();
} // namespace data_test

int main() {
    (void)data_test::run_query_tests();
    (void)data_test::run_mutation_tests();
    (void)data_test::run_interceptor_tests();
    (void)data_test::run_port_tests();
    (void)data_test::run_fetch_tests();
    if (net_test::g_failures != 0) {
        tessera::testing::err() << "appfw_data_layer: " << net_test::g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "appfw_data_layer: ok\n";
    return 0;
}
