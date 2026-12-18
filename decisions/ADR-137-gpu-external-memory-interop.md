# ADR-137: Vendor-neutral GPU external memory and semaphore interop in the RHI; vendor compute stays in developer services

- Status: Proposed
- Date: 2026-12-14
- Area: rendering
- Issues: none
- Evidence: Proposed pending owner review; nothing is implemented, the RHI extension contract is in the ADR and [compute-dataflow.md](../docs/design/compute-dataflow.md).
- Related: [ADR-102](ADR-102-compute-and-device-dataflow-services.md) (device/compute services;
  section 5 there is the sketch this ADR makes normative-ready),
  [ADR-049](ADR-049-backend-extensibility.md) (RHI versioning, conformance, tiers),
  [ADR-012](ADR-012-static-linking.md), [ADR-013](ADR-013-project-license-mit.md),
  [ADR-011](ADR-011-shader-authoring-and-cross-compilation.md) (no runtime shader compilation),
  [ADR-024](ADR-024-native-first-boundaries.md) (bridge rules),
  [ADR-082](ADR-082-add-on-packages-and-extension-api.md) (add-ons),
  [ADR-021](ADR-021-async-runtime.md) (never block the UI thread),
  [ADR-050](ADR-050/README.md) section 7 (raw handle interop is a per-backend extension, not a
  V1 core contract),
  [compute-dataflow.md](../docs/design/compute-dataflow.md) sections 4.5, 5.2, 5.3, 8 and 11.2,
  [heavy-workloads.md](../docs/design/heavy-workloads.md) (the map this ADR serves),
  [heavy-memory-v1.md](../docs/specs/heavy-memory-v1.md) (budgets for exported allocations),
  [rhi.md](../docs/design/gpu/rhi.md)
- Terms: **export** = the Vulkan backend allocates memory/image and hands an OS-level handle out;
  **import** = a consumer creates its own API object over that handle (or the RHI creates one over
  an external producer's handle). **External handle** = the opaque value struct of Decision 3.
  **External semaphore** = a GPU synchronization object whose signal/wait crosses the API boundary.
  **Epoch** = one device lifetime, from creation to loss; handles are valid only inside theirs.
- History: Proposed (owner review pending, 2026-12-14). Written to be reviewed alongside [ADR-102](ADR-102-compute-and-device-dataflow-services.md), Accepted 2026-12-14 after S1/S2 landed; this ADR builds on it and remains Proposed pending owner review. Nothing is implemented.

## Context

Large-resource applications (camera pipelines with GPU filters, inference stages, simulation
state) need a zero-copy handoff between Tessera's Vulkan device and a developer-chosen vendor
compute stage (CUDA, HIP/ROCm, D3D12/DirectML, SYCL, ONNX Runtime, a hand-written kernel). The
portable CPU path exists today: `Texture::write_region` (RHI 1.9) up to the UI thread, and
`copy_buffer_to_texture` (RHI 1.17) from a compute storage buffer. Its cost is arithmetic, not
opinion ([compute-dataflow section 5.2](../docs/design/compute-dataflow.md)): a 1080p RGBA frame
is 8.3 MB, so 30 fps of CPU upload is roughly 250 MB/s of copying on the UI thread. That fits a
preview; it is the wrong only-path for the applications this ADR exists for, and it spends the
UI thread's frame budget on bytes.

ADR-102 (proposed) already decided the shape in its Decision item 5 and in
[compute-dataflow section 5.3](../docs/design/compute-dataflow.md): zero-copy is a
capability-gated, vendor-neutral RHI extension; the core never names a vendor compute API. What
is missing, and what this ADR supplies, is the precise contract: which direction is built first,
what the public types look like (no vendor type in a public header), the synchronization and
negotiation rules, the license/build position, and the versioning and verification plan. Without
it, every service author would invent the seam privately and the framework could not test it.

Statements about third-party APIs below (Vulkan external-memory extensions, CUDA/HIP/D3D12
import entry points) follow the convention of
[compute-dataflow](../docs/design/compute-dataflow.md): each is marked **(unverified)** where a
wrong detail would change the design, and each must be checked against vendor documentation in
the slice that uses it.

## Decision

### 1. Direction: the core exports, the developer's library imports

1. The Vulkan backend allocates buffers/images with an external-memory handle type and **exports**
   the underlying OS handle; the developer's stage **imports** it into its own API (for CUDA,
   `cudaImportExternalMemory` over a `cudaExternalMemoryHandleDesc` **(unverified)**; HIP and
   D3D12 have the analogous calls **(unverified)**). Semaphores cross the same way:
   `cudaImportExternalSemaphore` **(unverified)** and equivalents.
