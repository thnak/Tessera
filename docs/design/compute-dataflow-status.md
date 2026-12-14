# Compute dataflow: implementation status

Status note split from [`compute-dataflow.md`](compute-dataflow.md) to keep that file
under the 600-line documentation limit. The design itself lives there; this note only
records what has landed.

**S2 implementation status (2026-12-14, branch `feat/compute-service`).** The fake device and the
reference service exist in `tessera_appfw_capture` (`src/appfw/CMakeLists.txt`): `FakeCaptureDevice`
(`include/tessera/appfw/capture_fake.hpp`, spec section 11 - scripted device list, generated pattern
frames, `ManualClock` pacing, interruption at frame N, device loss at frame M, call recording) behind
the `CaptureBackend` seam (`capture_backend.hpp`), and `CapturePipelineService`
(`capture_pipeline.hpp`) with the CPU stage oracle (`capture_stage.hpp`), the bounded frame pool
(`capture_pool.hpp`, design 4.5 simplified to CPU leases), the DropOldest ring and MPSC command queue
(design 4.3/4.6), the permission gate on `PermissionService::status(Permission::Camera)` (never open
before `Granted`), state/metrics/devices/error/level observables (design 6.1/6.2, with a hand-rolled
coalescing publisher as the interim `ObservablePublisher` replacement point), and device-loss drain
(design 9.2). The compute loop runs on an interim member thread joined in `stop()`
(`capture_pipeline_thread.cpp`); S1's `ServiceThread` replaces it without touching the seam, and the
ring/publisher are likewise marked S1 replacement points. Contract tests 1-13 of
[media-capture-v1.md](../specs/media-capture-v1.md) section 12 run against the fake in
`tests/unit/capture_contract_tests.cpp` (ctest `appfw_capture`), with tests 5, 6 and 7 in their
simplified CPU shapes (still result shape + busy, metering coalescing, bounded drop-counted pool/ring)
and test 4's rotation re-apply proven as "no reopen" rather than pixel rotation. The services manifest
and `services.d.ts` for the pipeline are **not** in this slice (S4 ergonomics); ADR-102 was accepted 2026-12-14 once S1/S2 landed.
