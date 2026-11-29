# Media capture v1: camera, microphone, recording

Status: proposed (issue #455). Spec only: no platform back end ships with it. It is the capture half of
[`media-components-v1.md`](media-components-v1.md), which covers playback and names the
`permission_denied` and `device_lost` errors this spec produces.

## 1. Goals and non-goals

Goals:

- One normalized capture surface for camera preview, still capture, microphone input with level
  metering, and recording to a file, with the same call shape on every platform.
- A **fake capture device** that replays a recorded frame and sample sequence, so tests, the studio
  preview and a headless run exercise the whole flow with no hardware.
- Permission, interruption and device loss as normalized values, never platform exceptions.

Non-goals (V1): screen capture, multi-camera synchronization, RAW or depth formats, live streaming or
encoding to a network, audio effects, and per-device manual exposure or focus controls. Each is "later"
and gets its own spec if it is wanted.

## 2. Terms

- **Device**: one camera or one microphone as the OS enumerates it, identified by an opaque
  `DeviceId` string that is stable within a session and never shown to the user.
- **Session**: one open capture pipeline (a camera plus optionally a microphone). Closing it releases
  the hardware.
- **Frame source**: the native surface a camera session renders into. It reuses `NativeSurface`
  ([`native-render-surfaces.md`](../design/native-render-surfaces.md)), so no frame is copied through
  the CPU on the frame path.

## 3. Device enumeration

`list_devices(kind)` with `kind` in `camera | microphone` returns `DeviceInfo{id, label, facing,
default}`. `facing` is `front | back | external | unknown` for cameras and `unknown` for
microphones. Rules:

1. **Labels need permission.** Before the permission is granted a platform may return empty labels;
   the module reports them empty and never fabricates a name. An app shows "Camera 1" itself.
2. **The list is a snapshot.** A hot-plug arrives as a `devices_changed` event; the app re-lists. The
   module never mutates a list it already returned.
3. **Enumeration never prompts.** It may return an empty list; that is not an error.
4. Listing is asynchronous and cancellable (the shell completion pattern,
   [`platform-shell-v1.md`](platform-shell-v1.md)) and never blocks the UI thread.

## 4. Camera preview

A `CameraPreview` node is fed by a native surface that the back end owns. The app sees a node, not a
handle ([ADR-020](../../decisions/ADR-020-window-resize-and-lifecycle.md): no OS handles in UI code).

- **Orientation.** The back end reports the sensor's rotation relative to the display; the module
  applies it so the preview is upright for the current `WindowMetrics` orientation. A rotation change
  re-applies without reopening the session.
- **Mirroring.** A `front` camera previews mirrored (what a user expects of a mirror) and captures
  unmirrored unless `mirror_capture` is set. A `back`, `external` or `unknown` camera is never mirrored.
- **Aspect.** The preview letterboxes by default (`object-fit: contain` semantics); `cover` crops.
  The preview never stretches.
- **Power.** A preview that is hidden, occluded or backgrounded stops delivering frames and wakes
  nothing (render-on-demand, [`dirty-rendering.md`](../design/dirty-rendering.md)); a session with no
  visible preview and no recording does not hold the camera (section 8).

## 5. Still capture

`capture_still(options)` resolves `StillResult{path, width, height, rotation}` or an error. The file
is written through the storage module's scoped locations, never to a path the caller chose, so the
path rules of [`platform-shell-v1.md`](platform-shell-v1.md) section 8 apply unchanged. The image is
JPEG for V1; `rotation` records the EXIF-style orientation instead of pre-rotating pixels. One capture
may be in flight per session; a second returns `busy`.

## 6. Microphone and metering

A microphone stream delivers fixed-size blocks to a bounded ring (no allocation on the audio path).

- **Level metering** is a normalized peak and RMS in `[0, 1]` per metering interval (default 50 ms),
  delivered coalesced like input: the app sees the newest value, never a queue of stale ones.
- **Samples are not delivered to JS or the UI thread** unless the app opts in with `on_samples`, which
  is bounded and drops oldest, counted in diagnostics.
- A muted or silent device reports level `0`, not an error.

## 7. Recording to a file

`start_recording(options)` returns a `Recording` handle; `stop()` resolves `RecordingResult{path,
duration_ms, bytes}`. The container is MP4 (H.264 plus AAC) for video and M4A for audio-only on every
platform that can encode it; a platform that cannot reports `unsupported_format` at start, never after
minutes of capture.

- The destination is a storage-module location chosen by the module, with a free-space check before
  start (`storage_full` is an error at start and a normalized stop reason during a recording).
- A recording that stops for any reason other than `stop()` still resolves with the bytes written so
  far when they form a playable file, flagged with the stop reason (section 9).
- **Audio focus.** Recording requests exclusive-capable audio focus on platforms that have the notion;
  losing it is an interruption (section 9), not a silent gap in the file.
- Recording needs the `camera` and/or `microphone` permission of
  [`permissions-v1.md`](permissions-v1.md); the module requests through that service and never prompts
  on its own. `Granted` without a prompt (desktop Linux) behaves the same as an approved prompt.

## 8. Lifecycle and threading

Open on first use, close on the last release or on unmount. Capture, encode and file I/O run off the UI
thread; completions are posted through the completion queue. Backgrounding releases the camera
(platforms require it) and, unless the app declared background audio, the microphone; a session that
was released is reopened by the app, not resumed implicitly, so the user always sees the camera
indicator turn on because of something they did.

## 9. Errors, interruption and device loss

`CaptureError{code, message}` with codes `permission_denied`, `device_not_found`, `device_lost`,
`device_busy`, `unsupported_format`, `storage_full`, `busy`, `cancelled`. None throws
([`error-model-v1.md`](error-model-v1.md)).

Interruptions are normalized events, not errors, because the app can usually continue:

| Event | Cause | Session state |
|---|---|---|
| `interrupted` | phone call, assistant, another app took the device or audio focus | paused, recording finalized |
| `resumed` | the interruption ended | the app decides whether to restart |
| `device_lost` | unplug or hardware fault | closed, `device_lost` error to pending calls |
| `backgrounded` | the app left the foreground | released (section 8) |

## 10. Platform mapping

| Platform | Camera | Microphone | Notes |
|---|---|---|---|
| Windows | Media Foundation source reader | WASAPI capture | packaged-app capability prompt (permissions spec section 8) |
| macOS | AVFoundation | AVFoundation | post-V1 ([ADR-010](../../decisions/ADR-010-macos-via-moltenvk-deferred.md)) |
| Android | Camera2 (CameraX is a later convenience) | AAudio | `CAMERA`, `RECORD_AUDIO`; Big Step F |
| iOS | AVFoundation | AVAudioSession | post-V1 |
| Linux | V4L2 (PipeWire camera portal where present) | PipeWire | the compositor or portal is the user's gate |

"Later" on every platform: HDR and wide-gamut formats, torch and zoom controls, hardware-encoder
selection. V1 picks the platform default and reports what it chose.

## 11. The fake capture device

`FakeCaptureDevice` implements the same back-end seam as a real one and replays a recorded sequence: a
list of frames (dimensions, timestamp, pixel payload or a generated pattern) and audio blocks (a sample
buffer or a generated tone). It is driven by an injected clock, so playback is deterministic and a
test advances time by hand; it never reads a wall clock, a file outside the repo or a real device. It
can script every outcome in section 9: a permission outcome, a device list, an interruption at frame N,
and a loss at frame M. The studio preview ([`designer-studio-v1.md`](designer-studio-v1.md)) and a headless run use
it as their only device.

## 12. Contract tests (the fake-device list)

A back end passes when each of these holds against its own device, and the fake passes them in CI:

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

## 13. Decisions and open questions

- Capture reuses the permissions and storage modules instead of carrying its own prompt or path rules.
- Still capture is JPEG only in V1; HEIC and RAW are later.
- Open: whether a Wasm build exposes capture through `getUserMedia` (it can, at the cost of a second
  back end); deferred until a Wasm app asks for it.
- Open: the exact `CameraPreview` JSX intrinsic and prop names; they belong in the JSX intrinsics
  spec when the node is implemented, and this spec fixes only the behavior.