2. The core therefore never names a vendor type, never includes a vendor header, and never links
   a vendor SDK. The only place a handle crosses into the RHI is this extension (ADR-050
   section 7 item 7), as a capability-gated per-backend extension, not a floor every backend must
   meet.
3. The reverse direction — an external producer (camera driver, another process) creates the
   memory and the **RHI imports** it (dmabuf, NT handle, `AHardwareBuffer`) — is real and needed
   for capture, but it is **later and optional**, and is not in the first slice. It is admitted
   when all of these hold: (a) an in-tree producer exists to negotiate with (the Windows/Linux
   device slices), (b) tiling/format-modifier negotiation and its counted-copy fallback are
   proven (Decision 5), and (c) device-loss re-import is tested (Decision 5). Until then capture
   preview uses the CPU upload path. This sequences export first because export has no
   OS-producer dependency and unblocks vendor compute stages, which is what large-resource
   applications need; it differs from the ordering in compute-dataflow slice S6, which names
   import first, and that ordering is an owner-confirm item (see Follow-up).

### 2. Platform matrix

| Platform | Export mechanism (core side) | Importer side (developer) | Status in first slice |
|---|---|---|---|
| Windows | `VK_KHR_external_memory_win32` (+ `VK_KHR_external_memory`): memory allocated for a DXGI shared (NT) handle **(unverified)** | CUDA/HIP import the NT handle; D3D12 imports as a shared heap **(unverified)** | **in** |
| Linux | `VK_KHR_external_memory_fd` / `VK_EXT_external_memory_dma_buf`: dma-buf fd **(unverified)** | CUDA, HIP/ROCm, OpenCL import the fd **(unverified)** | **in**, where the driver supports it |
| Android | `VK_ANDROID_external_memory_android_hardware_buffer`: `AHardwareBuffer` handle **(unverified)** | vendor stage on Android | post-V1 (mobile is post-V1 in this repo) |
| WebGPU / Wasm | none — WebGPU has no external-memory interop | — | reports unsupported, permanently for this ADR |
| Metal / D3D12 native backends | the backend's own shared-resource mechanism | same vendor stages | capability answers false until a backend implements it (ADR-049 tiers) |

Synchronization follows the same split: Windows uses a keyed mutex or an external semaphore
(`VK_KHR_external_semaphore_win32` **(unverified)**); Linux uses a sync_file timeline fence
(`VK_KHR_external_semaphore_fd` **(unverified)**). The RHI surface (Decision 3) exposes one
vendor-neutral shape; each backend maps it to its row of this table or answers false.

### 3. RHI surface: capability-gated, opaque handles, defaulted virtuals

A minor RHI version under [ADR-049](ADR-049-backend-extensibility.md) section 2 item 4 (additive,
defaulted): the next minor after the current 1.27. Every new virtual defaults to the honest
answer — capabilities all-false/zero, operations throwing `std::runtime_error` naming the missing
capability — exactly the compute pattern in `device.hpp` (RHI 1.16/1.18:
`supports_compute()`/`compute_capabilities()`/`create_compute_pipeline`, and the `CommandList`
compute calls). A backend written before this version keeps compiling and keeps its CPU path.

