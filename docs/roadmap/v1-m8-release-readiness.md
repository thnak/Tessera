# V1-M8 Release readiness ([milestone 8](https://github.com/thnak/Tessera/milestone/8))

Part of the [V1 roadmap](README.md). Moved verbatim from `AGENTS.md` on 2026-12-15; the
scheduling rules (farming protocol, priority tracks) stay in [`AGENTS.md`](../../AGENTS.md).

Acceptance: a real app ships and passes validation layers and golden tests in CI.

- [x] #192: Crash capture, symbolication and an opt-in uploader. A forced crash in a
      **child process** writes a report (`tessera.crash.v1`, `reason=access_violation`,
      `code=3221225477`), and symbolication resolves against a real 3,035-symbol `/MAP`
      and a real `.symtab`. The uploader is off by default, proven by four paths asserting
      `call_count() == 0`, with a planted-marker redaction test. Evidence:
      `include/tessera/diagnostics/crash_*.hpp`, `tests/unit/crash_{capture,symbols,
      upload}_tests.cpp`.
      **Open finding:** a Release Windows build emits **no PDB and no `/MAP`** (verified: 576
      executables, 26 PDBs all from `_deps`, 0 maps), so a release crash report has addresses
      and no names until the packaging lane ships one. Minidumps need an out-of-process
      handler (Crashpad/WER), which is a `dependencies.md` decision.
- [x] #193: Updates and distribution. Channel data, an append-only release ledger, derived
      and committed wire manifests, and the update-client **policy** seam. Two `project` runs
      are byte-identical, the gate refuses a signature with no pinned key, and `plan_update`
      refuses an unsigned package rather than faking verification. Evidence:
      `release/{channels,ledger}.json`, `scripts/{gen,check}_release_manifest.py`,
      `docs/guides/packaging.md` section 15.
      **Not landed, each needing a decision:** signing (an Ed25519 key and a CI secret), the
      update host, the downloader (no test may open a socket), staging/rollback-apply, and
      deltas (the spec defers them to v1.1).
- [x] #194: Versioning policy for RHI/IR/project config; public API listing gate (#76).
      Two gates, deliberately not one: `check_public_api.py` records declaration-level surface
      (2,275 lines / 321 files) and **refuses removals**; `check_version_policy.py` fails an
      unversioned breaking change to the RHI headers, IR schema or `tessera.json`. The second is
      not a duplicate: #76 is blind to enumerators, class members, defaults and config schemas,
      which is most of what breaks. `docs/specs/versioning-v1.md` section 11 is the policy.
- [x] #195: i18n app-framework module. `LocaleTable::resolve` over ordered requests, a compiled
      `MessageCatalog` with a fallback chain, and a `LocalizedText` binding whose dirty mask is
      **computed**: a wider translation raises `Layout | Paint | Render`, a same-width one only
      `Paint | Render`, a direction flip adds `Style`. Evidence:
      `include/tessera/appfw/i18n_*.hpp`, `tests/unit/appfw_i18n_*`, `docs/design/services/i18n.md`
      section 2.1. The ICU MessageFormat plural/select subset landed after
      (`message_format.hpp`, built-in CLDR plural table, `message` IR read); date/number styles
      and the catalog generator are the next slice, because they need the ICU data pack that CI does
      not enable.
- [x] #199: release CI lanes run the validation-layer and golden suites against a declared
      lane/suite matrix (15 suites on linux, 6 on windows, and 10 declared unable to run with the
      reason). The gate also found that `batched2d_vulkan_validation` **passed while warning that
      the validation layer was unavailable**, so a lane without the layer was green having
      validated nothing; that text is now forbidden. Evidence:
      `scripts/check_release_suites.py`, `.github/workflows/{linux,windows}.yml`,
      `docs/guides/packaging.md`.
- [x] #77: `tessera new` scaffolds a project the codegen CLI accepts — 12 files, two templates,
      byte-identical on a rerun with the same name. `generate`/`build`/`run` and the prebuilt
      toolchain are deliberately out of scope: the last needs a release archive and a CI decision.
      Evidence: `tools/codegen/new_project*.cpp`, `src/harness/cli.cpp`.
