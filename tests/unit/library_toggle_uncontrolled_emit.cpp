// SPDX-License-Identifier: MIT
//
// Build-time tool of the `library_toggle_uncontrolled` test (#1048): compiles the library
// `Switch.tsx`, `Checkbox.tsx`, `Icon.tsx` and `icons/IconGlyph.tsx` (argv[2..5]) and the host TSX
// of `library_toggle_uncontrolled_fixture.hpp` through the real front end and the ADR-040
// generator, writing the headers into argv[1]. Exit 1 with the first diagnostic on any failure.

#include "library_toggle_uncontrolled_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

int main(int argc, char** argv) {
    if (argc != 6) {
        tessera::testing::err()
            << "usage: library_toggle_uncontrolled_emit <out-dir> <Switch.tsx> <Checkbox.tsx> "
               "<Icon.tsx> <IconGlyph.tsx>\n";
        return 2;
    }
    namespace fixture = tessera::test::toggle_uncontrolled;
    const char* names[] = {"ui/Switch.tsx", "ui/Checkbox.tsx", "ui/Icon.tsx",
                           "ui/icons/IconGlyph.tsx"};
    std::vector<fixture::Source> library;
    for (int i = 0; i < 4; ++i) {
        std::ifstream in(argv[2 + i], std::ios::binary);
        library.push_back(
            fixture::Source{names[i], std::string((std::istreambuf_iterator<char>(in)),
                                                  std::istreambuf_iterator<char>())});
    }
    std::string error;
    const auto module = fixture::compile(library, error);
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
