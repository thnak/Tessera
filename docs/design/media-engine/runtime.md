# Media Engine: runtime and provider seams

Status: implemented for progressive playback (ADR-138 steps 1 and 2; issues [#1301](https://github.com/thnak/Tessera/issues/1301),
[#1302](https://github.com/thnak/Tessera/issues/1302) and
[#1303](https://github.com/thnak/Tessera/issues/1303)). Windows has a provider and an audio device
([`windows.md`](windows.md)), Linux a provider without an audio device ([`linux.md`](linux.md)); the other
platforms have none yet.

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
| `MediaHost` | `media_host.hpp` | What a window lends to its scene: device, wake, fullscreen, chrome words |
| `MediaBinding` | `media_binding.hpp` | One `Video` or `AudioPlayer` of a component: player, surface, chrome, events |
| `WindowMedia` | `app/window_media.hpp` | Connects a `MediaService` to a `WindowHost` |
| `PlatformMedia` | `app/platform_media.hpp` | All of the above with the platform's provider and audio device |

Two fakes make all of it deterministic: `FakeMediaProvider` (its `pump()` is the decode thread) and
`hal::ManualAudioOutput` (its `advance()` is the device clock).

## 2. Capability states

A provider is **installed** once registered, **available** when `MediaProvider::availability()` says
the platform can run it, and **usable** when the governor would grant a decoder now. An unavailable
provider is reported once (`TESSERA_MEDIA_PROVIDER_UNAVAILABLE`) and never asked again.
`can_decode` is the best answer of the available providers; the answer for a declared type is cached (once every provider says its answers are final).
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

A provider without shared textures puts the picture in system memory instead (`VideoFrame::pixels`,
upright RGBA8, kept alive by the frame); the surface uploads it into one texture of its own, and the
rest of this section does not apply to it. Otherwise a pushed `VideoFrame` lends one shared texture to the framework, named by `(pool, slot)`. The
renderer imports each pair once ([external textures](../gpu/external-textures.md)). The slot returns
through `take_released()` with the fence value the provider's GPU waits on before it writes again.

Rules for a provider:

- one shared timeline fence per slot. Every quad that samples the picture waits for the last value on
  that fence and signals one more, so two slots must not share a fence.
- `ready_value` is higher than the `fence_value` the slot came back with.
- at most `VideoFrameQueue::kMaxSlots` slots per player; 8 is enough for the queue of 4, the picture
  on screen and the decoder.
- a new `pool` number whenever the textures are recreated.
- `visible_width` and `visible_height` when the coded size is padded (1920x1088 for 1080p H.264).
- `turn` when the stream says that its pictures lie on their side. The texture and its sizes stay as
  decoded; `MediaInfo::width` and `height` are the upright picture's. The surface fits the upright shape
  and `Batched2DRenderer::push_external_texture` turns the texture coordinates, so a turn costs nothing.

On Windows the textures are `ID3D11Texture2D` with `SHARED | SHARED_NTHANDLE`, no keyed mutex and
`ArraySize` 1: a decoder's array slice is copied into them on the GPU. The renderer's
`external_texture_caps()` say on which adapter the D3D11 device must be (`adapter_luid`) and whether NV12
and P010 pictures are one texture or two (`imports(format, split)`). Queue `Signal(ready_value)` and `Flush`
before pushing the frame: once the renderer's own signal of the next value is queued, D3D11 rejects
the lower one. The GPU need not have finished the write.

## 6. The clock

The audio device is the master ([ADR-138](../../../decisions/ADR-138-media-engine.md) section 6).
`AudioTrack` maps the frames the listener has heard since the last flush to source time through the
timestamps of the written blocks. The position is that time; it stands still while the device is
starved, and `onBuffering` follows after 0.1 s.

The pacer clock drives the position instead when there is no sound to follow: the source has no audio
track, no device could be opened, the device was lost, or the sound ended before the picture. A muted
player keeps its device running with a gain of 0, because the device is still the clock.
`AudioTrack::playing()` tells the provider whether the device takes sound: a paused one takes none and
starting it notifies.

**A lost device comes back by itself.** `AudioStream::lost()` turns true as soon as the endpoint is gone
or is no longer the default one, and the pacer clock takes over within a tick.

1. *Silent.* The track takes blocks up to a little past the position and drops them, so the provider
   needs to know nothing and stays where the picture is. Each tick of the playing player asks the stream
   to `recover()`, which costs a lock; no tick is added for it. The backend hears of a new endpoint from
   the system and never polls.
2. *Joining.* The recovered device plays silence while the pacer clock counts on. The player ticks every
   50 ms until the device's own clock has run for 20 ms.
3. *Attached.* That tick notes which source time the device is at. The next blocks are cut, or silence is
   put before them, so that each sample is heard at its time. The device is the clock again.

The position neither stops nor jumps, there is no seek and no event. A source without a device for a
second logs `TESSERA_MEDIA_AUDIO_DEVICE_LOST` once. A paused player does nothing until it plays.

When not even a stream could be opened, the provider skips the sound (`AudioTrack::discarding()`), the
next `play()` tries again, and the provider sees a new epoch. A backend that can `recover()` never
answers that way for a missing device.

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

## 8. In a scene

A silent looping video at the top of a page is TSX and two lines of C++:

```tsx
<video className="hero" src="clips/teaser.mp4" autoPlay muted loop playsInline />
```

```cpp
tessera::app::PlatformMedia media(window);
runtime.run(window, app, 0, media.host()); // or bind_behaviors(window, app, media.host())
```

`tessera_add_app` links the media libraries. `src` is a path the process can open (relative to its
working directory) and is not packed into the asset bundle, so the app ships the file. The surface
takes the CSS box and keeps 16:9, then the clip's own ratio, when only the width is set. Without
`controls` the chrome is hidden; the controls, poster and error take their look from
`packages/tessera-ui/media.css`, which the app loads with its sheets. On Linux the first open after
a GStreamer install can take a second or more while the plugin registry is built.

With the platform's own codecs, `app::PlatformMedia media(window)` replaces the service, the provider
and `WindowMedia` ([`windows.md`](windows.md) section 1). With other providers:

```cpp
tessera::ui::media::MediaService service({.audio = &audio_output});
(void)service.add_provider("my-provider", std::move(provider));
tessera::app::WindowHost window(root, sheet, options, &scheduler);
tessera::app::WindowMedia media(window, service);
auto behaviors = tessera::app::bind_behaviors(window, app, media.host());
```

A generated component owns one `MediaBinding` per `Video` or `AudioPlayer` and drives it through the
behavior seam ([behavior hooks](../../specs/behavior-hooks-v1.md) section 9), so nested components and
list items forward it like any behavior:

- `build()` makes the parts of section 8 of the component contract as scene nodes under the
  element. `apply_state()` writes every prop each time; only a changed value does something.
- `attach_behaviors` creates the player from `Services::media`. A window without a `MediaHost` shows
  the poster and an error, and reports `unsupported_format` once.
- `tick_behaviors` runs the player, takes the picture, updates the chrome and then runs the
  handlers. Handlers run nowhere else: a press on the chrome or a prop that changed asks for a tick
  at once.
- The deadline of a binding is the player's `next_wake()`. A wake from a decode thread sets a flag in
  the `MediaHost` and ends the window's park; the flag makes the next deadline query answer "now".
- A conditional branch is built before it is shown. Its player is created by the first tick that finds
  the element under the window's root, so nothing opens or decodes for a branch nobody sees. A
  branch taken out of the tree closes its player; when it comes back, playback starts over.
- A binding whose nodes are gone (a removed branch) closes its player from the destructor of its
  first node. A parked or hidden element hides the player: a video stops, sound goes on.

**Controlled props.** With `playing` the chrome only asks: `onPlayingChange` runs and the player
follows when the prop comes back. `onPlayingChange` reports each change the application did not make
itself, once. A `position` that equals the last one reported is not a seek, so
`position={t} onTimeUpdate={e => setT(e.position)}` plays on.

**The surface.** `MediaHost` is a paint hook. The surface draws one `TextureDraw` whose `external` is
the surface itself, not a texture: the paint cache replays it and gets the picture of that moment. It
is imported once per slot, waited for and released around each recorded quad, and marked for repaint
only when the picture changed. The renderer half is
`Batched2DRenderer::push_external_texture`; a renderer without it draws nothing. `WindowMedia` takes
the device from `WindowHost::video_device()`, which also gives the renderer its NV12 program.

The chrome icons are five small SVG documents (`vector/tmed/*.svg`) that codegen adds to the asset
bundle of a module with a media element.

**Device loss.** Paint hooks get `on_device_lost()` before the recovery starts. The surface drops its
imports there and the poster shows until a picture is imported on the recovered device. A device that
cannot sample the decoder's format keeps the poster, with one `TESSERA_MEDIA_PICTURE_UNSUPPORTED`.
