# Media Engine: runtime and provider seams

Status: implemented for progressive playback with fakes (ADR-138 step 1 and the portable part of
step 2; issues [#1301](https://github.com/thnak/Tessera/issues/1301) and
[#1303](https://github.com/thnak/Tessera/issues/1303)). No platform provider or audio device exists
yet: Windows Media Foundation and WASAPI are the next step.

Part of [`README.md`](README.md). The other parts of this folder are the proposal; this one
describes the code. The component contract is
[`media-components-v1.md`](../../specs/media-components-v1.md).

## 1. Objects

| Object | Header | Job |
|---|---|---|
| `MediaService` | `ui/media/media_service.hpp` | The one object an app creates. Owns the registry and the governor, answers `can_decode`, opens a source with the best provider and falls back to the next |
| `MediaProviderRegistry` | `media_registry.hpp` | Providers with their capability states |
| `MediaProvider` | `media_provider.hpp` | What a platform implements: open, demux, decode |
| `MediaPlayer` | `media_player.hpp` | One component's state machine, clock and picture |
| `VideoFrameQueue`, `VideoFrameScheduler` | `media_frame.hpp` | Decoded pictures and the choice of the current one |
| `AudioTrack`, `MediaClock` | `media_audio.hpp` | Decoded sound and the position |
| `AudioOutput`, `AudioStream` | `hal/audio_output.hpp` | The audio device |

Two fakes make all of it deterministic: `FakeMediaProvider` (its `pump()` is the decode thread) and
`hal::ManualAudioOutput` (its `advance()` is the device clock).

## 2. Capability states

A provider is **installed** once registered, **available** when `MediaProvider::availability()` says
the platform can run it, and **usable** when the governor would grant a decoder now. An unavailable
provider is reported once (`TESSERA_MEDIA_PROVIDER_UNAVAILABLE`) and never asked again.
`can_decode` is the best answer of the available providers; the answer for a declared type is cached.
It runs on the UI thread, so a provider answers from a table it built when it was created.

## 3. Threads

The player, the service and the registry live on the UI thread. A provider decodes on its own thread
and touches only the two outputs it got from `attach_outputs`, which are thread-safe, and the wake.

- `open` answers `pending` at once; the provider calls the wake when it is done and `poll_open`
  hands over the result. `play` and `seek` during a pending open are remembered.
- `close` and `seek` return at once and never join the decode thread. The outputs are shared
  pointers: a late push answers `Closed`.
- A failure after the open is `MediaSample::error`, followed by a wake.

## 4. Epochs

Every seek and every loop restart starts a new **epoch**. The player moves the outputs to it first,
then calls `MediaProvider::seek(handle, position, epoch)`; whatever the decode thread still pushes for
the older epoch answers `Stale`. The provider drops the pictures between the key frame and the
target, so the first frame it pushes is the one to show. A source starts in epoch 0.

## 5. Texture slots

A pushed `VideoFrame` lends one shared texture to the framework, named by `(pool, slot)`. The
renderer imports each pair once ([external textures](../gpu/external-textures.md)). The slot returns
through `take_released()` with the fence value the provider's GPU waits on before it writes again.

Rules for a provider:

- one shared timeline fence per slot. The renderer signals the last value it acquired plus one for
  every display frame that samples the picture, so the values of two slots must not share a fence.
- `ready_value` is higher than the `fence_value` the slot came back with.
- at most `VideoFrameQueue::kMaxSlots` slots per player; 8 is enough for the queue of 4, the picture
  on screen and the decoder.
- a new `pool` number whenever the textures are recreated.
- `visible_width` and `visible_height` when the coded size is padded (1920x1088 for 1080p H.264).

## 6. The clock

The audio device is the master ([ADR-138](../../../decisions/ADR-138-media-engine.md) section 6).
`AudioTrack` maps the frames the listener has heard since the last flush to source time through the
timestamps of the written blocks. The position is that time; it stands still while the device is
starved, and `onBuffering` follows after 0.1 s.

The pacer clock drives the position instead when there is no sound to follow: the source has no audio
track, no device could be opened, the device was lost, or the sound ended before the picture. A muted
player keeps its device running with a gain of 0, because the device is still the clock.

At each tick the scheduler takes the newest picture whose time has come. Older due ones are dropped
(`dropped_late`), early ones wait in the queue. The first picture of an epoch does not wait, so a
paused seek shows its target.

`MediaPlayer::next_wake()` is the time of the next picture or the next `onTimeUpdate`, whichever is
earlier. It is infinite for a paused, ended, failed, opening or hidden player, so those cost no
frame. A full queue stops the decoder, and a stopped audio stream lets the device sleep.

## 7. Playback rate

Only 1x (owner, 2026-12-22). Another rate would need a time-stretch that keeps the pitch.
`set_rate` refuses it with one `TESSERA_MEDIA_RATE_UNSUPPORTED` per player and the rate menu, which
would have one entry, is not shown.
