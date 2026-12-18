# Media capture v1: camera, microphone, recording

Status: draft, normative once accepted (issue #455). The in-memory fake device
(`FakeCaptureDevice`), the reference compute `CapturePipeline` and the spec-level
`MediaCaptureService` are in-tree and tested; real OS back ends are follow-up work (section 10).
It is the capture half of [`media-components-v1.md`](media-components-v1.md), which covers
playback and names the `permission_denied` and `device_lost` errors this spec produces.

## 1. Goals and non-goals

Goals:

- One normalized capture surface for camera preview, still capture, microphone input with level
  metering, and recording to a file, with the same call shape on every platform
  (`MediaCaptureService`, `include/tessera/appfw/media_capture_service.hpp`).
- A **fake capture device** (`FakeCaptureDevice`, section 11) that replays a generated or recorded
  frame sequence and audio state, so tests, the studio preview and a headless run exercise the
  whole flow with no hardware.
- Permission, interruption and device loss as normalized values, never platform exceptions.

Non-goals (V1): screen capture, multi-camera synchronization, RAW or depth formats, live streaming
or encoding to a network, audio effects, and per-device manual exposure or focus controls. Each is
"later" and gets its own spec if it is wanted.

## 2. Terms

- **Kind**: `camera | microphone`, the closed device set of section 3. The kind selects both the
  device enumeration and the permission (`camera` or `microphone`) an operation needs.
- **Device**: one camera or one microphone as the OS enumerates it, identified by an opaque
  `DeviceInfo::id` string that is stable within a session and never shown to the user. `label` is
  display text and is empty until permission is granted.
- **Selection**: the device id the service remembers per kind; an explicit `select_device` wins,
  otherwise the `is_default` device (else the first listed) is selected. A session opens the
  selected device unless its config names one explicitly.
- **Session**: one open capture pipeline (a camera plus optionally a microphone). Closing it
  releases the hardware. The service state machine is section 4.1.
- **Back end**: the platform half (`CaptureBackend` in `capture_backend.hpp`); `FakeCaptureDevice`
  is the in-tree implementation. The service owns policy; the back end owns hardware calls.
- **Frame source**: the native surface a camera session renders into. It reuses `NativeSurface`
  ([`native-render-surfaces.md`](../design/native-render-surfaces.md)), so no frame is copied
  through the CPU on the frame path.
- **Stop reason**: why a recording ended (`stop`, `interrupted`, `device_lost`, `storage_full`,
  `backgrounded`), carried on `RecordingResult` (section 7).

## 3. Device enumeration and selection

`list_devices(kind)` with `kind` in `camera | microphone` returns `DeviceInfo{id, label, facing,
is_default, kind}`. `facing` is `front | back | external | unknown` for cameras and `unknown` for
microphones. Rules:

1. **Labels need permission.** Before the kind's permission is granted a platform may return
   empty labels; the module reports them empty and never fabricates a name. Enumeration of
   microphones is gated by `microphone`, of cameras by `camera`. An app shows "Camera 1" itself.
2. **The list is a snapshot.** A hot-plug arrives as a `devices_changed` event; the app re-lists.
   The module never mutates a list it already returned, and one snapshot holds at most 64 devices
   (`MediaCaptureConfig::max_devices`); extras past the bound are dropped.
3. **Enumeration never prompts.** It may return an empty list; that is not an error.
4. Listing is asynchronous and cancellable where the platform is (the shell completion pattern,
   [`platform-shell-v1.md`](platform-shell-v1.md)) and never blocks the UI thread. The fake
   answers synchronously and posts no completion.

### 3.1 Selection

`select_device(kind, id)` validates `id` against the current snapshot and remembers it per kind:

1. An empty id is `invalid_argument`; an id not in the kind's snapshot (unknown or unplugged) is
   `device_not_found`. Selection itself never prompts and may run before permission; opening the
   session is what the permission gate stops (section 8.1).
2. With no explicit selection the module chooses the `is_default` device, else the first of the
   kind. A hot-plug keeps the selection while that id is still listed and falls back to the default
   rule when it disappears.
3. `selected_device(kind)` returns the current choice. `start_preview` uses the selected device
   when `CaptureOpenConfig::device_id` is empty; a non-empty id is validated the same way and
   becomes the selection.
4. A device another app holds exclusively is `device_busy`; a session reports `device_not_found`
   when no device of that kind exists.

## 4. Camera preview and capture lifecycle

A `CameraPreview` node is fed by a native surface that the back end owns. The app sees a node, not a
handle ([ADR-020](../../decisions/ADR-020-window-resize-and-lifecycle.md): no OS handles in UI
code).

- **Orientation.** The back end reports the sensor's rotation relative to the display; the module
  applies it so the preview is upright for the current `WindowMetrics` orientation. A rotation
  change re-applies without reopening the session (`set_rotation`; multiples of 90 degrees only,
  anything else is `invalid_argument`).
- **Mirroring.** A `front` camera previews mirrored (what a user expects of a mirror) and captures
  unmirrored unless `mirror_capture` is set. A `back`, `external` or `unknown` camera is never
  mirrored.
- **Aspect.** The preview letterboxes by default (`object-fit: contain` semantics); `cover` crops.
  The preview never stretches.
- **Power.** A preview that is hidden, occluded or backgrounded stops delivering frames and wakes
  nothing (render-on-demand, [`dirty-rendering.md`](../design/dirty-rendering.md)); a session with
  no visible preview and no recording does not hold the camera (section 8).

### 4.1 Session state machine

The state observable is `CaptureState{kind, error, device}`. States and allowed transitions:

| State | Meaning | Moves to |
|---|---|---|
| `Idle` | no session yet or an open failed | `Opening` on an accepted `start_preview`; a blocked state on permission refusal |
| `Opening` | back end open in flight | `Ready` when the completion succeeds; `Idle` (or blocked state) on failure; `Closed` on close/background |
| `Ready` | previewing, no recording | `Recording` on `start_recording`; `Interrupted`, `DeviceLost`, `Closed` |
| `Recording` | recording in progress | `Ready` after an explicit stop or `storage_full`; `Interrupted`, `DeviceLost`, `Closed` |
| `Interrupted` | another app or a call paused the session | `Opening` only by an explicit `start_preview`; `Closed`; `DeviceLost` |
| `DeviceLost` | unplug/fault closed the session | `Opening` by an explicit `start_preview`; `Closed` |
| `Closed` | released; no implicit reopen | `Opening` only by an explicit `start_preview` |
| `NeedsPermission`, `Denied`, `DeniedPermanently`, `Restricted` | permission refused (section 8.1) | `Opening` only after permission becomes `Granted` and the app asks again |

1. One session at a time. `start_preview` while `Opening`, `Ready` or `Recording` is `busy`; an
   interrupted or closed session may be reopened only by an explicit call. Returning to the
   foreground never reopens implicitly.
2. `stop_preview` is idempotent and releases the device. A pending still is cancelled; an active
   recording finalizes with reason `stop`. `Closed` is terminal until the app opens again.
3. `start_preview` validates the requested kind's permission first (section 8.1), then arguments
   (fps > 0; camera width and height > 0; rotation multiple of 90; preview frame bytes at most 64
   MiB), then the snapshot/selection. Refusals return a `CaptureError` value and start no hardware.
4. On the UI side, the backend's asynchronous open completion moves `Opening` to `Ready` or the
   failure state; a completion for a stale generation (a close or reopen happened) is dropped.

## 5. Still capture

`capture_still(callback)` resolves `StillResult{path, width, height, rotation, bytes}` or a
`CaptureError` through the completion queue. The file is written through the storage module's
scoped locations, never to a path the caller chose, so the path rules of
[`platform-shell-v1.md`](platform-shell-v1.md) section 8 apply unchanged; the service records the
chosen path (`<scope>/<captures dir>/still-<n>.jpg`). The image is JPEG for V1; `rotation` records
the EXIF-style orientation instead of pre-rotating pixels. One capture may be in flight per
session; a second returns `busy`. Still capture requires a camera session in `Ready` or `Recording`
and the `camera` permission; a microphone-only session is `invalid_state`. Immediate refusals are
returned as errors and invoke no callback.

## 6. Microphone and metering

A microphone session opens with `CaptureOpenConfig::kind = CaptureDeviceKind::Microphone` and the
`microphone` permission; it delivers no video frames. The stream delivers fixed-size blocks to a
bounded ring (no allocation on the audio path).

- **Level metering** is a normalized peak and RMS in `[0, 1]` per metering interval (default 50 ms),
  delivered coalesced like input: the app sees the newest value, never a queue of stale ones.
  `mic_level()` clamps the backend value to `[0, 1]`.
- **Samples are not delivered to JS or the UI thread** unless the app opts in with `on_samples`,
  which is bounded and drops oldest, counted in diagnostics.
- A muted or silent device reports level `0`, not an error.

## 7. Recording to a file

`start_recording(RecordingConfig{container, include_video, include_audio}, callback)` validates
everything before any encoder starts and returns a `CaptureError` value on immediate refusal
without invoking the callback. `stop_recording()` ends an accepted recording; the callback
resolves once, at stop, with `RecordingResult{path, duration_ms, bytes, stop_reason}`.

- The container is MP4 (`mp4`, H.264 plus AAC) for video and M4A (`m4a`, AAC) for audio-only on
  every platform that can encode it; any other pair or a back end without the capability reports
  `unsupported_format` at start, never after minutes of capture.
- The destination is a storage-module location chosen by the module, never a caller path, with a
  free-space check before start (`storage_full` is an error at start and a normalized stop reason
  during a recording). The service records the chosen path in `RecordingResult::path`.
- Video recording needs a camera session (`include_video`) and the `camera` permission; audio-only
  recording needs a microphone session and the `microphone` permission; both flags need both
  permissions and a camera session. The session kind must match (`invalid_state` otherwise).
- A second start while `Recording` is `busy`; a second `stop_recording` is `invalid_state`.
- **Audio focus.** Recording requests exclusive-capable audio focus on platforms that have the
  notion; losing it is an interruption (section 9), not a silent gap in the file.
- Recording needs the `camera` and/or `microphone` permission of
  [`permissions-v1.md`](permissions-v1.md); the module requests through that service and never
  prompts on its own. `Granted` without a prompt (desktop Linux) behaves the same as an approved
  prompt.

### 7.1 Recording state machine and stop reasons

`Ready -> Recording` on an accepted start; `Recording -> Ready` after an explicit `stop_recording`
or a `storage_full` stop (the error code is in `last_error`/`CaptureState::error`). An interruption
moves to `Interrupted`, a loss to `DeviceLost`, backgrounding to `Closed` (section 4.1). Every
path still resolves the recording callback with the bytes written so far when they form a playable
file, flagged with the stop reason:

| Stop reason | Cause | Session state after | Result |
|---|---|---|---|
| `stop` | app called `stop_recording()` | `Ready` | path, duration, bytes |
| `interrupted` | call, assistant, another app took the device or focus (section 9) | `Interrupted` | bytes so far flagged `interrupted` |
| `device_lost` | unplug or hardware fault | `DeviceLost`, `device_lost` error | bytes so far flagged `device_lost` |
| `storage_full` | destination ran out of space | `Ready`, `storage_full` error | bytes so far flagged `storage_full` |
| `backgrounded` | app left the foreground (section 8) | `Closed` | bytes so far flagged `backgrounded` |

## 8. Lifecycle, permissions and threading

### 8.1 Permission gating via `PermissionService`

Capture owns no prompt and no permission state table. Every operation reads the cached
`PermissionService::status()` (never `request` unless the app asks) for the permission its kind
needs: `camera` for camera preview, stills and video recording; `microphone` for microphone
preview and audio recording. Rules:

1. **Consent before hardware.** A non-`Granted` answer returns
   `CaptureError{CaptureErrorKind::PermissionDenied, permission_name(permission)}` as a value after
   permission validation, sets the matching blocked state (`NeedsPermission`, `Denied`,
   `DeniedPermanently`, `Restricted`) when no session is active, and never calls the back end. The
   fake's call counter proves zero hardware starts.
2. **No prompts.** Capture never triggers a prompt; `NotDetermined` is `needs_permission` in the
   state and `permission_denied` in the value. The app asks through `PermissionService::submit`.
3. **No backend before arguments.** As in notifications, a refused permission is reported before
   request arguments are inspected, so a denied app learns nothing about them.
4. **Revocation.** `sync_permission()` (called after a permission `refresh()`, i.e. on `Resume`)
   releases an active session whose permission is no longer `Granted`, finalizes any recording as
   `interrupted`, cancels a pending still with `permission_denied`, emits no success, moves to the
   matching blocked state and returns whether it released anything.
5. **Platform rows.** A desktop platform with no permission model reports `Granted`
   (permissions-v1.md section 3), so the same path opens hardware there with no dialogue.
6. An active session whose permission is still `Granted` is untouched by a denied permission of a
   different kind (a camera session survives a denied audio recording attempt and stays `Ready`).

### 8.2 Backgrounding and threading

Open on first use, close on the last release or on unmount. Capture, encode and file I/O run off the
UI thread; completions are posted through the completion queue. Backgrounding releases the camera
(platforms require it) and, unless the app declared background audio, the microphone; a session
that was released is reopened by the app, not resumed implicitly, so the user always sees the camera
indicator turn on because of something they did. `MediaCaptureService` is single-threaded on the UI
thread: back ends deliver events and completions through `CompletionQueue` (or a poll seam for the
fake), and the service never runs a callback inline on its stack. No allocation happens on a frame
path; preview scratch is sized once at open.

## 9. Errors, interruption, device loss and limits

`CaptureError{kind, detail}` with `detail` a stable non-localised token, never a path or user data
(permissions-v1.md section 10 rule 10). None throws ([`error-model-v1.md`](error-model-v1.md)).

| Error code | Meaning | When |
|---|---|---|
| `permission_denied` | the kind's permission is not `Granted` | every hardware-using call (section 8.1) |
| `device_not_found` | selected/explicit id is not listed or no device exists | selection and session open |
| `device_lost` | unplug or hardware fault closed the session | event, pending still, recording stop |
| `device_busy` | another app holds the device exclusively | open completion |
| `unsupported_format` | format/container/capability not supported on this back end | at start of open or recording, never mid-stream |
| `storage_full` | destination has no free space | at recording start and as a stop reason |
| `busy` | second still, second recording or second concurrent open | call time |
| `cancelled` | caller/close cancelled a pending call; may also complete with nothing, never after closed | still/close race |
| `invalid_argument` | bad size, rotation, container, empty id or missing callback | call time |
| `invalid_state` | operation not legal in the current state (e.g. still on a microphone session) | call time |

### 9.1 Normalized events

Interruptions, resumption, loss, device-list changes and background release are normalized events,
not errors, because the app can usually continue. They ride the one OS-event path of
[`os-events-v1.md`](os-events-v1.md) section 2.6 through one handler (`set_event_handler`); no
second event path exists.

| Event | Cause | Session state | Payload |
|---|---|---|---|
| `interrupted` | phone call, assistant, another app took the device or audio focus | paused, recording finalized | device id |
| `resumed` | the interruption ended (platform event or return to foreground) | unchanged; the app decides whether to restart | device id |
| `device_lost` | unplug or hardware fault | closed, `device_lost` to pending calls | device id |
| `devices_changed` | hot-plug or unplug | unchanged; snapshots refresh | empty (not tied to one session) |
| `backgrounded` | the app left the foreground | released (section 8) | device id |

### 9.2 Hard limits

| Limit | Value | Rule |
|---|---|---|
| devices per snapshot | 64 (`MediaCaptureConfig::max_devices`) | extras dropped |
| preview frame bytes | 64 MiB | larger request is `invalid_argument` |
| stills in flight | 1 per session | second is `busy` |
| recordings in flight | 1 per session | second start is `busy` |
| metering interval | 50 ms default | coalesced newest value |
| rotation | multiples of 90 degrees | otherwise `invalid_argument` |
| duration / bytes / sequence | `uint64_t` | monotonic on the injected clock; no wall clock |
| device id / label | opaque, session-stable | never shown, never logged with user data |

## 10. Platform mapping

| Platform | Camera | Microphone | Notes |
|---|---|---|---|
| Windows | Media Foundation source reader | WASAPI capture | packaged-app capability prompt (permissions spec section 8) |
| macOS | AVFoundation | AVFoundation | post-V1 ([ADR-010](../../decisions/ADR-010-macos-via-moltenvk-deferred.md)) |
| Android | Camera2 (CameraX is a later convenience) | AAudio | `CAMERA`, `RECORD_AUDIO`; Big Step F |
| iOS | AVFoundation | AVAudioSession | post-V1 |
| Linux | V4L2 (PipeWire camera portal where present) | PipeWire | the compositor or portal is the user's gate |

"Later" on every platform: HDR and wide-gamut formats, torch and zoom controls, hardware-encoder
selection. V1 picks the platform default and reports what it chose. **No real OS back end ships in
this issue (follow-up):** the in-tree back ends are `FakeCaptureDevice` and the CPU compute stage;
each platform row above plugs into `CaptureBackend` without changing the service, policy or
contract suite. Platform follow-ups must also wire `MediaCaptureService::on_app_state`,
`sync_permission` and the audio-focus interruption into the host lifecycle.

## 11. The fake capture device

`FakeCaptureDevice` (`include/tessera/appfw/capture_fake.hpp`) implements the same back-end seam as
a real one and echoes a recorded sequence: a list of devices (camera and microphone kinds), frames
with dimensions, timestamp and a deterministic generated pixel pattern (or a scripted payload), and
audio state (`set_mic_level`). It is driven by an injected `Clock` (`ManualClock` in tests), so
playback is deterministic and a test advances time by hand; it never reads a wall clock, a file
outside the repo or a real device. It can script every outcome in section 9: a device list and hot-
plug (`set_devices`, `add_device`, `remove_device`, `script_devices_changed`), an interruption at
frame N (`script_interruption_at`), a resumption (`script_resumed`), a loss at frame M
(`script_device_loss_at`), an unsupported recording format (`set_recording_supported`,
`RecordingConfig` container check), an open failure (`fail_next_open`), a backend-initiated
recording stop such as `storage_full` (`script_recording_stop`) and a silent/sounding microphone
(`set_mic_level`). Every call is recorded in `calls()` so a test asserts "no hardware was touched"
via `start_count()` rather than hoping. The fake does not prompt: the service reads
`PermissionService::status()` itself, so there is no second permission state to disagree with.

The studio preview ([`designer-studio-v1.md`](designer-studio-v1.md)) and a headless run use it as
their only device. `MediaCaptureService` is the spec-level app-facing policy service; the
`CapturePipeline`/`CapturePipelineService` in `capture_pipeline.hpp` is the ADR-102 reference
realtime compute pipeline (stage + frame ring + metrics) built on the same seam.

## 12. Contract tests (the fake-device list)

A back end passes when each of these holds against its own device, and the fake passes them in CI
(`appfw_capture` runs 1-13 against `CapturePipeline`; `appfw_media_capture` runs the
`MediaCaptureService` cases, including permission values, device selection, start/stop recording
and failure paths):

1. Enumeration with no devices returns an empty list, not an error; labels are empty before permission.
2. `devices_changed` fires once per hot-plug and the earlier list is unchanged.
3. A front camera previews mirrored and captures unmirrored by default; every other facing is unmirrored.
4. A rotation change re-applies orientation without a close and reopen.
5. `capture_still` writes inside the storage scope, reports rotation, and a second concurrent call returns `busy`.
6. Level metering delivers coalesced values in `[0, 1]`; a silent device reads `0`.
7. `on_samples` is bounded: overflow drops the oldest and is counted.
8. `start_recording` on an unsupported format fails at start; `stop()` resolves duration and bytes.
9. A mid-recording interruption finalizes a playable file and flags the stop reason.
10. A `device_lost` rejects pending calls with `device_lost` and closes the session.
11. Backgrounding releases the device; returning does not reopen it implicitly.
12. Cancelling an in-flight call completes with `cancelled` or nothing, never after the session closed.
13. With a permission outcome of `Denied`, every capture call returns `permission_denied` and starts no hardware.
14. `select_device` accepts a listed id, rejects an unknown/empty id with `device_not_found`/`invalid_argument`, and defaults to the `is_default` device.
15. A permission revocation observed by `sync_permission()` releases the session and moves to the matching blocked state.

## 13. Decisions and open questions

- Capture reuses the permissions and storage modules instead of carrying its own prompt or path rules.
- Still capture is JPEG only in V1; HEIC and RAW are later.
- Follow-up: real OS back ends (section 10) and the `CameraPreview` JSX intrinsic/surface host; the
  fake and the services are the V1 evidence.
- Open: whether a Wasm build exposes capture through `getUserMedia` (it can, at the cost of a second
  back end); deferred until a Wasm app asks for it.
- Open: the exact `CameraPreview` JSX intrinsic and prop names; they belong in the JSX intrinsics
  spec when the node is implemented, and this spec fixes only the behavior.
