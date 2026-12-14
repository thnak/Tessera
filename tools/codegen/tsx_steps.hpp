// SPDX-License-Identifier: MIT

#pragma once

#include "scene_session.hpp"
#include "tsx_run.hpp"

#include <string_view>
#include <vector>

// The tessera_tsx step language (`--script`): one step per line, the parity
// grammar extended with the input steps the preview session already
// dispatches. Reuse, not a second dialect:
//
//   * `click <automationId>` and `call <id> [arg...]` are
//     `tests/parity/parity_runner.cpp`'s two verbs, with its argument
//     tokens (int, float, bool, quoted string);
//   * `click "<label>"` and `type <automationId> "text"` / `key <KeyName>`
//     drive the session the way the canvas does (a label click resolves by
//     visible text or accessible name, then presses at the node's centre);
//   * `advance <ms>` moves the session clock, resuming the `useAsyncEffect` runs whose
//     `await sleep` elapsed (ADR-104); `settle`, `snapshot` and `state` are accepted and
//     reported (every dispatch already settles its tree).
//
// Blank lines and `#` comments are ignored, as in both existing parsers. A
// malformed line is an error naming its line: half-running a script would
// report a different program than the author wrote.
namespace tessera::compiler::codegen::cli {

// The grammar, as one line for `--help` and usage errors.
[[nodiscard]] std::string_view tsx_script_format() noexcept;

// Parses `text` into steps. False with `error` (already line-prefixed) on
// the first malformed line; `out` is then untouched beyond what parsed
// cleanly before it.
[[nodiscard]] bool parse_tsx_script(std::string_view text, std::vector<TsxStep>& out,
                                    std::string& error);

// Plays `steps` on `session` in order, one result per step (the state after
// each). The session is the only state: a `call` resolves through the
// session's own body resolution, a `click` through its router, so this
// function cannot disagree with a canvas dispatch about what ran.
void execute_tsx_steps(PreviewSession& session, const std::vector<TsxStep>& steps,
                       std::vector<TsxStepResult>& results);

} // namespace tessera::compiler::codegen::cli
