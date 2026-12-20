# 3D viewer: glTF static models in the 2D scene

Status: proposal (ADR-099, Accepted). Slices 0 (camera math, section 13), 1 (vendored cgltf loader, `Model`, `gltf_validate`), 2 (RHI 1.28 seam, section 15), 3 (Vulkan draw 3D on lavapipe, section 16) and 4 (renderer, shaders, uploads and goldens, section 17) are implemented; slices 5+ remain design. The decision and its reasons are in
[ADR-099](../../decisions/ADR-099-gltf-3d-viewer-and-rhi-3d-extension.md); this note carries the design
detail. The owner ordered the viewer after the Map component.

Terms: glTF is the Khronos transmission format for 3D scenes, `.glb` its single-file binary container;
PBR is physically based rendering; MSAA is multisample anti-aliasing; the RHI is the render hardware
interface ([gpu/rhi.md](gpu/rhi.md)); a golden is a deterministic reference image
([ADR-009](../../decisions/ADR-009-deterministic-headless-golden-tests.md)).

## 1. Scope

In V1 of the viewer:

- glTF 2.0 files (`.gltf` with embedded or bundled buffers, and `.glb`), **static** triangle meshes: the
  node hierarchy is flattened to world transforms at load, once.
- PBR-lite metallic-roughness materials: base color, metallic, roughness, normal, occlusion and emissive
  textures and factors, alpha mode `OPAQUE`, `MASK` and `BLEND`, double-sided.
- One orbit camera (yaw, pitch, distance, pan) with pointer, wheel, touch and keyboard control, framed
  automatically on the model's bounding sphere.
- A fixed lighting rig of the viewer's own (one directional key light, one hemisphere fill); no image-based
  lighting, shadows or reflections in V1.
- Picking: the pointer ray against the model's node bounds, then triangles, reporting the node and mesh name.

Out of V1, each with the reason it can wait: animation, skinning and morph targets (the model is shown in its
bind pose; data is parsed and ignored with a diagnostic), cameras and lights stored in the file (the viewer owns
the camera and the rig), image-based lighting, shadows, Draco, meshopt and KTX2 compression, sparse accessors
beyond zero-fill, multiple scenes (the default scene is shown), and VR. None of them changes the RHI additions
of section 4, so they can land later without another RHI bump except IBL (cube maps) and shadows (depth
sampling).

### 1.1 glTF extensions

| Extension | V1 | Notes |
|---|---|---|
| `KHR_materials_unlit` | supported | flat base color, no lighting |
| `KHR_materials_emissive_strength` | supported | scales emissive past 1 |
| `KHR_texture_transform` | supported | offset, rotation, scale folded into the material record |
| `KHR_mesh_quantization` | supported | normalized integer positions, normals and UVs are decoded at load to the vertex format below |
| `KHR_lights_punctual` | parsed, ignored | the viewer's rig is used; a diagnostic says so |
| `KHR_materials_ior`, `_specular`, `_clearcoat`, `_sheen`, `_transmission`, `_volume` | ignored | base material renders; diagnostic names the extension |
| `KHR_draco_mesh_compression`, `EXT_meshopt_compression`, `KHR_texture_basisu` | **rejected** if in `extensionsRequired` | load fails with `UnsupportedExtension`; if only in `extensionsUsed` with a fallback, the fallback is used |
| any other `extensionsRequired` entry | rejected | never guess at a required extension |

The table is data in the loader (one array), so adding an extension is one row plus its mapping.

## 2. Loader choice and license analysis

Three candidates, all MIT. Licenses and sizes below are from each project's published repository and
must be re-checked against the exact tag when the dependency is vendored (that slice pins the commit and
records the SHA-256, per the pin rule in [dependencies.md](../specs/dependencies.md)).

| | cgltf | tinygltf | fastgltf |
|---|---|---|---|
| License | MIT | MIT | MIT |
| Language | C99, one header | C++11, headers | C++17 or newer |
| Own dependencies | none (a bundled tiny JSON tokenizer) | nlohmann json, stb_image as bundled copies (MIT, public domain) | simdjson (Apache-2.0) |
| Allocation | user-supplied allocator callbacks; no exceptions, no RTTI | allocates freely, optional exceptions off | allocates, uses its own result types |
| Fit with the rules | allocator hook lets the load run inside a bounded arena; exceptions never cross a boundary | JSON tree plus image decoding built in duplicates the repository's stb_image path | fastest, but a second third-party dependency and a larger header surface |
| Extension coverage | the ratified KHR set above is parsed into structs | similar, with raw JSON for unknown | similar, selected by bit flags |

**Choice: cgltf, vendored under `third_party/cgltf`** as a single header with a one-file implementation
translation unit, the way `stb_image` is. Reasons: no transitive dependency to pin and notice, the allocator
callbacks let Tessera cap and account the load (section 9), and it only parses: images are decoded by the
repository's own `stb_image` path and buffers are read through the asset bundle, so no second decoder or file
reader enters the tree. Everything cgltf returns is untrusted: Tessera's `gltf_validate` layer (section 11,
slice 1) re-checks every accessor range, index, node cycle and count against the limits of section 9 before any
GPU object is created, because a parser that follows the spec still has to be fed hostile files.

