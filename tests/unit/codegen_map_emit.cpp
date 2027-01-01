// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_map` runtime test: it compiles the real
// `packages/tessera-ui/Map.tsx` (TESSERA_MAP_TSX) and a one-map page (TESSERA_MAP_PAGE_TSX) and
// writes the generated headers. See codegen_record_prop_pipeline.hpp.

#include "codegen_record_prop_pipeline.hpp"

#ifndef TESSERA_MAP_TSX
#error "TESSERA_MAP_TSX must name packages/tessera-ui/Map.tsx"
#endif
#ifndef TESSERA_MAP_PAGE_TSX
#error "TESSERA_MAP_PAGE_TSX must name tests/unit/codegen_map/MapPage.tsx"
#endif

int main(int argc, char** argv) {
    using tessera::test::record_prop_emit::read_text;
    using tessera::test::record_prop_emit::SourceFile;
    return tessera::test::record_prop_emit::emit_project(
        {SourceFile{"ui/Map.tsx", read_text(TESSERA_MAP_TSX)},
         SourceFile{"ui/MapPage.tsx", read_text(TESSERA_MAP_PAGE_TSX)}},
        argc, argv);
}
