# GPU pixel-format conversion and debayer

Part of [`README.md`](README.md). Status: implemented for SPIR-V backends (issue #1836). Code:
[`frame_converter.hpp`](../../../include/tessera/frames/frame_converter.hpp),
[`frame_convert.comp`](../../../src/frames/shaders/frame_convert.comp). Tests: `frames_convert` (null
device) and `frame_convert_vulkan` (lavapipe, against a CPU reference).

## 1. What a frame declares

`ImageDesc` ([`image.hpp`](../../../include/tessera/frames/image.hpp) with [`sensor.hpp`](../../../include/tessera/frames/sensor.hpp)) names the layout;
nothing is guessed.

| Formats | Also declared |
|---|---|
| `Gray8`, `Gray16`, `Bayer8`, `Bayer16` | `sensor`: bit depth (8 to 16), pattern (RGGB, BGGR, GRBG, GBRG), packing (LSB or MSB aligned, PFNC packed 10/12), black and white level |
| `Rgb8`, `Bgr8`, `Rgba8`, `Bgra8` | nothing |
| `Nv12`, `Yuy2` | `color`: BT.601, 709 or 2020, limited or full range, chroma siting (as [external textures](external-textures.md)) |

MIPI CSI-2 packing is not among them.

## 2. The pass

The CPU copies the source bytes into a storage buffer (no pixel is read or rewritten), a compute
pass writes RGBA8 into a second buffer, and `copy_buffer_to_texture` moves it into the texture in the
same command list. A buffer is at most 128 MiB, the smallest binding limit a Vulkan device may
report, so a larger image is converted in horizontal bands: one input buffer and pipeline per band,
with one halo row for Bayer and chroma, and one output buffer reused between bands. A 100 MP
Bayer16 frame is four bands.

- Demosaic is bilinear; a missing colour is the rounded mean of its neighbours of that colour. The
  edges reflect about the edge sample.
- Levels apply after demosaic: `low` to black, `high` to white, rounded. `DisplaySettings` replaces
  them with a window and can add a 4096-entry table (one byte of each entry per channel). Grey and
  Bayer arithmetic is integer, so every device gives the same bytes.
- YUV uses the `gpu::yuv_to_rgb` rows and bilinear chroma; it can differ by one level between devices.

## 3. Using it

- `conversion_support(device, desc, settings)` is the capability query: `NoCompute`, `NoKernel`
  (WebGPU, D3D, Metal: no WGSL, HLSL or MSL kernel is written), `BadImage`, `UnsupportedColor`
  (PQ, HLG), `UnsupportedSettings`, `TooLarge`.
- `StreamingUploader` and `TextureSink` use it for every format with no byte-for-byte texture, and
  for grey with a window or table (`UploadConfig::display`).
- `FrameConverter::add_pass` declares it in a [frame graph](frame-graph.md) as a compute pass that
  writes the texture.

The texture is bounded by `maxImageDimension2D`; larger images are issue #1835.
