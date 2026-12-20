# ADR-099: glTF 3D viewer and an additive RHI 3D extension

- Status: Accepted
- Date: 2026-12-08
- Area: media
- Issues: none
- Evidence: Accepted (slices 0-4 landed): [camera.hpp](../include/tessera/ui/viewer3d/camera.hpp), [gltf_loader.cpp](../src/ui/viewer3d/gltf_loader.cpp), the slice-4 renderer ([viewer_renderer.hpp](../include/tessera/ui/viewer3d/viewer_renderer.hpp), [viewer3d_pipeline.cpp](../src/rendering/backend/vulkan/src/viewer3d_pipeline.cpp)) and [viewer3d.md](../docs/design/viewer3d.md) hold the viewer/RHI work; slice 5 (surface/host) and later remain.
- Related: [ADR-049](ADR-049-backend-extensibility.md) (RHI versioning), [ADR-050](ADR-050/README.md) (native render surfaces), [ADR-028](ADR-028-custom-native-elements.md) (custom native elements), [ADR-009](ADR-009-deterministic-headless-golden-tests.md) (lavapipe goldens), [ADR-087](ADR-087-dormant-subtrees-and-windowing.md), [viewer3d design](../docs/design/viewer3d.md), [dependencies.md](../docs/specs/dependencies.md), [custom-elements-v1.md](../docs/specs/custom-elements-v1.md) section 7
- History: **Proposed** (owner decision 2026-12-08: a glTF viewer follows the Map component; the RHI extension and the loader pick are proposed here for approval)

## Context

Apps need to show a 3D model (a product, a part, a scene) inside an ordinary 2D page, clipped, ordered and
laid out like any other box. The framework has no depth buffer, no index-buffer binding and no model loader.
The RHI already has most of the rest: vertex layouts, push constants, storage buffers (1.12), texture arrays
(1.7), mip chains, 4x MSAA targets with resolve, sampled render targets (1.3), per-category memory accounting.
Custom-elements-v1 section 7 sketches offscreen 3D composition but nothing implements it.

## Decision

1. **Scope.** A `Viewer3D` component shows glTF 2.0 static meshes with PBR-lite metallic-roughness
   materials and an orbit camera. No animation, skinning, morph targets, image-based lighting, shadows or
   compressed-mesh extensions in V1. Required extensions the viewer does not support are a load error; the
   supported and ignored sets are the table in the design note, section 1.1.
2. **Loader: cgltf**, vendored (MIT, single C header, no dependencies, allocator callbacks, no exceptions).
   tinygltf and fastgltf (both MIT) are not chosen: the first brings a JSON library and image decoding the
   repository already has, the second adds simdjson. Images are decoded by the existing `stb_image` path.
   All parsed data is untrusted and re-validated against hard limits before any GPU object exists.
   Vendoring happens in slice 1 with a pinned commit, hash, `dependencies.md` status and
   `THIRD_PARTY_NOTICES.md` entry; this ADR only lists cgltf as a candidate.
3. **RHI 1.28, additive** (1.27 was taken by the `mix-blend-mode` composite on main).
   `TextureFormat::Depth32Float`, `RenderTargetDesc::depth_attachment`/`depth_clear`,
   `PipelineDesc::depth`, `cull`, `front_face`, `topology`, `IndexType`,
   `CommandList::bind_index_buffer`/`draw_indexed`, `Device::draw3d_capabilities()`,
   `MemoryCategory::Model3D`. Everything defaults to off or throws, so no existing backend or caller changes.
   No new uniform-buffer binding is added: frame and material data use the existing storage buffer, per-draw
   data uses push constants, and textures use the existing texture array. The contract, the null-backend
   semantics (records and validates, produces no pixels) and the Vulkan and WebGPU mapping are the design
   note's section 4.
4. **Composition.** The 3D pass renders into a node-sized color-plus-depth render target (4x MSAA resolved),
   recorded before the window pass, and the 2D scene draws one quad sampling it from the node's paint slot.
   Host and surface follow the ChartSurface/ChartSurfaceHost pattern: a dirty-driven host, nothing recorded
   when clean, so a static viewer idles with zero presents.
5. **Depth is target-owned and transient** (not sampled, not stored) in V1. Sampling depth, cube maps and a
   premultiplied composite are later additive bumps.
6. **Goldens** come from lavapipe with scenes built in code or tiny embedded fixtures; no third-party model is
   committed.
7. **Safety and budgets.** Load runs off the UI thread and returns `std::expected`; limits on file size, node
   count, triangles and image bytes; a per-viewer GPU budget (default 128 MiB) charged to
   `MemoryCategory::Model3D`; at most a few live targets per page with dormancy release.
8. **Accessibility.** Role `img` with a required `alt`, full keyboard parity for orbit, zoom, pan and reset,
   optional named-parts list, reduced-motion clamping.
9. **Order.** Slices 0 to 7 of the design note; the Vulkan path ships first, WebGPU last.

## Consequences

- One additive RHI bump gives every backend a path to 3D. The null backend can prove command streams but not
  depth correctness; lavapipe goldens carry that.
- A new vendored dependency (cgltf) enters the shipped binary only through the viewer; it is a build option so
  the Wasm designer preview can omit it until the size budget is measured.
- Static, bind-pose-only models cover product and part viewing; animated characters need a later ADR and
  likely a skinning compute or vertex path.
- GPU memory is the real cost (textures and MSAA targets), hence the explicit budget and the dormancy rule.
- Slice 0, the orbit camera math (`include/tessera/ui/viewer3d/camera.hpp`), is implemented with this ADR and
  touches no RHI header.

## Alternatives considered

- **Embed a 3D engine** (Filament, bgfx, three.js in the preview): large dependencies, their own renderers and
  device ownership, and a second GPU abstraction beside the RHI; rejected by the buy-infrastructure rule only
  where it fits, and it does not here because the RHI is the one seam to the GPU.
- **Inline 3D into the window pass** (custom-elements-v1 section 7.2): needs a depth attachment on the window
  target, forces an opaque leaf and breaks clipping and overlap with later 2D; kept as an advanced mode of the
  generic custom element, not for the viewer.
- **CPU software rasterization into a texture**: no new RHI surface, but cannot meet 1M triangles at frame
  rate and duplicates the GPU path.
- **A uniform-buffer binding** instead of storage buffer plus push constants: one more descriptor kind on every
  backend for no capability the existing seams lack.
- **tinygltf or fastgltf**: see decision 2.

## Follow-up

- Slice 1: vendor cgltf; slice 2: RHI 1.28 (update `scripts/public-api-baseline.txt`); slices 3 and 4: Vulkan
  draw 3D and the renderer. Done; slice 5 (surface, host, input, a11y, loss recovery) and later remain.
- Re-measure the Wasm size budget before slice 7.
- Decide with the owner whether transparent viewers should be a default (needs the premultiplied composite).
- Later ADR addenda: animation and skinning, image-based lighting, shadows, mesh and texture compression.