Rejected: **tinygltf**, because it brings a JSON tree library and its own image loading and allocates
without a hook; **fastgltf**, because simdjson is a second dependency and its speed does not matter at the
file sizes a UI viewer loads (the load is a background task and the budget is the GPU upload, not parsing).
Both stay listed in [dependencies.md](../specs/dependencies.md) as candidate alternatives so a later spike can
revisit the choice with numbers. Any vendoring also adds the `THIRD_PARTY_NOTICES.md` entry with the
copyright line copied from the tagged header.

## 3. Architecture

```text
asset bytes --(background task)--> cgltf parse --> gltf_validate --> Model (CPU, flattened)
                                                                         |
                          (UI thread, budgeted slices) upload: vertex/index/storage buffers, texture array
                                                                         |
Viewer3DSurface --records--> 3D pass into RenderTarget (color + depth, MSAA 4x, resolved)
                                                                         |
      2D scene: node paint slot draws one quad sampling that target (bind_sampled_target)
```

- **Model** (`include/tessera/ui/viewer3d/model.hpp`, CPU only): a flat list of draw items (mesh range,
  world matrix, material index), a material table, decoded images, and the bounding box and sphere. It has no
  GPU or glTF type in its header (public UI headers hold no third-party types).
- **Vertex format** (32 bytes, one layout for every mesh): position `Float3`, normal `Float3`, UV0
  `Float2`. Tangents are derived per fragment from screen-space derivatives, so a normal-mapped model costs no
  extra 16 bytes per vertex. Vertex color is multiplied into the base color at load when present (it is rare in
  UI models), keeping one layout and one pipeline. Indices are `UInt32`, or `UInt16` when the mesh fits.
- **Pipelines** (three, all of the same vertex layout): opaque and mask (depth write on), blend (depth test on,
  write off, drawn after opaque, sorted back to front per draw item by view-space distance of the item
  center), and unlit. Cull mode comes from the material's `doubleSided`. A material's data lives in one
  read-only **storage buffer** (the RHI 1.12 seam), indexed by a push constant; its textures live in one
  **texture array** (the RHI 1.7 seam), so a draw changes only push constants, never descriptors. Frame data
  (view-projection, camera position, light rig) is the first record of the same storage buffer. This is why the
  RHI extension below adds no new uniform-buffer binding.
- **Surface and host** follow the chart pattern ([chart_surface_host.hpp](../../include/tessera/ui/chart/chart_surface_host.hpp),
  [native-render-surfaces.md](native-render-surfaces.md)): `Viewer3DSurface` owns the target, the uploaded
  model and the camera, and is not a scene node; `Viewer3DHost` is the frame-loop object that the app (or the
  generated component) registers surfaces with. `tick(dt)` runs before `FramePipeline::finish_frame`, re-records
  a surface's 3D pass only when it is dirty (camera moved, model replaced, resize, autorotate) and marks that
  node paint and render dirty so damage covers the box; the node's paint hook (in-pass route) draws the quad.
  A clean surface records nothing: a static viewer idles with zero presents.
- **Ordering.** RHI render passes do not nest, so every dirty viewer's 3D pass is recorded and submitted on
  the frame's command list **before** the window pass starts; the window pass then samples the resolved
  target like any offscreen layer ([gpu/offscreen-layers.md](gpu/offscreen-layers.md)). The target is
  sized to the node's box times the display scale, capped by `maxPixelSize` (default 2048 on the long side,
  so a 4K node renders at reduced resolution rather than spending 64 MiB), and is recreated on resize with the
  retire-after-frames-in-flight rule the offscreen pool already follows.
- **Compositing and alpha.** The default viewer background is opaque (the clear color comes from the node's
  computed background), where blending is exact. `background="transparent"` clears to zero alpha and the
  quad blends with `BlendMode::Alpha`; edge pixels of the resolved MSAA image carry straight-alpha color, so
  a faint dark fringe is possible against light backgrounds. A premultiplied composite is a possible later
  `BlendMode`; it is not needed for the opaque default and is listed in the follow-ups.
- **Device loss.** Per the D7 recovery contract, GPU resources are recreated after `recover()`. The CPU
  `Model` is not kept after upload (it would double the memory); the surface keeps the **source bytes** (the
  `.glb`, already compressed-ish and usually smaller than the decoded model), and recovery re-runs the load
  task. The camera state survives.
- **Threading.** Parsing, validation and image decode run as an async task on the existing executor
  (`src/runtime/async.cpp`) with a cancellation token, never on the UI thread, and never throw across the
  boundary: the result is `std::expected<Model, ViewerError>`. Upload happens on the UI thread in slices
  (one buffer or texture group per frame, bounded by a byte budget per frame) so a large model does not stall
  a frame.

## 4. RHI extension: version 1.27 (additive)