- [x] #1846: consume Tessera from other projects — an installed CMake package with exported
      `Tessera::` targets/components, `tessera_add_app()` / `tessera_add_component_library()` running
      the TSX compiler through `tessera_codegen --amalgamate`, FetchContent with subproject defaults,
      a vcpkg overlay port (`ports/tessera`) and a Conan recipe (`conanfile.py`) with the compiler as
      a host tool. Evidence: `cmake/tessera_sdk.cmake`, `cmake/TesseraApp.cmake`,
      `cmake/TesseraConfig.cmake.in`, `tests/consume/minimal/`, `scripts/check_consume.py`,
      `.github/workflows/consume.yml`, `docs/guides/consume.md`.
- [x] #196: navigation app-framework module. Route/back/deep-link/restore, each with a
      verbatim assertion: an unknown route is `NotFound` and records nothing, an empty-stack
      back is `Empty` and never underflows, a cold deep link seeds the root then pushes
      (`Synthesized`), and restore round-trips byte for byte through AF7's `Storage`.
      Evidence: `include/tessera/appfw/navigation_*.hpp`, ctest `appfw_navigation`,
      `docs/design/services/navigation.md` section 3.1.
- [x] #197: networking app-framework module (ADR-052). The state machine is a value type
      asserted directly, and the outcomes are **named** rather than collapsed: a deadline is
      `Timeout`, a cancel is `Cancelled`, a TLS failure is `Transport`, a refused connection
      is `Connect` (not `Offline`), and a 4xx/5xx is `HttpStatus`, not an error. No implicit
      retry, because the spec forbids one, so a deadline is asserted to be a *timer* rather
      than a sleep. Evidence: `include/tessera/appfw/net_*.hpp`, ctest `appfw_net`,
      `docs/design/networking-module.md`.
      **Back ends are one PR each** (WinHTTP, libcurl, `fetch`, NSURLSession, Android), and
      each must be configured to follow **no** redirects, since the module does.
- [x] #198: security review -- `docs/specs/security-review-v1.md`: trust boundaries over TSX,
      stylesheets, `tessera.json`, deep links, network responses, update manifests and crash
      reports, with **ten findings filed** (#397-#405, #409), each probed and carrying a
      `file:line`. The headline finding is that **the compiler's escaping held but its resource
      bounds did not**: a 7 KB imported stylesheet aborted `tessera_codegen` with `0xC00000FD`.
      Both stack overflows (S1 selector recursion, S2 nested at-rules) are **fixed** in a
      follow-up PR with regression tests that assert the call returns at all.
      **Remediation: 9 of 10 findings fixed** -- #397/#398 (#410), #399 (#413), #400 (#417),
      #401 (#416), #402 (#415), #403 (#414), #404 (#419), #409 (#418). Only #405 remains, and
      it needs a spec decision rather than a patch: `ui.limits.*` is documented as configurable
      in `project-config-v1.md` but nothing reads it, so either the keys get wired to the
      existing `TESSERA_*` limits or they come out of the schema.
- [x] #13: memory budgets in CI. 11 rows enforce at 0% tolerance (`sizeof_node` 312,
      `sizeof_input_event` 344, `sizeof_paint_data` 512, `sizeof_node_id` 8, five allocation
      counts) because the probe runs twice and fails if the two disagree; 2 RSS rows warn,
      because the two lanes differ 11% with an identical `sizeof(Node)`, so RSS cannot be a
      shared enforced number. `--update` refuses to loosen. Android PSS and VMA are
      **declared and deliberately unmeasured**, and the validator rejects a budget on them.
      Evidence: `scripts/check_memory_budget.py`, `tests/golden/perf/memory_budget.json`.
- [x] #1844: diagnostics: built-in tracer with Perfetto export. A fixed-storage bounded ring with
      clock/ManualClock microsecond timestamps, start/stop API, CPU zones on frame stages
      (`frame`/`style`/`layout`/`paint`/`upload`/`present`), services and Stage, RHI timestamp
      intervals on a GPU track, and a Chrome/Perfetto JSON export that opens in `ui.perfetto.dev`;
      `--trace` on the harness CLI and samples/notes plus the local protocol `trace` start/stop
      command. Evidence: `include/tessera/diagnostics/trace.hpp`, `src/diagnostics/trace.cpp`,
      `tests/unit/diagnostics_trace_tests.cpp`, `tests/unit/tracer_frame_tests.cpp`.
