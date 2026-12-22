# Media Engine: playback on Windows

Status: implemented for local files and progressive `https` sources with sound (ADR-138 step 2,
issue [#1303](https://github.com/thnak/Tessera/issues/1303)). Verified on two AMD GPUs and an NVIDIA one; section 8 lists
what is not.

Part of [`README.md`](README.md). [`runtime.md`](runtime.md) describes the seams this implements.

## 1. Use

```cpp
tessera::app::WindowHost window(root, sheet, options, &scheduler);
tessera::app::PlatformMedia media(window);
auto behaviors = tessera::app::bind_behaviors(window, app, media.host());
```

`PlatformMedia` (`app/platform_media.hpp`, link `tessera_media_platform`) owns the platform's audio
output, a `MediaService` with the platform's provider, and the window's `WindowMedia`. The class is
the same on every platform. Where there is no provider yet, a source ends in `unsupported_format`.

For `https` sources give it a byte source over the app's HTTP client (link `tessera_appfw_media`):

```cpp
tessera::app::PlatformMedia media(
    window, {.open_url = tessera::appfw::http_media_sources(net_client, completions)});
```

The client and the completion queue must outlive it. [`samples/media-player`](../../../samples/media-player/README.md)
shows both.

## 2. Parts

| Part | Where | Job |
|---|---|---|
| Provider | `src/platform/windows/media/mf_provider.cpp` | The UI-thread side of `MediaProvider`; leaves commands for the sessions |
| Session | `mf_session.*` | The commands and results the two threads share |
| Decode loop | `decode_loop*.cpp` | One thread per open source: opens, decodes, delivers, recovers |
| Reader | `mf_reader.*`, `mf_color.*` | `IMFSourceReader` with one video and one audio stream |
| Shared pictures | `shared_pictures.*` | The NV12 textures and fences lent to the renderer |
| Decode device | `decode_device.*` | A D3D11 device per adapter, shared by the sessions |
| Byte stream | `mf_byte_stream.*` | `IMFByteStream` over a `MediaByteSource` |
| HTTP source | `src/appfw/http_media_*.cpp` | `MediaByteSource` over `HttpService` with `Range` requests |
| Audio output | `src/platform/windows/audio/` | `hal::AudioOutput` over WASAPI |

Media Foundation, D3D11, DXGI and the thread-priority library are loaded at run time. A Windows N
edition has no Media Foundation; the app still starts there, the provider is not available and says
why once.

## 3. Pictures

The source reader decodes on the GPU (DXVA) into slices of its own texture array. Each picture is
copied on the GPU, cropped to its visible size, into one of at most eight shared textures. They are
made when they are first needed. The stream's colour tags (matrix, range, primaries, transfer, chroma
siting) go with every picture; an untagged stream is BT.709 from 720 rows up and BT.601 below, and
BT.2020 when its primaries or transfer say HDR. A PQ stream's peak is its MaxCLL
(`MF_MT_MAX_LUMINANCE_LEVEL`), else its mastering display's (`MF_MT_MAX_MASTERING_LUMINANCE`). They describe the picture the reader
delivers, after a conversion of its own. A stream that changes them gets a new pool, because an import
keeps the colours it was made with. The loop queues `Signal(ready_value)`, flushes, and only then
pushes the frame ([external textures](../gpu/external-textures.md)). Where the decoder gives pictures in
CPU memory (no hardware decoder, the software adapter), the picture is uploaded into the same textures.

**The form of a picture is the renderer's choice.** `PlatformMediaConfig::texture_caps` hands the provider
the capabilities of the window's device. A driver that takes an NV12 texture as it is gets one. One that
does not (Vulkan on NVIDIA, and on Intel until it is tried;
[external textures](../gpu/external-textures.md) section 3.1) gets the luma and the chroma as two textures:
the picture is copied once more, by a small compute shader (`plane_splitter.cpp`), because a decoder's own
texture cannot be read by one. The shader is compiled by the `fxc` of the Windows SDK when Tessera is
built; without it CMake warns, and video ends in `decode_failed` on such a device.

A 10-bit stream (HEVC Main 10, VP9 and AV1 with 10 bits) is delivered as P010 when the renderer imports
it, so none of its bits is lost before the tone mapping. The stream is known by its profile, or by an HDR
transfer when the container names no profile.

A phone held upright stores its pictures lying on their side and writes the turn into the file
(`MF_MT_VIDEO_ROTATION`: 90, 180 or 270 degrees). The textures stay as they were decoded; the turn goes
with every picture and the renderer turns the quad ([`runtime.md`](runtime.md) section 5). The size the
player reports is the upright one. Where a 10-bit stream has to become NV12 it goes through the video processor, and
that one turns the pictures itself without saying so; the reader looks whether it is there.

Before it writes a slot again the thread waits for the renderer's fence, at most half a second. A
renderer that never signals costs one pool: the loop makes a new one, and the old textures go when their
last slot is back.

The device must be on the adapter the window draws with. `PlatformMedia` asks the window for its
device's capabilities, the adapter among them, whenever the provider needs it, so a window that comes back on another GPU gets its next pictures
from there. The decoder then starts again at the current position. A removed device (`DXGI_ERROR_DEVICE_REMOVED`)
takes the same path, three times in a row at most before it is a `decode_failed`.

## 4. Seeks

A seek starts an epoch. The reader goes to the key frame before the target; pictures and sound before
the target are dropped, and the first picture that ends after it is the first one delivered. A seek to
the end shows the last picture.

The sound of a new epoch waits until the picture queue is full. The sound starts the clock, and a
long way from the key frame, or a server that takes its time, would otherwise make the first pictures
late.

## 5. Sound

The reader gives float samples at the rate and with the channels of the source. The audio engine of
Windows converts them to the device format. The stream is shared-mode and event driven. Its clock is
the device position, so it leaves out what is still in the buffers; the delay of a Bluetooth headset
behind the driver is not known to it.

- **The default device changes, or the one in use goes away.** The system's notification
  (`IMMNotificationClient`) wakes the stream's thread. The stream is lost at once, the picture goes on
  on the pacer clock, and the sound joins about a quarter of a second after the next device is open
  ([`runtime.md`](runtime.md) section 6). Nobody has to press Play.
- **There is no device.** The thread tries for one second, because Windows needs a moment to name the
  next default device, and then sleeps without a timer until the system announces one.
- **Paused, ended or starved.** The device is stopped and its thread sleeps. A change of the device does
  not wake a paused stream; it opens the new one when it is started.

Not followed: a device another application holds exclusively, and a restart of the Windows audio
service. Neither is announced; the next `play()` or seek tries again.

## 6. Network

Media Foundation's own network code is not used. The byte stream reads blocks of 512 KiB through the app's
`HttpService`, so TLS, redirects, cleartext and timeouts follow
[networking-v1](../../specs/networking-v1.md). It keeps 12 blocks and asks for three ahead. A dropped
connection, a timeout or a 5xx is tried twice more, then the source fails with `network`; 404 is
`source_not_found`, 401 and 403 are `permission_denied`. A file that changes on the server while it plays
fails instead of mixing the two (`If-Range`). A server without `Range` support is played from memory up to
16 MiB.

## 7. Formats

`can_decode` answers from a table, because it runs on the UI thread. H.264, AAC and MP3 are `Probably`:
every edition but N has them. HEVC, VP8/VP9, AV1, Opus and FLAC, and the WebM and Matroska containers, are
`Maybe`: they depend on the Windows version and on installed extensions, and the open tells. Not applied
yet: pixels that are not square, and a mirrored picture.

## 8. Checks

| Test | What it does |
|---|---|
| `audio_stream_queue` | The portable half of the audio output, on every platform |
| `appfw_http_media_source` | Blocks, retries and refusals, without a thread |
| `media_foundation_support` | The `can_decode` table |
| `wasapi_output` | A quiet tone on the default device: clock, starve, stop, flush, an announced device change, no device and back |
| `media_foundation_decode` | A generated H.264 + AAC clip on every adapter: picture numbers, times, sound, seeks, errors |
| `media_deep` | A 10-bit HEVC clip, SDR and PQ, for renderers that take P010 or NV12, whole or split: the form, the picture numbers, the 10 bits, the tags |
| `media_rotation` | Clips with the display matrix of a phone, all four turns: hardware and CPU decoder, with and without the video processor |
| `media_network` | The same clip over an in-memory HTTP server |
| `media_playback` | The clip through `MediaPlayer` in real time with sound: pace, end, pause, seek, loop, the audio device pulled and plugged in |
| `media_window` | A `Video` in a window, its picture in the presented frame, before and after an injected device loss, and turned clips |
| `media_player_demo_auto` | The sample, by clicks on its controls |

The clips are written by the system's own encoders when the test runs. The tests skip on a machine without
the codecs, and play without sound on one without an audio device.

The tests pull the audio device in software. To check the system's notification by hand, run
`media_player_demo clip.mp4 --play` with a long clip and unplug the headphones, plug them in again,
choose another output in the Windows sound settings, and disable the last one.

**Not verified:** a device unplugged by hand, a clip from a real phone, Intel drivers, a real GPU reset, HEVC beyond short generated 10-bit clips, VP9, AV1, an HDR stream with luminance metadata, HE-AAC, more than two
channels, a Windows N edition.
