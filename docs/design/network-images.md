# Network images

Status: implemented (#1300). How an `Image` whose source is an `https://` URL is fetched, cached,
bounded and painted. The normative prop rules are in [`jsx-subset-v1-jsx.md`](../specs/jsx-subset-v1-jsx.md)
section 11.1 and [`elements-other.md`](../specs/jsx-intrinsics-v1/elements-other.md) section 1; the
transport rules are [`networking-v1.md`](../specs/networking-v1.md); the decode limits are
[`resources.md`](resources.md) section 2.1. This note explains the pieces and why they are shaped so.

## 1. The scheme decides

One rule, applied at build time to a literal and at run time to everything else
(`include/tessera/ui/paint/image_src.hpp`, mirrored in `src/compiler/codegen/src/media/emit_image_remote.cpp`):

| Value | Kind | Result |
| --- | --- | --- |
| no scheme (`images/a.png`) | asset | looked up in the embedded bundle |
| `https://host/...` | network | fetched through `NetImageLoader` |
| `http:`, `file:`, `data:`, `blob:`, `//host`, a drive path | rejected | build error for a literal; a failed source (next candidate, then `onError`) at run time |

A dynamic `src` (an expression) is applied by the generated `apply_state` through
`paint::apply_image_src`, which runs the same classification, so a value that arrives from state or a
prop can never reach the network with another scheme. `srcSet` and `<picture>` candidates may be URLs
too; each candidate is one source of the fallback chain (#1299 decision 5).

## 2. Layers

| Layer | Type | File |
| --- | --- | --- |
| paint seam | `RemoteImageSource`, `RemoteImageHandle`, `RemoteImageView` | `include/tessera/ui/paint/remote_image.hpp` |
| node side | `RemoteImageBinding`, `bind_remote_image`, `apply_image_src` | `include/tessera/ui/paint/remote_image_binding.hpp` |
| sink | `Batched2DSink::draw_image` pending/ready/failed, placeholder | `src/ui/paint/paint_sink_image.cpp` |
| loader | `appfw::NetImageLoader` (`tessera_appfw_net_image`) | `include/tessera/appfw/net_image_loader.hpp` |
| disk entry | `NetImageEntry` codec, cache name, `no-store` | `include/tessera/appfw/net_image_entry.hpp` |
| app host | `appfw::NetImageHost` (lazy stack), installed by `app::WindowDevice` | `include/tessera/appfw/net_image_host.hpp` |

The paint layer knows no HTTP: it asks for encoded bytes and gets `pending`, `ready` (a borrowed span)
or `failed`. The loader knows no nodes: it hands out leases. Decoding stays in the sink's
`ImageDecodeCache` (content hash x `DecodeTarget`, under its byte budget), so a URL and an asset with
the same bytes share one raster and the memory bound on decoded pixels is the one that already
exists.

## 3. A load, step by step

1. The node is built. Its payload gets a `RemoteImageBinding` (one per node, shared by payload copies,
   holding at most 9 leases: the `src` plus 8 candidates). An eager image acquires its lease now; a
   `loading="lazy"` one waits.
2. The paint pass reaches the node (only nodes inside the cull rect are visited, which is what "near
   the viewport" means here; a `VirtualList` item exists only inside its window, so it is lazy by
   construction). The sink resolves the URL through the binding, which acquires the lease if it has
   none: the lazy fetch starts here.
3. `acquire` finds or creates the URL's record (dedup: one load per URL). A new record reads the disk
   cache on the cache's I/O executor; a miss sends a GET through the `HttpService`.
4. While nothing is ready the sink draws the placeholder (an embedded asset, else a colour, else
   nothing) and reports nothing. The walk of the source chain stops at a pending candidate, so a slow
   first choice is never replaced by a later one just because it is slow.
5. The completion arrives on the UI thread's completion drain. The loader stores the bytes and tells
   every waiter; the binding marks its node `Paint | Render` dirty, which is what wakes a
   render-on-demand host. A node that draws a network image is never kept by the per-node paint
   cache, and a subtree holding one is walked instead of replayed (its list is a tombstone): the
   image resolves through the node's handle at draw time, and the recorded op has no room for the
   handle inside the `PaintOp` size budget.
6. The next paint decodes the bytes (`ImageDecodeCache::acquire`), draws them and reports `onLoad`. A
   failure walks to the next candidate; an exhausted chain reports `onError` once and keeps the
   placeholder.

## 4. Before anything is decoded

A response becomes bytes only after three checks, in this order: the body cap
(`max_response_bytes`, enforced by the transport, `too_large`); the signature (PNG, JPEG or WebP by
magic bytes, never `Content-Type`, `bad_format`); the declared dimensions from a header probe against
`ImageLimits` (`limit`). A status other than 200 is `http_status`. The signature/probe path is the
built-in provider of the open image decoder registry ([`image-decoders.md`](image-decoders.md));
decode itself still goes through `ImageDecodeCache` and re-applies the framework limits.

## 5. Caches and bounds

| Store | Holds | Bound | Eviction |
| --- | --- | --- | --- |
| `ImageDecodeCache` | decoded RGBA rasters | entries and bytes (64 / 32 MiB per window group) | LRU |
| loader memory | encoded bytes | unheld bytes ≤ `max_memory_bytes` (16 MiB) | LRU among URLs no node holds |
| disk (`CacheStore`) | encoded bytes + `ETag` + `Last-Modified` | 64 MiB, 2048 entries | LRU (logical tick) |

The disk cache lives in the app's cache directory (`net_image_cache_config(cache_root)` puts it under
`<cache>/images`), so the OS may clear it. A disk hit is served at once and then revalidated with a
conditional GET (`If-None-Match`, `If-Modified-Since`): `304` keeps the bytes, `200` replaces them and
bumps the record's generation (the node repaints). `Cache-Control: no-store` is never written and
drops an earlier entry. A full disk or a write error is a counter (`disk_write_failures`); a corrupt
entry (checksum or entry codec) is removed and the image fetched again.

## 6. Cancellation, offline, privacy

- **Cancellation.** A node that leaves the tree detaches its binding (`NodeMetadata`'s destructor, or
  a payload replaced by one without the handle); the binding releases its leases, and the last release
  of an unfinished load cancels the disk read and the request through their tokens and
  `NetClient::cancel`. A late completion carries the record's epoch and is dropped.
- **Offline.** A disk hit renders without the network; its failed revalidation is counted as
  `stale_served`, not shown. A miss fails fast with the transport's `NetErrorKind::offline`.
- **Privacy.** No cookie is sent (V1 has no cookie jar), no `Authorization` is added, and every URL in
  a diagnostic goes through `redacted_url`.

## 7. Wiring an app

**Nothing to wire.** The window device (`app::WindowDevice`, and so every `WindowHost`) installs an
`appfw::NetImageHost` as the UI thread's `RemoteImageSource` when none is installed
(`include/tessera/appfw/net_image_host.hpp`, `src/app/window_net_images.cpp`). The host is lazy:

- **Construction** stores the device's clock and timers and a queue provider. It creates no thread,
  socket, file or wake source, so an app without a network image idles at zero presents exactly as
  before.
- **The first `acquire`** builds the stack once: the platform `NetTransport` (libcurl on Linux,
  WinHTTP on Windows; none means every network image fails with `onError`), a one-worker
  `WorkerIoExecutor`, a `NetClient`, the disk `CacheStore` and the `NetImageLoader`. Completions
  go to the queue the loop already drains (an app's own, attached before the first image), or to a
  queue the device then creates, attaches and joins to its wake.
- **The cache directory** is `WindowDeviceOptions::image_cache_directory`, else
  `platform_cache_root(app_name)`: `%LOCALAPPDATA%/<app>` on Windows, `$XDG_CACHE_HOME/<app>` or
  `$HOME/.cache/<app>` elsewhere, with the single-window host's title as the app name; the entries go
  in its `images` subdirectory, which the executor creates (never the UI thread). No cache base means
  memory only.
- **Opting out:** `WindowDeviceOptions::network_images = false`, or install a source first.

Generated code binds to the *ambient* source (`bind_remote_image` and `apply_image_src` with no
source argument): a binding adopts `RemoteImageSource::current()` at its first fetch, so an image
built before the window exists starts loading at its first paint. When the device is destroyed
before the scene (the order a generated `main` has), the host uninstalls itself and an ambient
binding forgets its leases instead of calling a freed object. Tests and composition roots that own
their loader still install it themselves:

```cpp
tessera::appfw::NetClient net(config, transport, io, completions, timers, clock);
tessera::appfw::CacheStore disk(tessera::appfw::net_image_cache_config(cache_dir), io, files);
tessera::appfw::NetImageLoader images({}, net, &disk);
tessera::ui::paint::ScopedRemoteImageSource install(&images); // the device then installs nothing
```

A source passed explicitly to `bind_remote_image` must outlive the scene. Without any source every
network image fails with `no_source` and falls through its chain. Tests install a scripted source or
a `NetImageLoader` over `FakeNet` and `FakeFileSystem`; `appfw_net_image_host` covers the lazy
host. See [`testing-your-app.md`](../guides/testing-your-app.md) section "Network images".

## 8. Not in V1

Progressive decode, `stale-while-revalidate`/`max-age` freshness (every disk hit revalidates once per
process), request priorities, a prefetch API, cookies and authenticated image requests.
