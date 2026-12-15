// SPDX-License-Identifier: MIT
//
// Custom native element CPU core (issue #1432), host context half: FakeContext determinism
// and manifest semantics defaults. Split from custom_element_host_tests.cpp at the
// source-size limit; shares custom_element_host_test_support.hpp.

#include "custom_element_host_test_support.hpp"

namespace {

namespace element = tessera::element;
using namespace custom_element_host_test;

void test_fake_context_and_semantics() {
    note_case("fake context and semantics");
    Fixture fixture;
    expect(fixture.fake.frame().now_seconds == 0.0, "clock starts at zero");
    expect(fixture.fake.frame().frame_index == 0, "frame index starts at zero");
    fixture.fake.advance(0.016);
    fixture.fake.advance(0.016);
    expect(near(fixture.fake.frame().now_seconds, 0.032),
           "manual clock advances deterministically");
    expect(fixture.fake.frame().frame_index == 2, "frame index advances");
    expect(fixture.fake.context().manifest().id == "Gauge", "context exposes the manifest");

    expect(fixture.attach_ok(), "attach succeeds");
    auto* fake = static_cast<FakeElement*>(fixture.host.instance());
    element::SemanticsBuilder builder;
    fake->on_semantics(builder);
    expect(builder.role == "image" && builder.name == "Gauge" && builder.description == "A gauge",
           "semantics default to the manifest");
}

} // namespace

int main() {
    test_fake_context_and_semantics();
    return custom_element_test::g_failures == 0 ? 0 : 1;
}
