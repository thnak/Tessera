// SPDX-License-Identifier: MIT
//
// Compile-time custom-element registry from the manifest (issue #1432 slice 6): the generated
// `elements.g.cpp`/`elements.g.hpp` are compiled into this executable by the build; this test
// checks the manifest table round-trips the schema, validates, and registers the factory under its
// id exactly once.

#include "elements.g.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/testing/err_stream.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    const std::vector<tessera::element::ElementManifest> manifests =
        demo::gen::elements::manifests();
    check(manifests.size() == 1, "one generated manifest");
    if (!manifests.empty()) {
        const tessera::element::ElementManifest& manifest = manifests.front();
        check(manifest.id == "fixture.Gauge" && manifest.cpp_class == "fixture::Gauge" &&
                  manifest.source == "ui/elements/Gauge.cpp",
              "the id, class and source round-trip");
        check(manifest.props.size() == 2 && manifest.props[0].name == "value" &&
                  manifest.props[0].type == tessera::element::PropType::Float &&
                  !manifest.props[0].required() && manifest.props[0].default_value.has_value() &&
                  manifest.props[0].min_value.has_value() &&
                  manifest.props[0].max_value.has_value() && manifest.props[1].name == "label" &&
                  manifest.props[1].type == tessera::element::PropType::String,
              "the prop schema round-trips with defaults and bounds");
        check(manifest.events.size() == 1 && manifest.events[0].name == "select" &&
                  manifest.events[0].payload.size() == 1 &&
                  manifest.events[0].payload[0].name == "id" &&
                  manifest.events[0].payload[0].type == tessera::element::PropType::Int,
              "the event schema round-trips");
        check(manifest.input.size() == 2 &&
                  manifest.input[0] == tessera::element::InputKind::Pointer &&
                  manifest.input[1] == tessera::element::InputKind::Key && manifest.focusable &&
                  manifest.semantics.role == "img" && manifest.semantics.name == "Gauge" &&
                  manifest.shaders.size() == 1 && manifest.pipeline_shader == "gauge" &&
                  manifest.pipeline_depth_test && manifest.test.structural &&
                  manifest.platforms.size() == 1 && manifest.platforms[0] == "linux",
              "input, semantics, pipeline, test and platforms round-trip");
        const std::expected<void, tessera::ui::boundary::Error> valid =
            tessera::element::validate_manifest(manifest);
        check(valid.has_value(), "the generated manifest passes the runtime validator");
    }
    tessera::element::ElementRegistry registry;
    check(demo::gen::elements::register_factories(registry) == 1,
          "register_factories registers one factory");
    check(registry.size() == 1 && registry.contains("fixture.Gauge"), "the id is registered");
    check(demo::gen::elements::register_factories(registry) == 0,
          "a second registration of the same registry adds nothing");
    const tessera::element::ElementFactory factory = registry.find("fixture.Gauge");
    check(factory != nullptr, "the factory is resolvable");
    if (factory != nullptr) {
        const std::unique_ptr<tessera::element::CustomElement> element = factory();
        check(element != nullptr, "the factory constructs the element");
    }
    if (failures != 0) {
        tessera::testing::err() << "custom_element_registry_generated: " << failures
                                << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "custom_element_registry_generated: ok\n";
    return 0;
}