```cpp
// Proposal, namespace tessera::rendering::rhi. Sketch of shape, not final names.
// No vendor type appears: the handle is integers plus a kind tag.

enum class ExternalHandleKind : std::uint8_t { None, Win32Nt, Fd, DmaBufFd, AHardwareBuffer };

struct ExternalHandleDesc {          // borrowed view used for import
    ExternalHandleKind kind = ExternalHandleKind::None;
    std::uint64_t opaque = 0;        // NT handle value or fd number, per kind
    std::uint64_t modifier = 0;      // DRM format modifier (Linux), 0 = linear/undefined
    std::uint32_t plane_count = 0;
    std::uint64_t size_bytes = 0;
};

struct ExternalMemoryCapabilities {  // the only authority; zero-init = unsupported
    std::uint32_t handle_kinds = 0;  // bitmask over ExternalHandleKind
    bool memory_export = false;
    bool memory_import = false;      // later direction, Decision 1 item 3
    bool semaphore_export = false;
    bool semaphore_import = false;
    bool timeline_semaphore = false; // sync_file / timeline values, not binary only
};

[[nodiscard]] virtual ExternalMemoryCapabilities external_memory_capabilities() const {
    return {};
}
virtual ExportedMemory export_texture_memory(const Texture& texture) {
    throw std::runtime_error("export_texture_memory: external_memory_capabilities() is empty");
}
virtual std::unique_ptr<Texture> import_external_image(const ExternalHandleDesc&,
                                                       const TextureDesc&) {
    throw std::runtime_error("import_external_image: external_memory_capabilities() is empty");
}
virtual std::unique_ptr<ExternalSemaphore> export_external_semaphore() { /* throws, as above */ }
```

Rules that bind any final spelling of this sketch:

1. **No raw vendor type in a public header.** `ExternalHandle` (the owning result of an export)
   is a move-only value struct holding the kind tag, the `opaque` integer, the modifier, and the
   byte size; it owns a duplicated OS handle (fd duplicated, NT handle duplicated) so destroying
   it closes exactly one reference and copying it is a type error. The platform conversion
   (integer to `HANDLE`/`int` fd) lives in the backend's `.cpp`, never in `include/`. A borrowed
   `ExternalHandleDesc` is what import takes, so a producer can describe memory it owns without
   transferring the handle.
2. **The capability struct is the authority**, as `compute_capabilities()` is for compute:
   callers ask it, never infer from the backend name. A capability the device cannot honour is
   false, and the operation then throws — it never silently degrades to a copy the caller did
   not ask for (the `bind_texture_array`/`supports_dual_source_blend` precedent in `device.hpp`).
3. **Null backend records, never executes:** like `null_compute.cpp` for compute, export/import/
   semaphore calls on the null backend validate their arguments the way Vulkan would and record
   the request into its stats, so structural tests assert the seam with no GPU. `create_null_device`
   (no compute) throws like the other unsupported calls.
4. **WebGPU and Metal answer false honestly** and keep answering false until they implement the
   row; a Wasm preview calling export gets the throw, and the service falls back to its CPU stage
   (the absent-library-is-a-reported-stage rule of compute-dataflow section 8).
5. **Charging is unchanged:** an exported texture keeps the `MemoryCategory` it was created with
   (`TextureDesc::category`, RHI 1.14), so `DeviceMemoryStats` and the per-heap figures of
   `heap_budget.hpp` (RHI 1.23) still account it. Export moves ownership visibility, not bytes.

### 4. Ownership and lifetime

1. The **exporter owns the underlying memory** and must keep it alive until every importer's
   object has retired through the frames-in-flight queue — the same retirement rule the renderer
   already applies to in-flight resources (memory-model-v1 section 3). In practice the exporting
   service holds the RHI texture/buffer; the vendor stage holds only the imported view.
2. The **importer owns its new API object** (the CUDA allocation wrapper, the imported Vulkan
   image) and destroys it before the exporter releases the memory. The order is stated in the
   service's stage teardown, and pool leases (heavy-memory-v1) are the mechanism that enforces
   it: a leased slot cannot return to the pool while an imported view of it is outstanding.
