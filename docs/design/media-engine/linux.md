# Playback on Linux (issue #1303)

Video and audio decoding through the GStreamer the user installed. The component contract is
[`media-components-v1.md`](../../specs/media-components-v1.md), the seams are
[`runtime.md`](runtime.md), and the decision is [ADR-138](../../../decisions/ADR-138-media-engine.md)
sections 2 and 3. `app::PlatformMedia` registers the provider (`gstreamer`) as it does on Windows.

**Not yet:** Linux has no `hal::AudioOutput`, so sources play **without sound**, on the pacer clock.

## 1. Loaded, never linked

GStreamer and GLib are LGPL. The build takes types and signatures from their headers and loads
`libglib-2.0.so.0`, `libgobject-2.0.so.0`, `libgstreamer-1.0.so.0` and `libgstapp-1.0.so.0` with
`dlopen`; no link line names them. Without the headers (`gstreamer-1.0` and `gstreamer-app-1.0`
through pkg-config), or with `-DTESSERA_ENABLE_GSTREAMER=OFF`, the build has no Linux provider.
Without the libraries at run time the provider is installed but unavailable: `can_decode` answers
`no`, with one diagnostic.

An application's package declares what it needs: the core libraries, the `base` and `good` plugin
sets, and `libav` or `va` (or another decoder plugin) for H.264 and AAC.

## 2. Threads

The UI thread only leaves commands. Each open source has one decode thread, which drives the
pipeline; GStreamer's streaming threads only wake it. `gst_init` and the plugin scan run once, on a
provider thread, because a first scan can take seconds. Until it is done `can_decode` answers at most
`maybe`, and the registry does not remember the answer.

## 3. Pipeline

`filesrc` or `appsrc` into `decodebin`, then one `appsink` for the first video and the first audio
track. An `appsink` holds one sample and the `queue` in front of it a bounded amount, so a player that
takes nothing stops GStreamer's threads: a paused or hidden player costs no CPU.

- **Pictures** are RGBA in system memory (`VideoFrame::pixels`); the surface uploads them into a
  texture. `videoflip` turns a phone's picture upright. Zero-copy dma-buf import waits for the Linux
  slice of the external texture import (#1302).
- **Sound** is interleaved float in the rate and channel count the open announced.
- **Seeks** are flushing and accurate. A seek to the end shows the last picture.
- **`preload="metadata"`** stops `decodebin` in front of the decoders.
- **`https` sources** are pulled through the app's `MediaByteSource` by an `appsrc` in random-access
  mode. `decodebin` may not add adaptive or network demuxers: they fetch with GStreamer's own HTTP
  stack.

## 4. Limits

No pixel aspect ratio, no tone mapping of HDR (the pictures are converted to 8-bit RGBA on the CPU),
one audio track.

## 5. Checks

| Test | What it does |
|---|---|
| `gstreamer_support` | The `can_decode` table, on every platform |
| `gstreamer_playback` | A generated Motion-JPEG + PCM clip: pictures, times, sound, seeks, the metadata open, rotation, a byte source, errors, `MediaPlayer` to the end. Skips without GStreamer or a plugin |

**Not verified:** H.264 and AAC in a test, VA-API, a distribution without the `good` plugins, a window.