Per [ADR-049](../../decisions/ADR-049-backend-extensibility.md) the bump is minor: only enumerators and
fields are appended with defaults, and every new virtual defaults to throwing or false, so no existing backend
or caller changes. The `version.hpp` history entry (written when the slice lands) names this note and ADR-099.
What the RHI already has and the viewer reuses unchanged: vertex buffers with layouts (`BufferUsage::Vertex`,
`VertexBufferLayout`, `VertexFormat` with `Float`..`Float4`, `UByte4Norm`), `BufferUsage::Index` (declared, not
yet bindable), push constants, storage buffers (1.12), texture arrays (1.7), mip chains (1.6), 4x MSAA render
targets with internal resolve, `bind_sampled_target` (1.3), and per-category memory accounting (1.14).
Missing, and therefore added:

### 4.1 Types

```cpp
// types.hpp, every enum with a std::uint8_t base (issue #734), appended last.
enum class TextureFormat : std::uint8_t { /* existing */, Depth32Float };
enum class IndexType : std::uint8_t { UInt16, UInt32 };
enum class CompareOp : std::uint8_t { Less, LessEqual, Greater, GreaterEqual, Always };
enum class CullMode : std::uint8_t { None, Back, Front };
enum class FrontFace : std::uint8_t { CounterClockwise, Clockwise };
enum class PrimitiveTopology : std::uint8_t { TriangleList, LineList };
enum class MemoryCategory : std::uint8_t { /* existing */, Model3D };

struct DepthState {            // PipelineDesc::depth
    bool test = false;         // false keeps every existing pipeline byte-identical
    bool write = false;
    CompareOp compare = CompareOp::Less;
};

struct Draw3dCapabilities {    // Device::draw3d_capabilities()
    bool depth_attachment = false;     // RenderTargetDesc::depth_attachment works
    bool indexed_draw = false;         // bind_index_buffer / draw_indexed work
    bool depth_with_msaa4 = false;     // depth_attachment with sample_count 4
    bool uint32_indices = false;       // IndexType::UInt32 (always true on Vulkan, WebGPU, Metal)
};
```

New fields, all defaulted so aggregates keep compiling:
`RenderTargetDesc::depth_attachment = false` and `depth_clear = 1.0F`;
`PipelineDesc::depth`, `cull = CullMode::None`, `front_face = FrontFace::CounterClockwise`,
`topology = PrimitiveTopology::TriangleList`; `RenderTarget::has_depth()` (default false).
Depth is created and owned with the target (never a separately bound texture in V1), is not sampled and is
`StoreOp::DontCare` (so a tiler never writes it back); sampling depth is the shadow-map follow-up.

### 4.2 Commands and capability

```cpp
virtual void bind_index_buffer(const Buffer&, IndexType) { throw std::runtime_error(...); }
virtual void draw_indexed(std::uint32_t index_count, std::uint32_t first_index = 0,
                          std::int32_t vertex_offset = 0) { throw std::runtime_error(...); }
[[nodiscard]] virtual Draw3dCapabilities draw3d_capabilities() const { return {}; }
```

The capability is the only authority; a caller never infers 3D support from the backend name (the rule of
`ComputeCapabilities`). A device answering all-false keeps every 2D path and the viewer shows a labelled
placeholder (section 8) instead of failing.

### 4.3 Contract and null-backend semantics

Every rule below is a precondition a backend rejects with `std::invalid_argument` (before it looks at device
support, like `valid_texture_levels`), so a bug fails the same way on every backend:

1. `RenderTargetDesc::depth_attachment` requires `draw3d_capabilities().depth_attachment`; with
   `sample_count == 4` it also requires `depth_with_msaa4`.
2. A pipeline with `depth.test` or `depth.write` can only be drawn into a pass whose target has depth; the
   pass's sample count must match the pipeline's (the existing 1/4 rule), and a pipeline without depth may
   draw into a target with depth (it neither tests nor writes).
3. `bind_index_buffer` needs a `BufferUsage::Index` buffer whose size is a multiple of the index size;
   `draw_indexed` needs a bound index buffer and `first_index + index_count` within it. A vertex buffer must
   be bound, and `vertex_offset` must not address below vertex 0.
4. `UInt32` indices need `uint32_indices`. `LineList` needs an even count in `draw`/`draw_indexed`.
5. The pass clear: `LoadOp::Clear` clears depth to `depth_clear` (0 to 1, else invalid); `Load` is not valid
   for depth in V1 (depth is transient).

**Null backend.** It already records commands deterministically. It additionally records `DrawIndexed`,
`BindIndexBuffer`, the depth state of each bound pipeline and `has_depth` of each pass, enforces rules 1 to 5,
reports `Draw3dCapabilities{true, true, true, true}` (opt-in through a `create_null_3d_device` factory,
like `create_null_compute_device`, so existing null-device tests are unchanged), and produces **no
pixels**: depth ordering is proven by the lavapipe goldens (section 6), not by the null backend. Command tests
assert the recorded stream (one pass with depth, N indexed draws, order of opaque before blend) and the
rejections.

