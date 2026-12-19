// SPDX-License-Identifier: MIT
//
// Build-time tool of the `library_range_controlled` test (#1067, #1069): compiles the library
// `Range.tsx` (argv[2]), the `primitives/Slider.tsx` it composes (argv[3]) and the host TSX of
// `library_range_controlled_fixture.hpp` through the real front end and the ADR-040 generator,
// writing the headers into argv[1]. Exit 1 with the first diagnostic on any failure.

#include "library_range_controlled_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

int main(int argc, char** argv) {
    if (argc != 4) {
        tessera::testing::err()
            << "usage: library_range_controlled_emit <out-dir> <Range.tsx> <Slider.tsx>\n";
        return 2;
    }
    std::ifstream range_file(argv[2], std::ios::binary);
    const std::string range_source((std::istreambuf_iterator<char>(range_file)),
                                   std::istreambuf_iterator<char>());
    std::ifstream slider_file(argv[3], std::ios::binary);
    const std::string slider_source((std::istreambuf_iterator<char>(slider_file)),
                                    std::istreambuf_iterator<char>());
    namespace fixture = tessera::test::range_controlled;
    std::string error;
    const auto module = fixture::compile(range_source, slider_source, error);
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
