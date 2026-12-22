// SPDX-License-Identifier: MIT

// Build-time tool of the ADR-149 parity tests (issue #1893): generates the modules of several
// runtime tests with `CodegenOptions::data_driven_template` on, into <out-dir>/<module>. The same
// runtime tests are then compiled a second time against this output, so the non-template core is
// held to the behaviour of the default base and not only to its text.
//
// usage: codegen_core_emit <out-dir> <packages/tessera-ui dir>

#include "codegen_behavior_payload_fixture.hpp"
#include "codegen_context_handler_fixture.hpp"
#include "codegen_list_callback_fixture.hpp"
#include "codegen_sample_module.hpp"
#include "library_range_controlled_fixture.hpp"
#include "library_toggle_uncontrolled_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace fs = std::filesystem;
namespace test = tessera::test;

std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

template<class Module>
bool emit(const std::optional<Module>& module, const std::string& error, const fs::path& dir) {
    if (!module) {
        tessera::testing::err() << dir.string() << ": " << error << "\n";
        return false;
    }
    codegen::CodegenOptions options;
    options.data_driven_template = true;
    const auto generated = codegen::generate(*module, {}, std::nullopt, options);
    if (!generated) {
        tessera::testing::err() << dir.string() << ": " << generated.error().front() << "\n";
        return false;
    }
    fs::create_directories(dir);
    for (const codegen::GeneratedFile& file : *generated) {
        tessera::detail::write_if_changed(dir / file.path, file.text);
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        tessera::testing::err() << "usage: codegen_core_emit <out-dir> <tessera-ui dir>\n";
        return 2;
    }
    const fs::path out = argv[1];
    const fs::path ui = argv[2];
    std::string error;
    bool ok = emit(std::optional<ir::IrModule>(test::codegen_sample::make_sample_module()), error,
                   out / "sample");
    ok = emit(test::context_handler::compile(error), error, out / "context_handler") && ok;
    ok = emit(test::list_callback::compile(error), error, out / "list_callback") && ok;
    ok = emit(test::behavior_payload::compile(error), error, out / "behavior_payload") && ok;
    ok = emit(test::range_controlled::compile(read(ui / "Range.tsx"),
                                              read(ui / "primitives/Slider.tsx"), error),
              error, out / "range_controlled") &&
         ok;
    std::vector<test::toggle_uncontrolled::Source> library;
    for (const char* name : {"Switch.tsx", "Checkbox.tsx", "Icon.tsx", "icons/IconGlyph.tsx"}) {
        library.push_back({std::string("ui/") + name, read(ui / name)});
    }
    ok = emit(test::toggle_uncontrolled::compile(library, error), error,
              out / "toggle_uncontrolled") &&
         ok;
    return ok ? 0 : 1;
}
