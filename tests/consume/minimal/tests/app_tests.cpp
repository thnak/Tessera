// SPDX-License-Identifier: MIT
//
// The consumed app's own test, written with the in-tree runner (issue #839): it proves an external
// project can link `Tessera::testing` and needs no test framework.
#include "App.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/testing/test_case.hpp"

namespace {

class Harness final : public tessera::testing::TestApp {
public:
    void build_scene() override {
        mount(app_);
    }

private:
    minimal::App app_;
};

} // namespace

TESSERA_TEST_CASE("the app builds its root view") {
    Harness harness;
    harness.build();
    tessera::testing::expect(!harness.root().children().empty(), "the component built no nodes");
}

TESSERA_TEST_MAIN()
