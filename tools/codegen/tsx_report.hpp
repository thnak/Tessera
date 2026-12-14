// SPDX-License-Identifier: MIT

#pragma once

#include "diagnostic_record.hpp"
#include "tsx_profile.hpp"
#include "tsx_run.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// tessera_tsx's two reports of one run: the JSON document (`--json`, the
// stable schema a test or CI threshold reads) and the human text (the same
// information, readably). Both take the run value, so the two spellings
// cannot disagree about what happened; the JSON adds the profile when one
// was measured.
//
// Schema (version 1):
//   {"tsxVersion":1,"module":..,"component":..,"built":bool,
//    "sceneNodes":N,"buildError":..,
//    "diagnostics":[{"code","severity","message","span"?,"suggestion"?}...],
//    "steps":[{"step","kind","found","dispatched","ran":[..],"unrun":[..],
//              "changed":[..],"state":[cells]}...],
//    "state":[cells],"profile"? :{"stages":[{"stage","microseconds"}...],
//                                "totalMicroseconds":N}}
// State cells use the existing `ui::StateCell` serializer
// (`state_cells_json`), so a cell reads identically in every document in
// this repo. A failed run still documents: steps empty, state the cells
// before the failure (or empty), built false.
namespace tessera::compiler::codegen::cli {

// One JSON document for the run, newline-terminated. `profile` is included
// only when measured (a nullopt means `--profile` was not asked).
[[nodiscard]] std::string tsx_run_json(const TsxRun& run,
                                       const std::optional<TsxProfile>& profile = std::nullopt);

// The human text: the module and component, the scene size, one line per
// step (ran/unrun/changed), the final cells, and the diagnostics. Always
// ends with a newline; an empty run still prints its header and error.
[[nodiscard]] std::string tsx_run_text(const TsxRun& run,
                                       const std::optional<TsxProfile>& profile = std::nullopt);

} // namespace tessera::compiler::codegen::cli