3. Handles are **epoch-scoped**: valid from export until the device is lost. After device loss
   they are invalid, must not be cached across a restore, and the exporter re-exports (a fresh
   handle) for the new epoch. Imported images are dropped with the device and re-imported after
   restore; the exporter side (the service's pool) survives the restore, which is the only state
   a service must preserve across a loss.

### 5. Synchronization and negotiation contract

1. **External semaphores carry the ordering, GPU-side.** A submission may wait on an exported
   semaphore (binary or timeline value) and signal another on completion; the wait/signal are
   submission edges next to the existing acquire/present edges, recorded by the backend that
   owns the queue. Release of a leased buffer is attached to the consuming submission's
   completion value and retired by polling that completion — **never a CPU wait**, and never on
   the UI thread (non-negotiable 12, ADR-021). A service thread may poll a completion; nothing
   may call a fence wait to reuse an exported buffer early.
2. **Timeline before binary where a stream produces repeatedly:** a vendor stage that signals a
   stream per frame exports timeline semaphores so values are monotonic and a missed signal is
   detectable as a value mismatch, not a hang. Binary semaphores are for one-shot handoffs.
3. **Layout negotiation is explicit and fails loudly.** An export request states the tiling,
   format, and (Linux) DRM modifier the consumer needs. If the device cannot allocate memory in
   that layout for that format, export returns an error value — it does not silently fall back
   to a different tiling. Where a mismatch is unavoidable (wrong modifier from a capture
   producer, a consumer that only accepts linear), the conversion is an **explicit copy stage**
   counted in the service's `copies_per_frame` metric (heavy-memory-v1), executed by the RHI's
   copy path, never a reinterpretation of bytes. The sRGB/UNORM honesty rule of `types.hpp`
   applies with full force: an exported image's `TextureFormat` must be the format the importer
   actually reads; same byte layout is not the same format.
4. **Device loss re-export:** on loss, outstanding external semaphores are abandoned with their
   epoch (Decision 4 item 3); the service drains its rings, returns leases, and re-exports into
   the restored device. It never retries a signal in a loop and never reopens hardware by itself
   (compute-dataflow section 9.2).

### 6. License and build position

1. **The core links no vendor SDK.** Proprietary runtimes (the CUDA toolkit runtime, ROCm) are
   system components supplied by the OS/GPU driver and loaded by the developer's own code — the
   same position the Vulkan loader/ICD already occupies (non-negotiable 9: system components stay
   dynamic). Tessera's build never requires, fetches, or links them, and no preset gains a vendor
   step.
2. Permissive, statically linkable libraries are fine **in developer services and add-ons** under
   [ADR-082](ADR-082-add-on-packages-and-extension-api.md) section 5 (static, permissive, named in
   the add-on manifest). The **consumer** — the app or add-on author — owns the
   `THIRD_PARTY_NOTICES.md` entry and the `docs/specs/dependencies.md` row for what they link;
   the framework ships none of it. Redistribution terms of a proprietary SDK are the app
   developer's to verify **(unverified, per product)**.
3. **Offline-built binaries only in production** (ADR-011): kernels ship as the library's
   precompiled form (fatbin/SASS for declared architectures, SPIR-V for RHI compute). Runtime
   source compilation (NVRTC, OpenCL source builds) is not allowed in production. Whether a
   driver compiling an **embedded intermediate form at load** (PTX) counts as runtime compilation
   is the open owner question Q3 of compute-dataflow section 11.2: this ADR records the
   recommendation — admit only precompiled binaries for a declared target list until the owner
   decides otherwise — and deliberately does not bless driver JIT either way.

### 7. Boundaries

This extension is the single sanctioned place an OS handle crosses the RHI seam, and it satisfies
[ADR-024](ADR-024-native-first-boundaries.md) items 4 and 7 by construction: value structs only,
ownership explicit (Decision 4), errors as values or the boundary throw the compute calls already
use, setup-time calls only — export/import happen at pool creation, never per frame; per frame
the only crossings are GPU submission edges (Decision 5), which are not bridge calls at all. A
review rule follows: `include/tessera/rendering/rhi/**` gains no vendor header and no vendor
type; a grep for vendor SDK headers in public headers must stay empty.

## Consequences

Positive: large-resource applications get a zero-copy vendor stage without the framework taking a
vendor dependency; the seam is testable headlessly (null records) before any hardware exists; the
CPU path remains the universal fallback, so absence of a library, driver, or extension is a
reported stage, never a launch failure; budgets keep accounting exported bytes (Decision 3
item 5).

Negative: one more capability surface to keep honest across four backends; the epoch rule puts a
real obligation on services (no cached handles across a restore); modifier negotiation on Linux
is the least portable part and will need the counted-copy fallback operated, not theorized.

## Alternatives considered

- **CPU-copy only.** Rejected as the sole path for large-resource applications (the bandwidth
  arithmetic in Context); kept permanently as the portable fallback every stage must retain.
- **A first-class vendor integration in core** (CUDA named in the RHI or a core stage). Rejected
  per ADR-102: vendor lock-in, license and build cost, and CI lanes that cannot carry a
  proprietary SDK. The neutral export covers the same use.
- **Import-first** (capture handles before compute export). Deferred, not rejected: Decision 1
  item 3 lists its admission criteria. If the owner prefers import first (compute-dataflow S6's
  current order), the surface in Decision 3 already contains both directions and only the slice
  order changes.
- **Process-isolated vendor stages** (the stage runs in a helper process; only handles cross
  IPC). Out of scope here: it amends ADR-024's bridge rules and needs its own ADR; see
  [heavy-workloads.md](../docs/design/heavy-workloads.md) gap 6.

## Verification

Each slice lands with its tests; goldens are unaffected because no existing path changes and
hardware output is never a golden (non-negotiable 6, ADR-049 section 3).

1. **Null-backend record tests:** export/import/semaphore requests recorded deterministically,
   argument validation mirroring Vulkan's, unsupported-direction throws named (the
   `null_compute` pattern).