### 4.4 Backend mapping

| RHI | Vulkan | WebGPU | Metal and D3D12 (later) |
|---|---|---|---|
| `Depth32Float` | `VK_FORMAT_D32_SFLOAT`, depth-stencil attachment allocated through VMA with the target, MSAA samples equal to the color's; barrier into attachment layout at pass begin | `depth32float` texture, `GPURenderPassDepthStencilAttachment` with `depthLoadOp: 'clear'`, `depthStoreOp: 'discard'` | `MTLPixelFormatDepth32Float`, memoryless on tiler GPUs; `DXGI_FORMAT_D32_FLOAT` |
| `DepthState` | `VkPipelineDepthStencilStateCreateInfo` | `GPUDepthStencilState` (`depthWriteEnabled`, `depthCompare`) | `MTLDepthStencilDescriptor`, `D3D12_DEPTH_STENCIL_DESC` |
| `CullMode`, `FrontFace` | `VkPipelineRasterizationStateCreateInfo`; the viewer flips Y in its projection (`y_down`, section 5), so the front-face winding is declared in the framebuffer's Y-down sense and the backend does not invert it | `primitive.cullMode`, `frontFace` (WebGPU framebuffer is Y-down already) | equivalent |
| `bind_index_buffer`, `draw_indexed` | `vkCmdBindIndexBuffer`, `vkCmdDrawIndexed` | `setIndexBuffer`, `drawIndexed` | equivalent |
| MSAA 4x + depth | multisampled color and depth; only color resolves (as today) | `sampleCount: 4` on both textures, `resolveTarget` on color | equivalent |
| shaders | GLSL to SPIR-V through `glslc` | WGSL resolved from the registry by `shader_id` (`viewer3d_pbr`, `viewer3d_unlit`), generated from SPIR-V by naga with the existing CI validation | later |

The Vulkan work reuses the clip-space convention batched2d already documents; the first lavapipe golden
(section 6) is the check that a cube is not mirrored and its front faces are culled correctly. WebGPU lands
after Vulkan (slice 7) because the Wasm size budget ([ADR-049](../../decisions/ADR-049-backend-extensibility.md),
`tests/golden/perf/preview_budget.json`) must be re-measured with cgltf and the shaders included; the loader
is a build option so the designer preview can omit it until the budget is settled.

## 5. Camera, math and picking

Implemented in slice 0: [`include/tessera/ui/viewer3d/camera.hpp`](../../include/tessera/ui/viewer3d/camera.hpp),
header-only, float, no GPU or scene dependency.

- Right-handed world, +Y up, camera looks down its -Z, column-major `Mat4`, depth range 0 to 1.
  `perspective` is NDC-Y-up; `y_down()` applies the one flip that matches the 2D scene's Y-down framebuffer,
  so projection and picking each have exactly one place that knows the convention.
- `OrbitCamera`: `orbit` (pitch clamped just under the poles so `look_at` never degenerates, yaw wrapped),
  multiplicative `zoom` with min and max distance, `pan` scaled so the point under the pointer follows it at the
  target's depth, `frame_sphere` (fit the bounding sphere to the vertical field of view and derive the clip
  planes so depth precision follows the model's size), and `pick_ray` (pixel to world ray).
- Picking helpers `intersect_aabb` (slab) and `intersect_triangle` (Moller-Trumbore, both faces). The viewer
  picks against per-item bounding boxes first and then triangles of the hit items on the CPU, on pointer-up
  only (a hover pick is rate-limited to once per frame and off by default), so it never needs a GPU readback or
  an ID buffer in V1. Triangle data is not retained after upload by default; `pick="triangles"` keeps a
  position-only copy (12 bytes per vertex plus indices) and the default is item bounds only.
- Input mapping: primary drag orbits, secondary or Shift-drag pans, wheel and pinch zoom, double-click or Home
  reframes. Touch: one finger orbits, two fingers pan and pinch. The gesture recognizers of
  [`gesture_recognizers.hpp`](../../include/tessera/ui/gesture_recognizers.hpp) supply pinch and pan so the
  viewer adds no recognizer of its own.

## 6. Golden strategy

Pixel goldens come from lavapipe only ([ADR-009](../../decisions/ADR-009-deterministic-headless-golden-tests.md)),
in `tests/gpu/` with images under `tests/golden/gpu/`. No golden depends on a downloaded model: scenes are built
in code (a procedural cube and UV sphere) or from tiny hand-written `.gltf` fixtures embedded as base64 in the
test (under 4 KiB each), so the test tree carries no third-party asset and no asset license.

| Golden | Proves |
|---|---|
| per-face-colored cube, fixed camera | handedness, winding, back-face culling, Y flip (a mirrored or inside-out cube is visibly wrong) |
| two intersecting quads, drawn far-then-near and near-then-far | depth test and write give an order-independent image |
| cube with and without MSAA 4x | edge resolve; the 4x image differs only on edge pixels |
| sphere lit by the fixed rig, base color and roughness ramp | PBR-lite shading numbers |
| fixture with a normal map, a `KHR_texture_transform` and an emissive factor | texture array indexing and material table |
| `BLEND` quad over opaque cube | sorted blend after opaque |
| viewer node inside a 2D page with a rounded clip and a sibling overlapping it | composition, clipping and paint order |

