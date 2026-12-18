# Image decoders

Status: implemented for issue #1791 slices 1-6 (open registry, framework limits, orientation/ICC,
animated sequences with the shared scheduler, frame-processor contract note, runtime capability
report). The normative decoder/processor decisions are [ADR-138](../../decisions/ADR-138-media-engine.md)
section 8; this note explains the shapes and the deliberate gaps. Resource limits and the
build-time per-target table are in [resources.md](resources.md) section 2.2 and
[`image_capabilities.hpp`](../../include/tessera/compiler/image_capabilities.hpp) (#1299/#1359).

## 1. Registry and providers

`include/tessera/rendering/image/image_decoder.hpp` defines the build-time add-on contract
(ADR-082; no runtime plugin ABI in V1):

- `IImageDecoder::capabilities()` returns the provider's identity, informational licence string,
  fixed-capacity masked signatures, provider maximum dimensions and `supports_animation`/`supports_hdr`.
- `probe(head)` reads headers only and returns declared `ImageInfo` (dimensions, format, frame
  count when known, animated/HDR flags).
- `decode(input, target, cancel)` returns one straight-alpha RGBA8 `DecodedImage`.
- `decode_sequence(input, target, cancel)` returns a `FrameSequence`; its default is
  `unsupported_format`.

`ImageDecoderRegistry` (`image_decoder_registry.hpp`) owns providers. The built-in provider
(`make_stb_image_decoder()`) is registered by default and claims PNG, JPEG and WebP by signature
(stb_image, libjpeg-turbo scaled IDCT, libwebp); it never looks at `Content-Type`. Registration is
deterministic: a new provider whose signature overlaps an existing claim is rejected, and the first
matching provider wins. A provider exception becomes `ImageError::malformed` at the boundary; the
new `ImageError::cancelled` value is returned when the caller's `CancellationToken` fires.

`decode_image()` and `probe_image_size()` remain the compatibility entry points and delegate to the
built-in registry, so existing assets decode byte-identically. `ImageDecodeCache` and the network
image path keep calling those entry points.

## 2. Framework-enforced limits (no trusted provider)

The registry, not the provider, owns `ImageLimits`:

1. Rejects empty input/zero limits (`invalid_argument`) and encoded bytes over
   `max_input_bytes` (`input_too_large`) before any provider runs.
2. Selects a provider by signature (`unsupported_format` when none claims it), calls `probe()` and
   applies `max_width`, `max_height`, `max_pixels` and `max_frames` to the declared dimensions and
   frame count (`limit_exceeded`), plus any provider maximum dimensions.
3. Calls `decode()`, then re-applies the limits to the decoded raster and source dimensions and
   checks the provider output is internally consistent: nonzero dims, exact `width*height*4` RGBA
   buffer, `source_width/height` equal to the probe, and no enlargement past the source
   (`malformed` or `limit_exceeded`). A lying fake provider is stopped here.
4. `decode_sequence()` does the same per frame and caps the frame count by `max_frames` and the
   cumulative decoded bytes by `max_sequence_bytes` (new `ImageLimits` fields, default 256 frames
   and 64 MiB).

`cancelled` is checked before provider selection, after probe and around the provider call.

## 3. Pixel-changing metadata stages

`include/tessera/rendering/image/image_metadata.hpp` exposes the container scan and the explicit
stages, applied by the registry after the provider returns pixels:

- **Scan.** Bounded chunk/segment walking (no pixel decode, no throws): EXIF orientation (tag
  0x0112 in JPEG APP1, PNG `eXIf`, WebP `EXIF`), ICC presence/extraction (JPEG APP2 `ICC_PROFILE`
  chunks reassembled by sequence number, PNG `iCCP` inflated through the vendored stb zlib decoder,
  WebP `ICCP`) and the Ultra HDR marker (`hdrgm:` in JPEG/WebP XMP). Malformed metadata falls back
  to defaults. ICC extraction is capped at 4 MiB.
- **Orientation.** `apply_orientation()` maps all eight EXIF values as a pure RGBA8 permutation.
  Values 5-8 swap width/height and `source_width/source_height`. The registry swaps the
  `DecodeTarget` passed to the provider for axis-swapping orientations so the reduced raster still
  matches the display box, and re-applies limits to the oriented raster.
- **ICC -> sRGB.** `apply_icc_to_srgb()` parses matrix/TRC RGB ICC profiles (`rXYZ/gXYZ/bXYZ`,
  `curv`/`para` TRC) and converts through PCS XYZ with Bradford D50->D65 adaptation and the sRGB
  transfer curve (4096-entry encode LUT); alpha and metadata are preserved. LUT/CMYK/Lab profiles
  are `unsupported_format`; malformed profiles are `malformed`. An embedded profile the registry
  cannot convert is ignored so authored pixels still load.
- **HDR gain map.** Presence is reported in `ImageInfo::metadata.has_hdr_gain_map` (and
  `read_image_metadata`), but gain-map tone mapping is an explicit deferred stage: the framework
  never tone-maps implicitly.

`ImageInfo.metadata` (from `probe()`) carries the parsed `ImageMetadata`; sequence frames receive
the same orientation/ICC stages and the sequence canvas dimensions are the oriented source dims.

## 4. Animated sequences and the shared scheduler

`FrameSequence` holds `ImageFrame`s with per-frame RGBA8 pixels and millisecond durations;
`loop_count == 0` means infinite. The built-in provider decodes animated WebP through libwebp's
demuxer (composed canvas per frame, demuxed durations, loop count); a still WebP is a one-frame
sequence and PNG/JPEG keep `unsupported_format`. GIF, APNG and AVIF sequences require platform or
add-on providers (no bundled decoder).

Playback uses the shared `runtime::FrameScheduler` (`include/tessera/runtime/frame_scheduler.hpp`,
deterministic with `ManualClock`), not a media session: a millisecond timeline, infinite/finite
loops, late advances landing on the correct frame/loop, `play/pause/stop`, and zero durations
normalised to 1 ms so hostile input cannot create a zero-time loop. `ImageAnimationPlayer`
(`image_animation.hpp`) drives the sequence's frames through the scheduler, holds the last frame
after a finite loop count and exposes the next absolute deadline. Media pipelines will use the same
scheduler.

## 5. Frame processors and ML

The shared still-image/video frame-processor contract is specified in
[`media-engine/frame-processors.md`](media-engine/frame-processors.md): one contract for both, with
temporal nodes declaring a sequence requirement and rejected for a still. The framework bundles no
ML runtime (ADR-138 section 7); ML nodes remain optional developer services. Orientation and ICC
conversion are the first concrete non-temporal processing stages above.

## 6. Capabilities and licensing

`ImageDecoderRegistry::capabilities()` returns the runtime snapshot (PNG/JPEG/WebP, animated, HDR,
decoder count). `image_target_decoders_from_runtime(target, report)` in
`tessera/compiler/image_capabilities.hpp` maps that snapshot into the #1359 per-target table row;
the image registry tests assert the default registry matches the static `kImageTargetDecoders` rows
for `linux` and `windows`. Tooling with platform/add-on decoders can build rows from their live
report instead of editing the table.

Licensing follows ADR-138 section 8.6: the framework bundles no AVIF, HEIC or JXL decoder. Those
arrive from platform decoders (WIC, ImageIO, Android `ImageDecoder`) or developer add-ons; provider
metadata carries the licence for information only.

## 7. Known gaps

- Built-in animation is WebP only; GIF/APNG/AVIF sequences need providers.
- PNG `iCCP` is expanded, but PNG `cICP`/HDR chunks are not tone-mapped; HDR gain-map tone mapping
  is deferred (detection only).
- ICC conversion covers matrix/TRC RGB profiles only (not LUT-based profiles or CMYK).
- `ImageDecodeCache` still has one built-in registry configuration (it has no custom-registry
  constructor yet); network image acceptance still uses the signature/dimension checks before the
  decode cache.
