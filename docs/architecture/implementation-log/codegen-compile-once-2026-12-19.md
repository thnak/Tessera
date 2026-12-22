# Compile the generated base once (2026-12-19)

Part of the [implementation log](../implementation-log.md). Every generated base is a
`template <class Self> struct XBase` with its member bodies inline in `X.g.hpp`, and the developer
class `X final : gen::XBase<X>` is what every consumer includes, so every translation unit that
used `X` instantiated and optimized all of `XBase<X>` again. The gallery page table made that the
slowest part of the build.

## What changed

The scaffold the CLI writes for a **new** developer class now carries an explicit-instantiation
pair:

- `X.hpp`, after the class: `extern template struct gen::XBase<X>;`
- `X.cpp`, after the binding definitions: `template struct gen::XBase<X>;`

`scaffold(module, compile_once)` in `src/compiler/codegen/src/module/scaffold.cpp` adds the pair; the CLI
driver (`tools/codegen/regenerate_developer.cpp`) passes `true`.

## Design answers

1. **Where the pair lives.** In the developer files the CLI scaffolds, not in a new generated file.
   A generated `X.inst.cpp` would be a new output that every hand-kept output list has to name (the
   gallery, guibench, notes, forms-rhf and codegen test targets list their outputs by hand, because a
   custom command must name its outputs at configure time), so it would need a CMake edit per
   project, while `X.cpp` is already compiled once by every target that links the component (the
   binding bodies live there; `tessera_add_app` amalgamates it). The pair cannot go in `X.g.hpp`:
   the base cannot see when `X` becomes complete, and the explicit definition needs a complete `X`.
2. **Existing developer files** are never touched and keep compiling unchanged: they have no pair, so
   they behave as before and cannot hit an ODR or duplicate-instantiation error. Adding the pair
   later is a two-line edit by hand. `tessera_codegen --verbose` reports
   `TESSERA_CG_BASE_INLINE` (a note, not a warning, exit code unchanged) for a developer header
   that has no `extern template struct gen::XBase<` line. An existing build tree keeps its old
   scaffolds, so delete them to pick the new ones up.
3. **Fallbacks.** There is no generic component in the IR (every base is `template <class Self>`),
   and `XBase<Y>` for another derived `Y` is a different specialization the pair does not touch.
   What the pair does require is that `X.cpp` is linked wherever `X.hpp` is used, because the
   bodies now exist only there. In-process callers of `scaffold()` that write only the header (the
   inline-only clock fixtures) keep `compile_once=false`, which is today's output. A hand-kept target
   that omitted a component's `.cpp` (it was empty for a component without bindings) now fails to
   link with an undefined `XBase<X>::...`; `tests/unit/forms_rhf` listed `Field` and `Form` but not
   `FieldLabel`/`FieldStatus` and was fixed. Delete the two lines to fall back for one component.
4. **Hoisted expression members** (b8698b898) are members of the base, so the explicit definition
   covers them; nothing else changed. `detail::Thunks<Self>` is not part of `XBase<X>` and is still
   instantiated where used.
5. **CMake.** No new generated source, so nothing to add to a target and nothing for
   `scripts/check_duplicate_sources.py` to flag. The one build-file change: `gallery_pages` now links
   `tessera_virtual` and `tessera_appfw_core`, because every page object now contains the whole base
   and so references the virtualization and service-context code that a test calling only a few
   members never pulled in.
6. **Sanitizers / state.** The pair adds no global state and no registration; it moves where
   inline members are emitted.

## Measured (Linux box, GCC 15.2, `-O3`, ccache off, same flags, -j26)

| | before | after |
| --- | --- | --- |
| `wavec_fixture.cpp` | 1:16, 3.8 MB obj, 1.9 GB RSS | 0:34, 1.1 MB, 1.5 GB |
| `samples/gallery/page_table_tests.cpp` | 3:01, 9.2 MB, 2.4 GB | 0:57, 2.0 MB, 2.0 GB |
| `samples/gallery/main.cpp` | 3:12, 9.5 MB, 3.0 GB | 1:10, 2.5 MB, 2.2 GB |
| all gallery executables, rebuilt from no objects | 236 s | 121 s |
| `gallery` executable | 24,488,088 bytes | 27,074,664 bytes |

In the "after" column a unit may still instantiate the bodies of its children, see the next section.

The executable grows because the explicit definition emits every member of every base, including
non-virtual members an object file previously dropped when nothing called them.

## The bodies are no longer `inline` (2026-12-22, issue #1893)

The pair above stopped other units from *emitting* a base's members, not from compiling them: every
definition carried `inline`, and `extern template` does not suppress the implicit instantiation of an
inline function. Each parent still instantiated and optimized the bodies of its children. The emitter
no longer writes the word (`append_member` in `base_parts.cpp`). A member of a class template may be
defined in several units without it, so this needs no other change:

- A developer class **with** the pair is compiled in its `X.cpp` only.
- A developer class **without** the pair compiles and links as before: each unit instantiates what it
  uses and the linker merges the copies. No developer file has to change.
- What stays implicitly instantiated is what `extern template` never covers: accessors defined in the
  struct body and members with a deduced return type.
- The pair now is in every repository developer class that has its own `.cpp` (the samples) and in the
  `App` that `tessera new` writes. Header-only test and sample classes, the `tests/consume/minimal`
  app and a few test fixtures stay without it, which keeps that form covered.

Linux box, Clang 21, `ci-clang` (`-O3`), ccache off, gallery of 279 generated objects. CPU is user time
of the build, or the lowest of three runs for one unit, on a shared machine whose load differed between
the two columns (Countdown, which has no children, shows about 10% of that):

| | `inline` | not `inline` |
| --- | --- | --- |
| `WaveCPage.cpp` | 34.5 s, 711,528 B | 8.9 s, 687,088 B |
| `Countdown.cpp` | 4.9 s, 304,128 B | 4.4 s, 304,128 B |
| all generated objects from none, -j8 | 800-816 s | 452-480 s |
| the same, wall | 114-118 s | 65-70 s |
| `main.cpp` | 142.8 s | 47.6 s |
| `page_table_tests.cpp` | 119.8 s | 34.9 s |
| generated objects | 23,344,632 B | 23,008,576 B |
| `gallery` executable | 26,091,648 B | 25,914,632 B |
| body-only edit of `Button` | 21 units, 171 s, 45 s wall | 21 units, 64 s, 11 s wall |

A body-only edit does **not** rebuild one unit: the bodies are still text of `X.g.hpp`, so every includer
recompiles, only faster. One unit needs the bodies out of the header, which is the `.g.cpp` of
`--data-driven-template` ([data-driven components](../../design/data-driven-components.md)).
