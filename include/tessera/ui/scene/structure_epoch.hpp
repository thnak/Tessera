// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::ui {

// Bumped whenever any node gains or loses a child. A cache keyed on the shape of the scene (the
// selector tree) compares it to rebuild instead of patching. Process-wide on purpose: it is a
// conservative "something changed shape" signal, never a per-scene identity.
[[nodiscard]] std::uint64_t scene_structure_epoch() noexcept;

// Bumped on everything `scene_structure_epoch` is, and also when a node's id is reassigned or a
// subtree is destroyed without being removed first. A retained id -> node lookup is valid only
// while this has not moved; it is separate from the structure epoch because that one gates layout
// and style-tree reuse, which destroying a throwaway node must not disturb.
[[nodiscard]] std::uint64_t scene_identity_epoch() noexcept;

// Bumped whenever any node's programmatic `visible()` flips. A walk that skips invisible subtrees
// (interaction sync, the transition bridge) compares it to know whether a node it did not revisit
// could have entered or left the rendered tree since its last whole walk.
[[nodiscard]] std::uint64_t scene_visibility_epoch() noexcept;

// Called by the one setter that flips `visible()`.
void note_scene_visibility_change() noexcept;

// How many live nodes carry `focus_trap`, across every scene. Zero means a whole-tree search for
// the active trap cannot find one, so `FocusManager::sync_focus_trap` (which runs every frame)
// skips its walk of the scene. Process-wide and conservative: another scene's trap only makes the
// walk run.
[[nodiscard]] std::uint32_t scene_focus_trap_count() noexcept;

// Called by the one setter that flips `focus_trap` and by the destructor of a node that still has
// it.
void note_focus_trap_change(bool added) noexcept;

// How many live nodes carry an `aria-modal` attribute (any value), across every scene. Zero means
// no node can be the modal dialog, so the accessibility build skips its whole-tree search for one
// (`last_modal`, which cost a visit per node on every build). Process-wide and conservative:
// another scene's dialog only makes the walk run, and a count that drifted high is safe, one that
// drifted low is not, so every path that drops a table holding the attribute decrements.
[[nodiscard]] std::uint32_t scene_aria_modal_count() noexcept;

// Called by `NodeMetadata` when a node gains the attribute, loses it (clear), or dies holding it.
void note_aria_modal_change(bool added) noexcept;

} // namespace tessera::ui
