// SPDX-License-Identifier: MIT
//
// Build-time tool of the `library_tour_runtime` test (issue #1616): compiles
// packages/tessera-ui/{Tour,Button,Spinner}.tsx and a demo page through the real front end (parse,
// analyse, lower, validate, generate) and writes the generated bases into the directory given as
// argv[1]. The runtime test mounts TourDemo over TestApp. Exit 1 with the first diagnostic on any
// front-end failure.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

constexpr const char* kDemo = R"(
import { Tour } from "./Tour";
import { Button } from "./Button";
import { useState } from "tessera";
export function TourDemo() {
  const [open, setOpen] = useState<bool>(false);
  const [step, setStep] = useState<int>(1);
  return (
    <View className="tourdemo">
      <View id="tour-target-a" className="box"><Text>Target A</Text></View>
      <View id="tour-target-b" className="box"><Text>Target B</Text></View>
      <Button label="Start" onPress={() => setOpen(true)}><Text>Start</Text></Button>
      <Tour label="Getting started" open={open} step={step}
        steps={[
          { target: "tour-target-a", title: "First", body: "Body one" },
          { target: "tour-target-b", title: "Second", body: "Body two" },
        ]}
        onStep={(s: int) => setStep(s)} onClose={() => setOpen(false)} />
    </View>
  );
}
)";

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

struct FileFixture {
    FileFixture(std::string path, std::string text)
        : file(std::move(path)),
          source(std::move(text)),
          parsed(jsx::parse_module(source)),
          map(source),
          analyzed(rules::analyze_module(*parsed.root, map)) {}

    FileFixture(const FileFixture&) = delete;
    FileFixture& operator=(const FileFixture&) = delete;

    [[nodiscard]] lowering::ModuleSource module_source() const {
        return lowering::ModuleSource{file, parsed.root.get(), &analyzed, &map};
    }

    std::string file;
    std::string source;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    rules::AnalyzedModule analyzed;
};

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        tessera::testing::err() << "usage: tour_tsx_emit <out-dir> <tessera-ui-dir>\n";
        return 2;
    }
    const std::filesystem::path out(argv[1]);
    const std::filesystem::path library(argv[2]);
    std::vector<std::unique_ptr<FileFixture>> files;
    for (const char* name : {"Tour.tsx", "Button.tsx", "Spinner.tsx"}) {
        const std::string text = read_file(library / name);
        if (text.empty()) {
            tessera::testing::err() << "cannot read " << (library / name).string() << "\n";
            return 1;
        }
        files.push_back(
            std::make_unique<FileFixture>("packages/tessera-ui/" + std::string(name), text));
    }
    files.push_back(std::make_unique<FileFixture>("packages/tessera-ui/TourDemo.tsx", kDemo));
    std::vector<lowering::ModuleSource> sources;
    for (const auto& file : files) {
        if (!file->parsed.ok()) {
            tessera::testing::err() << "the fixture does not parse: " << file->file << ": "
                                    << (file->parsed.diagnostics.empty()
                                            ? std::string()
                                            : std::string(file->parsed.diagnostics.front().code) +
                                                  ": " + file->parsed.diagnostics.front().message)
                                    << "\n";
            return 1;
        }
        if (file->analyzed.has_errors()) {
            tessera::testing::err() << "analysis: " << file->analyzed.diagnostics.front().code
                                    << ": " << file->analyzed.diagnostics.front().message << "\n";
            return 1;
        }
        sources.push_back(file->module_source());
    }
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "tour_demo");
    if (!lowered) {
        tessera::testing::err() << "lowering: " << lowered.error().front().code << ": "
                                << lowered.error().front().message << "\n";
        return 1;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    if (const auto identity = ids::assign_identity(module, "tour-demo"); !identity) {
        tessera::testing::err() << "identity: " << identity.error().message << "\n";
        return 1;
    }
    const auto diagnostics = ir::validate(module);
    if (!diagnostics.empty()) {
        tessera::testing::err() << "validation: " << diagnostics.front().code << ": "
                                << diagnostics.front().message << "\n";
        return 1;
    }
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    std::filesystem::create_directories(out);
    for (const codegen::GeneratedFile& file : *generated) {
        tessera::detail::write_if_changed(out / file.path, file.text);
    }
    return 0;
}
