// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/harness/json_value.hpp"
#include "tool_registry.hpp"
#include "tool_session.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

// `apply_edits` (docs/specs/designer-studio-v1.md section 8, docs/specs/mcp-server-v1.md section
// 6).
//
// **In memory first.** The edits land in the session's pending overlay and nothing on disk changes
// until a call says `write: true`, which persists every pending file (including those of earlier
// calls) and clears the overlay. Only accepted project text can be edited (source, style, config,
// theme), never an asset, a developer C++ file or generated output, and never through a symbolic
// link. The call is atomic: one bad edit refuses all of them.
namespace tessera::mcp {

// One replacement of a byte range of a file by new text (designer-protocol-v1.md section 3.3).
struct TextEdit {
    std::string file; // project-relative, as the client spelled it
    std::size_t offset = 0;
    std::size_t length = 0;
    std::string new_text;
};

// Decodes the `edits` argument, or nullopt when it is not an array of
// `{file, offset, length, newText}` objects (`length` may be omitted and means 0).
[[nodiscard]] std::optional<std::vector<TextEdit>> parse_text_edits(const JsonValue& edits);

// Applies `edits` (offsets refer to each file as it stood before this call) and answers
// `{write, applied, files:[{path, size, digest, status, diagnostics?}], pending}`. `status` is
// `pending` or `written`; `diagnostics` is the diagnostics document of the edited source, compiled
// in memory, so an agent sees the effect of an edit in one call. An empty `edits` with `write`
// flushes the pending overlay.
[[nodiscard]] ToolResult run_apply_edits_tool(SessionState& state, std::span<const TextEdit> edits,
                                              bool write);

} // namespace tessera::mcp
