// SPDX-License-Identifier: MIT
//
// Build-time tool of the `custom_element_registry_generated` test (issue #1432 slice 6): writes a
// compile-time `elements.g.hpp` / `elements.g.cpp` registry from the manifest schema table plus the
// fixture element translation unit it includes. The test compiles the generated source into its
// executable and drives `manifests()` and `register_factories()`.

#include "elements_manifest.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <string>

namespace {

namespace cli = tessera::compiler::codegen::cli::internal;

constexpr const char* kGaugeSource = R"(// SPDX-License-Identifier: MIT

#include "tessera/element/custom_element.hpp"

#include <expected>

namespace fixture {

class Gauge final : public tessera::element::CustomElement {
public:
    std::expected<void, tessera::ui::boundary::Error>
    on_attach(tessera::element::CustomElementContext&) override {
        ++attaches;
        return {};
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_update(const tessera::element::CustomElementUpdate&) override {
        return {};
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D) override {
        return {};
    }
    tessera::element::EventResult
    on_event(const tessera::element::ElementEvent&, tessera::element::CustomEventDispatch&) override {
        return tessera::element::EventResult::Ignored;
    }
    void on_detach() override {}
    [[nodiscard]] std::expected<void, tessera::ui::boundary::Error>
    on_render(tessera::element::CustomElementRenderContext&) override {
        return {};
    }
    int attaches = 0;
};

} // namespace fixture
)";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_custom_element_registry_emit <out-dir>\n";
        return 2;
    }
    const std::filesystem::path dir(argv[1]);
    std::filesystem::create_directories(dir / "ui" / "elements");

    cli::ElementEntry gauge;
    gauge.id = "fixture.Gauge";
    gauge.cpp_class = "fixture::Gauge";
    gauge.source = "ui/elements/Gauge.cpp";
    gauge.props.push_back(cli::ElementProp{
        "value", "float", false, "tessera::element::PropertyValue::floating(0.8)", 0.0, 1.0});
    gauge.props.push_back(cli::ElementProp{"label", "string", false,
                                           "tessera::element::PropertyValue::text(\"main\")",
                                           std::nullopt, std::nullopt});
    gauge.events.push_back(cli::ElementEvent{"select", {{"id", "int"}}});
    gauge.input = {"pointer", "key"};
    gauge.focusable = true;
    gauge.semantics_role = "img";
    gauge.semantics_name = "Gauge";
    gauge.shaders = {"gauge"};
    gauge.pipeline_shader = "gauge";
    gauge.pipeline_depth_test = true;
    gauge.test_structural = true;
    gauge.platforms = {"linux"};
    const std::vector<cli::ElementEntry> elements{gauge};
    const std::string header = cli::write_elements_registry_header("demo", elements);
    const std::string source = cli::write_elements_registry("demo", elements);
    {
        std::ofstream out(dir / "elements.g.hpp", std::ios::binary);
        out << header;
    }
    {
        std::ofstream out(dir / "elements.g.cpp", std::ios::binary);
        out << source;
    }
    {
        std::ofstream out(dir / "ui" / "elements" / "Gauge.cpp", std::ios::binary);
        out << kGaugeSource;
    }
    return 0;
}
