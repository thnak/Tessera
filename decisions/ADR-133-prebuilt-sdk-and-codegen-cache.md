# ADR-133: Prebuilt SDK for apps, source checkout for contributors, content-hashed codegen cache

- Status: Proposed (direction chosen; the SDK route and the shared codegen cache are not implemented)
- Date: 2026-12-11
- Related: [ADR-012](ADR-012-static-linking.md) (static linking), [ADR-015](ADR-015-code-style-build-cache.md) (build-cache-friendly translation units), [ADR-032](ADR-032-bundled-component-library.md) (bundled component library), [ADR-040](ADR-040-generated-base-and-developer-class.md) (generated base and developer class), [ADR-047](ADR-047-component-library-layers-and-design-language.md) (component library layers), [ADR-048](ADR-048-precompiled-embedded-stylesheets.md) (precompiled embedded stylesheets), [ADR-088](ADR-088-build-time-style-resolution.md) (build-time style resolution)

## Context

Two different things are called `tessera-ui`: the C++ UI runtime target, and the TSX component
package under `packages/tessera-ui` ([ADR-032](ADR-032-bundled-component-library.md),
[ADR-047](ADR-047-component-library-layers-and-design-language.md)). Both reach an app through the
same build.

Today only route B works ([project generator](../docs/guides/project-generator.md)): the generated
app CMake calls `add_subdirectory()` on a Tessera checkout, so the first app build compiles the
whole engine, statically links it ([ADR-012](ADR-012-static-linking.md)), and runs the TSX → IR →
C++ generator over the bundled `tessera-ui` package. Later builds are incremental (Ninja/MSBuild),
the generator skips components whose input or config hash is unchanged, and ccache/sccache
([`cmake/CompilerCache.cmake`](../cmake/CompilerCache.cmake),
[ADR-015](ADR-015-code-style-build-cache.md)) reuse objects. That is a good contributor loop and a
poor first-run experience for an app developer, and it makes every app's CI rebuild the engine.

Route A, an installed SDK consumed with `find_package`, is documented as the target contract but is
not released.

Other frameworks show the two poles. Qt and Slint ship prebuilt libraries with a CMake/vcpkg
package; JUCE and Dear ImGui distribute source that is compiled into the app; Flutter's CLI
downloads prebuilt engine artifacts per platform, so app builds never compile the engine.
Tessera's static-linking requirement rules out Qt's shared-library model
([ADR-012](ADR-012-static-linking.md)), but not the prebuilt-artifact model.

## Decision

1. **Two supported routes over one source of truth.** Route A, the default for app developers once
   released: a versioned prebuilt SDK of static libraries, headers and a CMake package config,
   consumed with `find_package(Tessera CONFIG REQUIRED)`. Route B, for contributors, debugging and
   custom builds: `add_subdirectory()` of a checkout, as today. Both build from the same presets
   and both must stay green.
2. **SDK artifacts are content-addressed and pinned.** An artifact is identified by Tessera
   version, platform, architecture, compiler and compiler version, configuration, and sanitizer
   variant where one is shipped, with a SHA-256 manifest. There is no ABI promise across
   artifacts: static linking means an app rebuilds against the exact SDK it resolves
   ([ADR-012](ADR-012-static-linking.md)), so a mismatch is a configure-time error, not a
   link-time surprise.
3. **The `tessera` CLI resolves and fetches the matching SDK artifact** (Flutter-style) instead of
   asking the developer to build the engine. Cache and offline directories are explicit, and a
   missing artifact names the exact tuple that was looked for.
4. **`tessera-ui` stays a source package, and its codegen output is cached by content hash.**
   [ADR-032](ADR-032-bundled-component-library.md) requires source plus generated C++, with no
   opaque binaries. The cache key covers source text, TSX subset version, component catalog and
   package version; entries are shared across projects and are never reused when any key input
   changes.
5. **Compile caches are part of the contract.** ccache/sccache
   ([ADR-015](ADR-015-code-style-build-cache.md)) stay mandatory in CI, and precompiled headers or
   unity builds are enabled only where measured to help. Under static linking, rebuild cost, not
   ABI stability, is the thing to optimize.
6. **Distribution channels.** Direct SDK download, plus vcpkg and Conan ports for the C++ SDK. The
   SDK and `tessera-ui` are versioned together and pinned exactly by an app.

## Consequences

- App developers get a short first build; CI and users reuse the same artifacts.
- Cost: an artifact matrix (OS × architecture × compiler × configuration), release engineering,
  checksums/signing, and a cache-invalidation design that must be correct rather than merely fast.
- Version skew becomes possible between SDK, `tessera-ui` and the CLI; the CLI validates the
  triple and reports named `TESSERA_*` diagnostics.
- Route B remains the source of truth and must keep building under `add_subdirectory()`; the
  `check_cmake_embeddable.py` gate already enforces that framework CMake never reads the parent
  project's directories.
- A stale codegen cache is a correctness bug, not a performance bug: the key covers every input
  that changes output, and the generator's existing hash-based skip remains the fallback.

## Alternatives

- **Source-only distribution (JUCE, Dear ImGui):** rejected as the default for app developers
  because the first build compiles the engine; kept as route B.
- **Shared libraries and a Qt-style SDK:** rejected by
  [ADR-012](ADR-012-static-linking.md) (static linking is a hard requirement).
- **`FetchContent` of the Tessera source:** a transport for route B, not a distribution model; it
  does not remove the build cost.
- **A monolithic prebuilt app runtime (Godot-style):** rejected because apps are developer C++
  ([ADR-040](ADR-040-generated-base-and-developer-class.md)) compiled against the framework, not
  data loaded by a fixed engine.
- **Rebuilding `tessera-ui` on every configure:** rejected as wasted work; the content-hash cache
  replaces it.

## Follow-up

- Define the artifact matrix, manifest schema and naming, and which presets produce release
  artifacts.
- Implement the `tessera` CLI verbs (`fetch`, `build`, `doctor`) from the target contract in the
  [project generator guide](../docs/guides/project-generator.md).
- Publish a vcpkg port and a Conan recipe.
- Specify the codegen cache layout, key, eviction and `TESSERA_*` diagnostics; measure a cold app
  build against an SDK build.
- Measure precompiled-header and unity-build gains before enabling either by default.
