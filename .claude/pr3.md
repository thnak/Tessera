Metal half of #670 (WebGPU was #905). ADR-068 slice 2 for Metal.

## What
- `bind_storage_buffer` on Metal: `setFragmentBuffer` on the open encoder at the slot the program's cross-compiled MSL uses, replayed when the encoder opens and when the pipeline changes. Refusals match Vulkan/WebGPU (no pipeline, pipeline declares none, slot != 1, empty buffer, buffer not `BufferUsage::Storage`). `create_pipeline` refuses `PipelineDesc::storage_buffer` for a program without one; `declares_storage_buffer()` is wired; `supports_storage_buffers()` is now true.
- SPIRV-Cross numbers `[[buffer(n)]]` itself (batched2d: clip buffer at `buffer(0)`, push block at `buffer(1)`), so each MSL program records its fragment slots; `metal_shader_registry_tests` checks them against the generated MSL.
- Fixes found on the way: fragment push constants were bound at `buffer(0)` even where that is the clip buffer; the vertex stream and vertex push block both used `buffer(0)` (stream now at `buffer(30)`); no empty vertex descriptor for attribute-less pipelines and a `vertex_id`-only program draws without a vertex buffer; command lists close an open encoder on destruction.
- New `storage_probe` MSL program so the conformance check can run on Metal; the macOS workflow's conformance step runs `ctest -V` so a skip is distinguishable from a pass.
- Docs: metal-backend.md 4.2, Metal README, rhi.md, gradients.md.

## Verification (macOS runner, Metal-only dispatch)
Run https://github.com/thnak/Tessera/actions/runs/46022425038: `gpu_conformance: pass storage_buffer_bind`, totals pass=11 skip=1 fail=0 (the skip is `timestamp_query_roundtrip`; the hosted runner has a Metal device, so the storage check really ran and read back the centre pixel). The first iteration failed on a missing vertex buffer for the vertex-less probe (fixed). gates.py 15/15 locally.

## Not done / not claimed
- `supports_analytic_gradients()` stays false: no Metal test renders a gradient quad yet.
- Metal sampling is not wired at all (predates this), so the real batched2d draw path with clips has not run on Metal; only the probe and the slot assertions have.

Closes #670.

🤖 Generated with [Claude Code](https://claude.com/claude-code)