Tolerance: the lavapipe pin is fixed, so images are compared exactly except shading goldens, which allow one
8-bit step per channel (float transcendentals can differ in the last ulp across Mesa builds) and a reviewed
`--update` path as for the existing goldens. Unit tests (null backend, no GPU) cover the loader against
corrupt inputs (truncated buffer, out-of-range accessor, index past the vertex count, a node cycle, a
declared size over the limit, `extensionsRequired` unsupported) and the recorded command streams. Camera
tests are exact pure math and already run on every lane.

## 7. TSX surface

```tsx
<Viewer3D
  src="models/chair.glb"            // asset path through the asset bundle, as Image (ADR-092); bytes also accepted from C++
  alt="Oak chair, three-quarter view"  // required: a missing alt is a compile diagnostic
  camera={{ yaw: 0.6, pitch: 0.25 }}  // initial orbit; absent means frame the model
  controls="orbit"                  // "orbit" | "none"; "none" shows a static view
  autoRotate={false}                // seconds per turn when a number; ignored under reduced motion
  background="theme"                // "theme" (computed background) | "transparent" | a color
  pick="bounds"                     // "bounds" | "triangles" | "none"
  onLoad={bind::on_model_loaded}
  onError={bind::on_model_failed}   // payload: ViewerError code and message
  onPick={bind::on_model_pick}      // payload: node name, mesh name, world point
  className="viewer"
/>
```

- It is a library component under `packages/tessera-ui` lowering to a native surface node (the
  [`NativeSurface`](native-render-surfaces.md) path) with a `Viewer3DSurface` attached; the component's
  CSS box, sizing, clipping and overlays are ordinary. The developer class (ADR-040) can reach the surface to
  set the camera or replace the model from C++; TSX never draws.
- `src` that is a static string is resolved at compile time, so a missing file in the bundle is a build error
  and the asset is embedded with the existing bundle generator; a dynamic `src` loads through the networking
  module and `useResource`, with the same limits. Both end in the one async load task.
- The normative component spec (`docs/specs/components/viewer3d.md`) is written with slice 6, when the props
  freeze; this note is the source until then.

## 8. Accessibility and reduced capability

- Role `img` with `aria-roledescription="3D model"` and the `alt` text as the name. The surface node is
  focusable only when `controls="orbit"`.
- Keyboard: arrow keys orbit (5 degrees, Shift for 15), `+` and `-` zoom, Shift with arrows pans,
  Home resets. Every pointer operation has this keyboard equivalent. A live region announces "reset view" and
  load success or failure.
- Optional `parts`: a bounded (at most 64) list of the model's named nodes exposed as a `list` of `listitem`s
  with the node name, so a screen reader can enumerate what the picture contains; a pick selects the entry.
- Reduced motion ([animation-runtime/](animation-runtime/README.md) reduced-motion clamping): no inertia on
  release, `autoRotate` ignored, reframing jumps instead of easing.
- High contrast and forced colors do not recolor the 3D image; the focus ring is the node's normal outline.
- Fallback: a device with all-false `draw3d_capabilities()`, a failed load or a budget refusal renders a
  styled placeholder box carrying the `alt` text and fires `onError` once. The app never crashes for lack of 3D.

## 9. Limits, budgets and perf

Hostile-file limits (configurable down, hard-capped up), enforced by `gltf_validate` before allocation:

| Limit | Default | Hard cap |
|---|---|---|
| file size | 32 MiB | 256 MiB |
| nodes, meshes, primitives | 10,000, 2,000, 20,000 | 100,000 each |
| triangles | 1,000,000 | 4,000,000 |
| textures, size per side | 16, 2048 | 64, 4096 (larger is downscaled at load by halving, never rejected) |
| decoded image bytes (all) | 96 MiB | 512 MiB |
| node depth | 64 | 256 (a cycle is an error) |

Budgets for the default configuration, to be confirmed by the slice 4 measurements (the figures are design
targets, not measurements):

| Item | Budget |
|---|---|
| GPU memory per viewer (model + target), `MemoryCategory::Model3D` | 128 MiB default, over-budget load fails with `BudgetExceeded` |
| vertex data | 32 B per vertex; 1M indexed triangles about 0.5M vertices = 16 MiB plus 6 MiB of indices |
| target | node box x scale, long side at most 2048: 2048 x 1152 RGBA8 is 9 MiB, 4x MSAA multiplies color and depth by 4 (about 54 MiB with depth), so MSAA is on by default for nodes up to 1024 on the long side and off above that unless asked |
| render time | 1M triangles in 8 ms on an integrated GPU at 1280 x 720 (half the 16.7 ms frame, leaving the 2D scene its share) |
| idle | zero submits and zero presents when nothing changed (a counter in `perf_counters` and a test with the `ManualClock`) |
| steady-state allocation | none per frame (sorted blend list and push-constant staging are preallocated); load allocates, counted by the allocation-budget gate |
| CPU after upload | none retained except source bytes (and optional position copy for `pick="triangles"`) |
| frame cost on the UI thread | upload slices at most 4 MiB per frame; parse, validate and decode on the executor |

