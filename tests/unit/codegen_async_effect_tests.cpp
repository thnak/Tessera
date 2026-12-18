// SPDX-License-Identifier: MIT

// Issue #1524: the generated base of a component with async effects, lowered from the TSX in
// `codegen_async_effect_fixture.hpp`. It pins the IR-to-C++ shape end to end: each async effect
// owns an `AsyncEffectSlot`, the run is a member coroutine spawned through `AsyncEffectHost`, the
// sleep is a `co_await` of `runtime::delay`, and `onError` is the catch clause of the run's `try`.
// The committed golden is deliberate: `codegen_async_effect_tests --write` rewrites
// `tests/golden/codegen/async_effect/Pulse.g.hpp`; review the diff and rebuild.

#include "codegen_async_effect_fixture.hpp"
#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

#ifndef TESSERA_CODEGEN_ASYNC_EFFECT_GOLDEN_DIR
#error "TESSERA_CODEGEN_ASYNC_EFFECT_GOLDEN_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::optional<ir::IrModule> lower_fixture() {
    Project project;
    project.add(parse_file_expanded("ui/Pulse.tsx", codegen_async_effect_fixture::kPulse));
    auto result = project.lower("async_effect");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "async-effect-golden").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(),
          "the fixture is a valid IR module: " +
              (diagnostics.empty() ? std::string() : diagnostics.front().message));
    return module;
}

std::map<std::string, std::string> generate_files(const ir::IrModule& module) {
    std::map<std::string, std::string> files;
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "the fixture generates: " +
                                  (result.has_value() ? std::string() : result.error().front()));
    if (result) {
        for (const codegen::GeneratedFile& file : *result) {
            files[file.path] = file.text;
        }
    }
    return files;
}

void test_shape(const std::string& pulse) {
    check(contains(pulse, "tessera::appfw::AsyncEffectSlot "),
          "the component owns an async effect slot");
    check(contains(pulse, "tessera::appfw::AsyncEffectHost::kServiceId"),
          "the component requires the AsyncEffectHost");
    check(contains(pulse, "tessera::runtime::Task<void> handler_") &&
              contains(pulse, "PulseBase<Self>::handler_") &&
              contains(pulse, "tessera::runtime::TaskContext tessera_context"),
          "the effect body is a member coroutine taking the run's TaskContext");
    check(contains(pulse, "co_await tessera::runtime::delay("),
          "`await sleep(ms)` is a co_await of runtime::delay");
    check(contains(pulse, "tessera_async_host->begin(") &&
              contains(pulse, "tessera_async_host->spawn("),
          "the effect starts a run through the host");
    check(contains(pulse, "catch (const tessera::runtime::TaskCancelled&)") &&
              contains(pulse, "tessera_error_"),
          "an onError effect wraps its run in a cancellation-preserving try");
}

} // namespace

int main(int argc, char** argv) {
    const bool write = argc > 1 && std::string_view(argv[1]) == "--write";
    const std::optional<ir::IrModule> module = lower_fixture();
    if (!module) {
        return finish("codegen async effect tests");
    }
    const std::map<std::string, std::string> files = generate_files(*module);
    check(files.size() == 1 && files.contains("Pulse.g.hpp"),
          "the fixture generates one Pulse.g.hpp");
    if (const auto found = files.find("Pulse.g.hpp"); found != files.end()) {
        test_shape(found->second);
    }
    const std::map<std::string, std::string> again = generate_files(*module);
    check(files == again, "generation is deterministic");
    const std::filesystem::path dir(TESSERA_CODEGEN_ASYNC_EFFECT_GOLDEN_DIR);
    for (const auto& [path, text] : files) {
        if (path.find(".g.hpp") == std::string::npos) {
            continue;
        }
        const std::filesystem::path golden = dir / path;
        if (write) {
            std::filesystem::create_directories(dir);
            std::ofstream(golden, std::ios::binary) << text;
            continue;
        }
        check(read_file(golden) == text, path + " matches its golden (run with --write)");
    }
    return finish("codegen async effect tests");
}
