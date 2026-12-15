# V1-M3 Backends and shader chain ([milestone 3](https://github.com/thnak/Tessera/milestone/3))

Part of the [V1 roadmap](README.md). Moved verbatim from `AGENTS.md` on 2026-12-15; the
scheduling rules (farming protocol, priority tracks) stay in [`AGENTS.md`](../../AGENTS.md).

ADR-049 is Accepted and the shader chain is on `main`; WebGPU is Tier 1: its CI lane (`wasm-build` + `wgsl-validation`) is green on GitHub (promoted 2026-11-13).

- [x] WebGPU first slice (mapping tables, WGSL registry, unbuilt skeleton) —
      `src/rendering/backend/webgpu/`, `tests/unit/webgpu_mapping_tests.cpp`.
- [x] #159: `shader_id`, portable shader branch, opt-in cross-compile — PR #84 plus the closing
      slice: the normative id-to-source table and the identity rule in
      [`docs/specs/shader-manifest-v1.md`](../../docs/specs/shader-manifest-v1.md) section 3.2, the
      opt-in section 5.1, and the `shader-cross` lane in `.github/workflows/linux.yml` that runs
      `TESSERA_SHADER_CROSS=ON` (10 `shader_cross_*` + `shader_parity`, `dxc` skipped on Linux);
      the lane found and fixed a real defect — Linux glslang 16.1 lowered the by-value
      `ClipUniform` parameter to `OpCopyLogical`, which naga rejects, so
      `src/rendering/backend/vulkan/shaders/batched2d.frag` indexes the clip block instead
      (Vulkan pixels unchanged: `batched2d_golden`, `batched2d_shapes_golden`, `rounded_clip`,
      `glass_composite_gpu`, `damage_equivalence` pass). Cross tools in
      [`docs/guides/writing-a-backend.md`](../../docs/guides/writing-a-backend.md) section 7.1.
- [x] #160: RHI `version.hpp` + `Device::capabilities()` + docs-gate check on RHI header changes —
      `include/tessera/rendering/rhi/version.hpp`, `RhiCapabilities` reported by null/Vulkan/WebGPU
      (`tests/gpu/rhi/rhi_null_tests.cpp`, `rhi_buffer_bounds_tests.cpp`), gate in
      `scripts/check_docs.py` (`scripts/tests/test_check_docs.py`).
- [x] #161: Backend-selectable GPU harness, `tolerance.json`, conformance summary — null/Vulkan pass —
      `tests/gpu/conformance/` (`gpu_conformance_null`, `gpu_conformance_vulkan`,
      `gpu_conformance_summary`), `tests/golden/tolerance.json` resolved by
      `scripts/golden_tolerances.py` in `tests/gpu/CMakeLists.txt`.
- [x] #162: `docs/guides/writing-a-backend.md`, tiers table, backend build tools in dependencies.md —
      [`docs/guides/writing-a-backend.md`](../../docs/guides/writing-a-backend.md) (tiers, RHI members,
      version/`capabilities()`, shaders, build wiring, suite, checklist),
      [`docs/specs/dependencies.md`](../../docs/specs/dependencies.md) "Backend build tools".
- [x] #163: Emscripten CI lane + WGSL validation — WebGPU promoted to Tier 1 —
      `.github/workflows/webgpu.yml`, `scripts/ci/validate_wgsl.py`, ADR-049.
- [x] #245: Cross-backend image parity: a fixed scene set on every available backend against the
      lavapipe reference, SSIM and deltaE with edge-rounding vs structural classes, tolerances per
      backend pair in `tolerance.json` — landed in PR #261 (`tests/gpu/backends/`,
      `include/tessera/rendering/golden/parity.hpp`).
