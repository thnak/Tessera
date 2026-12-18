# Vendor inference runtime release contract

Status: implemented contract (#1787). Normative background:
[`heavy-memory-v1.md`](../specs/heavy-memory-v1.md) sections 3, 4.2 and 7;
[ADR-138](../../decisions/ADR-138-media-engine.md) sections 9.1 and 9.2.

A heavy service can be asked to pause and release large resources under memory pressure
(`ReclaimRung::PauseAndRelease`, P3/P4 pause). The framework owns the scheduling and reporting
around that callback, but it does **not** own the vendor runtime's memory. This guide records
what a service that wraps ONNX Runtime, TensorRT, DirectML, or a similar inference runtime must
do in `relieve(PauseAndRelease)` and in the optional automatic recovery callback
`PressureSink::resume`.

## 1. The ownership line

The framework never calls into or frees a vendor allocator. That is the contract of
[`heavy-memory-v1.md`](../specs/heavy-memory-v1.md) section 4.2: vendor bytes are self-reported at
the points the service allocates and frees, and a stage that stops reporting is treated as over
budget (and, if silent, as a stall by the progress watchdog).

Your service must therefore:

- report `vendor_bytes` / `gpu_bytes` through its `HeavyBudgetTracker` whenever the vendor
  runtime allocates or releases;
- make `relieve(PauseAndRelease)` actually destroy the reclaimable vendor resources, not just
  stop stepping;
- return the reported figures to 0 (or the honest residual, e.g. a retained engine you chose not
  to release) before the release is complete;
- keep essential memory (the minimal pipeline floor) and never touch an in-flight GPU
  submission or lease.

## 2. What `relieve(ReclaimRung::PauseAndRelease)` must do

The sink's `relieve` callback runs on the UI thread and must stay bounded and non-blocking
([`heavy-memory-v1.md`](../specs/heavy-memory-v1.md) section 7; non-negotiable 12). The work it
starts has four steps:

1. **Stop accepting frames (graph bypass).** Close a gate or clear the ready flag so no new
   frame enters the inference graph, queue, or vendor runtime. Reject or drop newly submitted
   work according to the service's drop policy; never grow a queue to absorb it. The UI keeps
   presenting the last frame or placeholder; it must not block waiting for the runtime.
2. **Wait for in-flight GPU work through completion, not a blocking wait.** Track every
   submission with a completion signal (fence, timeline semaphore, CUDA event, D3D12 fence, or
   the runtime's run-completion callback). Destroying resources while a submission still
   references them is a use-after-free on the GPU; blocking the UI thread with
   `cudaDeviceSynchronize`, `ID3D12CommandQueue::Signal` waits, or a vendor synchronous destroy is
   forbidden. Section 3's rule is exact: **completion is the release**. If a resource can only
   be freed once in-flight work completes, park it behind the completion signal and free it on
   the service thread or completion path, then report the bytes returned; the sink's `relieve`
   return value counts what has actually been released so far.
3. **Destroy the session / execution context / arena.** Stop and join the service's compute
   thread if it is dedicated to the runtime, destroy the inference session or execution context,
   free its workspace/arena/scratch, and drop cached graph or model handles that the
   `PauseAndRelease` declaration says are reclaimable. Releasing just the input/output tensors
   is not a release: most runtimes keep their main device arena alive as long as the session or
   execution context lives.
4. **Report the release and pause the watchdog.** Call the tracker's `release` for
   `vendor_bytes` / `gpu_bytes` so its live figures fall to 0 (or the declared retained floor),
   and put the service's `ProgressRegistration` into `IdlePaused`
   (`set_expecting_progress(false)`) while the workload is paused. A paused model that stops
   reporting progress is idle, not a stall; keeping it `IdlePaused` prevents a false
   `SuspectedStall` / cooperative cancel.

Do not cancel reference frames or decoder state that are declared essential; a P3 pause releases
the model/session/arena, not the correctness floor.

## 3. What `PressureSink::resume` must do

The optional `PressureSink::resume(ReclaimRung previous)` callback is invoked by the registry
when the detector's committed level has left the pause zone (for P3: back at Advisory or Normal),
one sink per tick, in reverse relieve order. `previous` is the pausing rung
(`PauseAndRelease`). While it runs the sink's registration state is `Resuming`; a `true` return
returns it to `Active`, and a `false` return leaves it `Paused`.

1. **Re-admit before reloading.** With the admission token released during the pause, ask
   `ResourceAdmission::admit(service_name, declaration, tracker)` again for the service's
   declaration before allocating or reloading any large resource. If admission refuses, do not
   start the load: release any partial state and return `false`. The registry counts the refusal
   and the detector emits one `TESSERA_HEAVY_PRESSURE_RESUME_REFUSED` diagnostic naming the sink
   and the backoff (names/sizes only); the sink is offered again after the next quiet interval.
2. **Reload bounded and honestly.** Recreate the session/context, reload the model, restore the
   graph, report `vendor_bytes` / `gpu_bytes` as the runtime allocates them, and call
   `set_expecting_progress(true)` on the watchdog only when the service can accept frames again.
   Return `true` only when the sink is reloaded and `Active`; an asynchronous load that is still
   in progress is not yet active, and a load failure must release its resources and return
   `false`.
3. **Respect the backoff.** After a failed resume, or after a re-pause shortly after a
   successful resume, the registry waits longer before the next offer (per the detector's
   `resume_backoff_seconds`, `resume_backoff_max_seconds`, and `resume_flap_window_seconds`).
   Do not bypass it with an app-side retry loop; if the app explicitly calls the service's own
   `resume()` (for `CapturePressureHost`, the app override), that clears the sink's `Paused`
   state so no automatic offer follows.

An `Unload` rung (P4) is different: the registry never auto-resumes an unloaded service. The
app restarts it (`ServiceRunner::restart_service`), which re-runs admission before the new
`start()`.

## 4. Runtime notes

### ONNX Runtime

- The CUDA execution provider keeps its per-session arena (VRAM) allocated even after individual
  tensors or runs are released. To make `PauseAndRelease` return VRAM to 0, either configure arena
  shrinkage (`memory.enable_memory_arena_shrinkage`, e.g. for the device id used by the session)
  or destroy the `Ort::Session` entirely. Treat destroying the session (and its `Ort::IoBinding`,
  allocators, and provider device objects) as the normal P3 release; a session that survives the
  pause still owns the arena.
- Stop accepting runs first (graph bypass). Do not destroy the session while `Run` is executing
  on another stream; wait on the run's completion event / stream callback, never on the UI
  thread, then destroy the session and its provider objects and report the bytes released.
- On resume, re-admit, create a fresh session with the desired `SessionOptions` (including arena
  shrinkage if you keep sessions long enough to shrink), bind the tracked stream, and report
  allocations as they happen.

### TensorRT

- An `IExecutionContext` owns the activation tensors, workspaces, and (for CUDA graphs) graph
  memory for its profile. Dropping the engine alone does not free them, and keeping the
  execution context alive keeps the bulk of the VRAM.
- For `PauseAndRelease`, after stopping submissions and waiting for the stream/fence completion,
  destroy the `IExecutionContext` **as well as** the engine (and any CUDA graph / device memory
  allocated from them). Report the freed `gpu_bytes` / `vendor_bytes` after destruction.
- On resume, re-admit, rebuild or deserialize the engine, create a fresh execution context, and
  only then return active. Serialize/deserialized engine build time is a resume cost; that is
  why reloads are bounded by the backoff rather than retried on every tick.

### DirectML

- Never reset, release, or recreate a `ID3D12Device` that is shared with Tessera's renderer (or
  any other subsystem). The device is owned by the renderer/RHI; resetting it tears down the UI
  renderer's allocations with it. DirectML's `IDMLDevice` is a wrapper over that shared device.
- On `PauseAndRelease`, stop submissions, wait for the D3D12 fence/completion, then release the
  DirectML device, compiled operators, operator initializers, descriptor heaps, and the D3D12
  resources allocated for inference. Report the released bytes; the shared `ID3D12Device` and
  its renderer resources stay untouched.
- On resume, re-admit and recreate the `IDMLDevice`, operators, and resources on the **same**
  shared `ID3D12Device`, then report the new allocations and return active.

Other runtimes follow the same shape: stop the graph, complete in-flight GPU work through
completion, destroy the owning context/arena/workspace (not just tensors), report bytes to 0,
and re-admit before reloading. If a runtime's API only frees memory in its destructor, the
destructor is the release; run it on the service thread after completion, never on the UI
thread's blocking path.

## 5. Testing the contract

Test the service against a deterministic fake runtime that counts allocations and releases; do
not depend on a vendor GPU in unit tests. Useful assertions mirroring `appfw_heavy_memory`
(`tests/unit/pressure_recovery_tests.cpp`):

- after `relieve(PauseAndRelease)`, the sink reports the declared reclaimable vendor/gpu bytes
  fall (to 0, or the stated retained floor) and no new frame enters the graph;
- no release happens while an in-flight submission is outstanding; the release is observed
  after completion;
- `resume()` refuses to reload when `ResourceAdmission::admit` refuses and returns `false`
  without allocating; the refusal is counted with one diagnostic;
- `ProgressWatchdog::suspected()` stays 0 while the service is `Paused` (`IdlePaused`) and
  resumes cleanly after `resume()` returns `true`.
