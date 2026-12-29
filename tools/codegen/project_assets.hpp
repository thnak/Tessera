// SPDX-License-Identifier: MIT

// The `assets` object of `tessera.json` (docs/specs/project-config-v1.md `assets`): the theme and
// font-pack paths, theme pins, and the image roots and image limits. Split from
// `project_identity.cpp` so each unit stays within the file-size budget; the readers here fill the
// matching `ProjectIdentity` fields and set `why` on a malformed entry.

#pragma once

#include "project_identity.hpp"
#include "tessera/harness/json_value.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {

// A project-relative POSIX path with no absolute prefix or `..` escape, normalized from
// backslashes. Sets `why` and returns false on a malformed value.
[[nodiscard]] bool normalize_project_path(std::string_view raw, std::string& out, std::string& why);

// Reads the optional `assets.<key>` path (`theme`).
[[nodiscard]] bool read_asset_path(const tessera::harness::JsonValue& config, std::string_view key,
                                   std::string& out, std::string& why);

// Reads the optional `assets.fontPack`: one path, or an array of paths when the app takes faces
// from several packs.
[[nodiscard]] bool read_font_packs(const tessera::harness::JsonValue& config,
                                   std::vector<std::string>& out, std::string& why);

// Reads the optional `assets.images` array (project-relative directories or files, in order).
[[nodiscard]] bool read_image_roots(const tessera::harness::JsonValue& config,
                                    std::vector<std::string>& out, std::string& why);

// Reads one optional `assets.<key>` non-negative integer; absent keeps the default in `out`.
[[nodiscard]] bool read_asset_limit(const tessera::harness::JsonValue& config, std::string_view key,
                                    std::uint64_t& out, std::string& why);

// Reads the optional `assets.themePins` object (theme id -> version pin).
[[nodiscard]] bool read_theme_pins(const tessera::harness::JsonValue& config,
                                   ProjectIdentity& identity, std::string& why);

// Reads the optional `ui.limits` object (the front end limits, each greater than 0 and at most its
// ceiling) and the optional `ui.cost` object (the cost-warning limits). Both are bounded because a
// project config is untrusted input: an unbounded `maxNestingDepth` would let the parser recurse
// past the stack (#1504). Split from `project_identity.cpp` so that unit stays within the size
// budget.
[[nodiscard]] bool read_ui_limits(const tessera::harness::JsonValue& config,
                                  ProjectIdentity& identity, std::string& why);
[[nodiscard]] bool read_ui_cost(const tessera::harness::JsonValue& config,
                                ProjectIdentity& identity, std::string& why);

// Reads the optional `ui.hooks` object (`allowed` and optional `strict`, project-config-v1.md).
// Absent leaves `has_hooks_allowed` false (no restriction); malformed entries set `why`.
[[nodiscard]] bool read_ui_hooks(const tessera::harness::JsonValue& config,
                                 ProjectIdentity& identity, std::string& why);

} // namespace tessera::compiler::codegen::cli::internal