2. **Conformance kernel (advisory hardware lane):** one fixed transform (e.g. gain + threshold)
   over a generated pattern, run three ways — CPU reference, RHI compute, and
   export→vendor-import→kernel→export — compared within a stated tolerance per ADR-049's pixel
   rules. The lane is advisory, never gating; the CPU reference is the oracle.
3. **Capability honesty tests:** WebGPU/Metal/pre-1.28 doubles report the empty capabilities and
   throw on use; skips in the conformance suite name the missing capability.
4. **Device-loss re-export test** on the Vulkan lane where available: export, lose the device,
   restore, re-export, import succeeds; stale-epoch handle use is refused.
5. **Lavapipe sanity:** the existing golden corpus is byte-identical before and after; where
   lavapipe cannot export usefully, the capability says so and the test skips by name.

## Follow-up

1. Owner review of this ADR alongside ADR-102's promotion (after compute-dataflow S1/S2). Open
   owner items carried, not decided here: Q3 (embedded-PTX driver JIT), and the export-first vs
   import-first slice order (Decision 1 item 3 vs compute-dataflow S6).
2. Implementing slice: Decision 3 surface at RHI 1.28 (`version.hpp` entry, `CHANGELOG.md`,
   [rhi.md](../docs/design/gpu/rhi.md) section, ADR-049's docs-gate rule), null records first,
   Vulkan export second, one user-library conformance kernel third — sequenced as slices S6/S7
   in [heavy-workloads.md](../docs/design/heavy-workloads.md).
3. Heavy-service budgets for exported allocations land with
   [heavy-memory-v1.md](../docs/specs/heavy-memory-v1.md); this ADR does not duplicate them.
