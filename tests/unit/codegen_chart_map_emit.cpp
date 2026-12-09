// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_chart_map` runtime test (ADR-103, ADR-117): it compiles the real
// `packages/tessera-ui/Chart.tsx` (TESSERA_CHART_TSX) and the gallery's `ChartMapsPage.tsx`
// (TESSERA_MAP_PAGE_TSX), whose six `<Chart type options series />` forms carry every map record,
// and writes the generated headers. The runtime test builds the page under `TestApp` and maps what
// the generated aggregates hold with `map_spec_from_records`, so the TSX types, the lowering, the
// codegen and the converter cannot drift apart unnoticed. See codegen_record_prop_pipeline.hpp.

#include "codegen_record_prop_pipeline.hpp"

#ifndef TESSERA_CHART_TSX
#error "TESSERA_CHART_TSX must name packages/tessera-ui/Chart.tsx"
#endif
#ifndef TESSERA_MAP_PAGE_TSX
#error "TESSERA_MAP_PAGE_TSX must name samples/gallery/ChartMapsPage.tsx"
#endif

int main(int argc, char** argv) {
    using tessera::test::record_prop_emit::read_text;
    using tessera::test::record_prop_emit::SourceFile;
    return tessera::test::record_prop_emit::emit_project(
        {SourceFile{"ui/Chart.tsx", read_text(TESSERA_CHART_TSX)},
         SourceFile{"ui/ChartMapsPage.tsx", read_text(TESSERA_MAP_PAGE_TSX)}},
        argc, argv);
}