Cache and memory frugality follows the repository rule of judging lines touched and bytes per node: the
viewer adds one node plus one surface object (heap, not per-node inline), and a page of 20 viewers with
the memory budget above is a 2.5 GiB worst case, so the host refuses to keep more than a configurable number
(default 4) of targets alive at once: viewers scrolled out of view release their target and model (keeping
only source bytes) through the ADR-087 dormancy path and reload on return.

## 10. Risks and open questions

- **Depth in the WebGPU Wasm preview** is the least certain backend mapping and the one with a size cost; the
  slice order keeps it last.
- **MSAA fringe in transparent mode** (section 3). Acceptable, documented, with a premultiplied composite as
  the fix if the owner wants transparent viewers by default.
- **Loader memory hooks.** cgltf's allocator callbacks make a cap possible, but the JSON tokens it builds are
  proportional to the file; the 32 MiB default file cap bounds that. Confirm during slice 1.
- **Per-draw cost for many small items.** A flattened model with thousands of draw items costs a push-constant
  update and a draw each; a merge-by-material pass at load (one buffer per material) is the first optimization
  if profiling needs it, and does not change the RHI.
- **Asset licensing for samples.** Sample and gallery models must be authored in-repo or carry a license that
  allows redistribution; none are vendored by this proposal, and the Khronos sample models are not copied
  because their licenses differ per model.

## 11. Phased plan

Each slice is behavior plus tests plus docs and lands green on its own.

| Slice | Content | Tests |
|---|---|---|
| 0 | **Done.** Orbit camera, matrices, picking ray, ray/box and ray/triangle (`camera.hpp`) | `viewer3d_camera` (pure math, exact) |
| 1 | **Done.** Vendor cgltf (`dependencies.md` row to V1 optional, `THIRD_PARTY_NOTICES.md` entry, pin and hash), `Model` and `gltf_validate`, extension table, limits, flatten, bounds | loader unit tests: valid fixtures, every corrupt-input case of section 6, limits, extension handling |
| 2 | **Done.** RHI 1.28 (1.27 was taken by the mix-blend composite on main): types, commands, capability, null-backend recording and validation, `version.hpp` entry, public-API baseline update | null-backend command-stream and rejection tests; `check_public_api` |
| 3 | **Done.** Vulkan: depth target, depth/cull state, indexed draw, MSAA depth (depth charged under `RenderTarget`; `Model3D` is for slice 4's model buffers) | lavapipe goldens: cube, depth order, MSAA |
| 4 | **Done.** Renderer: shaders (GLSL), pipelines, upload, material storage buffer and texture array, blend ordering | structural `viewer3d_renderer`; `viewer3d_vulkan`; PBR/texture/blend lavapipe goldens |
| 5 | `Viewer3DSurface`, `Viewer3DHost`, in-pass paint hook, input mapping, pick, a11y, loss recovery, dormancy release | composition golden, input tests with `ManualClock`, recovery test, a11y snapshot |
| 6 | TSX `<Viewer3D>`: library component, compile diagnostics (`alt`, `src`), spec `docs/specs/components/viewer3d.md`, gallery page | codegen tests like `library_menu_select`, gallery golden |
| 7 | WebGPU mapping, WGSL registry entries, Wasm budget re-measure | WGSL validation gate, preview budget |
| later | animation and skinning, IBL (cube maps), shadows (depth sampling), premultiplied composite, Draco/meshopt/KTX2, Metal and D3D12 | one ADR addendum each |

Slices 1 and 2 are independent and can proceed in parallel; 3 needs 2; 4 needs 1 and 3.

## 12. Files (planned)

`include/tessera/ui/viewer3d/{camera,model,gltf_loader,viewer_renderer,viewer_surface,viewer_host}.hpp`,
`src/ui/viewer3d/`, `third_party/cgltf/`, shader sources beside the batched2d shaders, `tests/unit/viewer3d_*_tests.cpp`,
`tests/gpu/viewer3d_*`. Slice 4's Vulkan descriptors are backend-owned
(`include/tessera/rendering/vulkan/viewer3d_pipeline.hpp`, `src/rendering/backend/vulkan/src/viewer3d_pipeline.cpp`);
the portable recorder never includes a backend header. Each file respects the 300 line soft and 500 line hard
limit; the loader splits into parse, validate, flatten and material mapping.

## 13. Slice 0 as built

`camera.hpp` (about 280 lines, header-only, namespace `tessera::ui::viewer3d`) and
`tests/unit/viewer3d_camera_tests.cpp`, registered as the `viewer3d_camera` ctest. The tests check matrix
identities, that the near plane maps to depth 0 and the far plane to 1, NDC Y up and the `y_down` flip, orbit
direction and pole clamping, zoom limits, pan direction and scale, framing and clip planes (including a zero
radius), and that a world point projected to a pixel is recovered by `pick_ray`. They ran green with GCC and
Clang with `-Wall -Wextra -Werror`. No RHI header is touched.

## 14. Slice 1 as built

The vendored cgltf loader (v1.15, commit `360db1a95480fe102ae9c69b27c5d101167ff5ba`, SHA-256
`e378a21c084bf1f288bb799de827bb26906efb024255f1ecf1705ea13f11c6ec`) parses `.glb` and `.gltf` (embedded
base64 buffers and bufferView images) from bytes behind a bounded counting allocator;
`gltf_validate` re-checks every accessor/bufferView range, index bound, node cycle and depth, and
section 9 count before flattening (`load_model_from_bytes` in `gltf_loader.hpp`, synchronous: the
background-task wrapper arrives with the surface in slice 5). The hierarchy flattens once to world
transforms (TRS and matrix nodes, bind pose only), vertex color folds into the base color factor,
normalized integers decode to floats, and the supported extensions of section 1.1 fold into the
material record while ignored ones earn a diagnostic. Indices are stored as `UInt32` in this slice;
the `UInt16` upload choice is slice 4's. Tests are `viewer3d_loader` (in-code fixtures, every
section 6 corrupt case, limit boundaries, deterministic fuzz-lite). No RHI, renderer or surface
code landed here.

