// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_behavior_payload` test (#1178): compiles the TSX of
// `codegen_behavior_payload_fixture.hpp` through the real front end and the ADR-040 generator and
// writes the generated headers into the directory given as argv[1]. Exit 1 with the first
// diagnostic on any failure.

#include "codegen_behavior_payload_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_behavior_payload_emit <out-dir>\n";
        return 2;
    }
    namespace fixture = tessera::test::behavior_payload;
    std::string error;
    const auto module = fixture::compile(error);
    if (!module) {
        tessera::testing::err() << error << "\n";
        return 1;
    }
    const auto generated = tessera::compiler::codegen::generate(*module, {}, std::nullopt);
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    for (const auto& file : *generated) {
        const std::filesystem::path path = std::filesystem::path(argv[1]) / file.path;
        std::filesystem::create_directories(path.parent_path());
        tessera::detail::write_if_changed(path, file.text);
    }
    return 0;
}