## 15. Slice 2 as built

RHI **1.28**, not the 1.27 this note reserved: the `mix-blend-mode` composite took 1.27 on main
first, so the draw-3D bump lands as the next minor. Landed: `TextureFormat::Depth32Float` (appended;
a backend without 3D refuses it at creation), `IndexType`, `CompareOp`, `CullMode`, `FrontFace`,
`PrimitiveTopology`, `DepthState`, the appended `PipelineDesc` fields (`depth`, `cull`, `front_face`,
`topology` - defaults are the pre-1.28 state), `RenderTargetDesc::depth_attachment`/`depth_clear`,
`RenderTarget::has_depth()`, `MemoryCategory::Model3D` (after `Other`; count 12), the defaulted
`CommandList::bind_index_buffer`/`draw_indexed` (throwing) and `Device::draw3d_capabilities()`
(all-false default), plus the `draw3d.hpp` predicates. The null backend records and validates
through the opt-in `create_null_3d_device` (the `create_null_compute_device` precedent); the default
null device refuses every 3D request, and Vulkan/WebGPU/Metal/D3D12 refuse depth targets and depth
pipelines at creation - no real 3D pass lands here (Vulkan landed in slice 3; WebGPU/Metal/D3D12
still refuse). One deviation from section 4.3 as
written: `LoadOp::Load` is rejected for a depth pass but `DontCare` is accepted (it clears nothing
and reads nothing; the null backend records it like `Clear`). Tests are `draw3d_null` (capability
pins, the recorded MSAA-4 depth sequence, one rejection per rule) and the `rhi_null` version pin.

## 16. Slice 3 as built

**Vulkan only**, per the section 4.4 mapping; the other backends keep the slice-2 refusals
(WebGPU/Metal/D3D12 land in later slices). The Vulkan backend already used dynamic rendering, so
the pass structure needed no renderpass objects: a depth pipeline declares
`VkPipelineRenderingCreateInfo::depthAttachmentFormat = D32_SFLOAT` (a pipeline without depth
keeps the exact pre-1.28 rendering info), and `begin_render_pass` binds the target's owned depth
image as a `VkRenderingAttachmentInfo` with `LOAD_OP_CLEAR` (to `depth_clear`) or
`LOAD_OP_DONT_CARE`, `STORE_OP_DONT_CARE` (depth is never read back in V1 - the same discard the
WebGPU mapping specifies). At 4x only color resolves, as before; the depth image is allocated at
the color's sample count.

**Capability, probed once at device creation** (like the compute limits, re-probed on recovery,
never inferred from the backend name): `depth_attachment` needs `DEPTH_STENCIL_ATTACHMENT` on
`VK_FORMAT_D32_SFLOAT` plus a 1-sample depth image format; `indexed_draw` and `uint32_indices`
are core Vulkan 1.3 given a depth-capable device; `depth_with_msaa4` additionally needs a
4-sample D32 image and a 4-sample `R8G8B8A8Unorm` color image (the joint support the viewer
pairs). No `SAMPLED` usage is claimed for depth (sampling is the shadow-map follow-up), so the
probe never asks for it. On lavapipe all four are true (pinned by `draw3d_vulkan`).

**Memory accounting.** The row in section 11 named `Model3D`; that category is for slice 4's
model buffers (vertex/index/material uploads), so the depth image is charged like every other
target image - extent x 4 bytes x samples under `MemoryCategory::RenderTarget` and `image_bytes`,
released with the target on all paths. No budget pin moved (the probe's resource set is unchanged).

**Validation** mirrors the null backend exactly (section 4.3): capability refusals are
`std::runtime_error`, malformed requests `std::invalid_argument` before device support - bad
`depth_clear`, `Depth32Float` as a color format or as a texture, `LoadOp::Load` on a depth pass,
a depth pipeline into a depthless pass (enforced in `draw_indexed` and in `draw`), index bounds,
usage and size-multiple, the `LineList` even count, and the `vertex_offset` floor (the smallest
index is read from the host-mapped index buffer at bind). Creation failures release exactly what
exists (the existing `release_all` pattern, extended to the depth view/image/allocation).

**Deferred**: scene sampling of depth (shadow maps), the PBR renderer and model uploads
(slice 4), and the other backends. Tests: `draw3d_vulkan` (capability derivation, refusal matrix,
accounting), `draw3d_golden` (cube/depth-order/MSAA lavapipe goldens in `tests/golden/gpu/draw3d/`,
bit-exact), plus the slice-2 `draw3d_null` unchanged.

## 17. Slice 4 as built

**Renderer seam** (`include/tessera/ui/viewer3d/viewer_renderer.hpp`,
`src/ui/viewer3d/viewer_upload.cpp`, `viewer_draw.cpp`): `ViewerRenderer::upload` stages one
`Model` into a vertex buffer, an index buffer, a material storage buffer and one texture per
decoded image plus a trailing 1x1 white fallback, all charged to `MemoryCategory::Model3D`.
Validation is before any allocation: empty model, a draw with an empty range, a range or an
index value outside the shared arrays, the 64-material and 4-image caps, then the device
capability (`depth_attachment`, `indexed_draw`, and `uint32_indices` only when a value does not
fit `UInt16`; values are tested, not counts). The staged vertex is the 32-byte slice-1 `Vertex`
plus a per-vertex `UInt` material index, so the stride is 36 bytes and the two matrices stay the
only 128-byte push constant; indices are rebased to the contiguous staged vertex block and each
draw's `vertex_offset` is therefore 0. `viewer_program_desc` returns the portable program
descriptor (layout, `shader_id`, sets, depth/cull/topology) with no shader words. Vulkan consumes
its own descriptors from `viewer3d_unlit_pipeline_desc` / `viewer3d_pbr_pipeline_desc`, so the
recorder entry is `draw_into` taking caller-supplied pipelines; a convenience that created
pipelines from the portable descriptor was dropped because Vulkan cannot resolve `shader_id`
(it needs the embedded SPIR-V beside the backend descriptor builders).

**Programs** (GLSL to SPIR-V through glslc, manifest entries `viewer3d_unlit` and
`viewer3d_pbr`): one 36-byte vertex layout, `sampler2D[32]` at set 0 (the existing texture-array
descriptor set, with the per-image fallback when `texture_array_capacity()` is 0) and a
`std430` record array at set 1 (record 0 is the reserved frame record, records 1..N are the
model's materials). The unlit program multiplies the base-color factor, its folded texture and
`KHR_texture_transform`; the PBR program is PBR-lite metallic-roughness (Schlick Fresnel,
Trowbridge-Reitz GGX, Smith visibility) under a fixed directional key plus ambient - no IBL,
transmission or shadows, and a fixed view direction (exact for the pinned goldens). Normal and
occlusion slots are carried but unread; metallic-roughness and emissive textures are uploaded and
carried in the record but the fragment stages in this slice read only the base-color slot.

**Ordering**: opaque and Mask batches record first in table order (depth test and write), then
BLEND batches (depth test, no write) sorted back-to-front by item-centre view-space distance into
renderer-owned scratch, so a steady-state frame allocates nothing. Culling is back-face with CCW
fronts, matching the Y-down projection. Mask materials carry `alpha_cutoff` in the record but do
not discard on it yet: a SPIR-V `discard` needs `shaderDemoteToHelperInvocation`, which the
Vulkan device does not enable (the same policy as the 2D shaders' AA paths); the mask discard is
deferred with that feature enablement.

**Tests**: `viewer3d_renderer` (no GPU: upload refusals including an out-of-range index value,
the UInt16/UInt32 choice, material-record bytes, and a recorded null stream with two indexed
draws and one storage bind each), `viewer3d_vulkan` (lavapipe capability pin, upload and byte
accounting, no validation messages), `viewer3d_golden` (lavapipe only; `sphere_pbr` with a
roughness ramp at one 8-bit step tolerance, `textured_quad` bit-exact, `blend_sorted` at one
8-bit step). Goldens live in `tests/golden/gpu/viewer3d/` and are regenerated only with
`--update-goldens` on a software device.

**Deferred**: `Viewer3DSurface`/`Viewer3DHost` and the in-pass paint hook (slice 5, so the
target sizing/`maxPixelSize`, MSAA-4 target variant and idle-dormancy rules above are not yet
exercised by a surface), the per-texture fallback path's structural test, device-loss re-upload,
normal/occlusion/metallic-roughness/emissive texture sampling, view-dependent specular, and the
other backends.
