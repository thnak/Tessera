// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>

// The seam between a network `Image` and whatever fetches its bytes (#1300). The paint layer knows
// nothing about HTTP, caches or threads: it asks a `RemoteImageSource` for the encoded bytes of an
// `https://` URL and gets one of three answers, `pending`, `ready` (a borrowed span) or `failed`.
// `appfw::NetImageLoader` (include/tessera/appfw/net_image_loader.hpp) is the production source: a
// NetClient fetch off the UI thread, a bounded memory and disk cache, revalidation and dedup. Tests
// use a scripted source. Decoding stays where it always was, in the sink's `ImageDecodeCache`.
//
// **Leases.** Interest is a lease: `acquire` registers a waiter for a URL and starts (or joins) the
// load, `release` drops it, and a load whose last lease is released before it finished is
// cancelled through its token. A node holds its leases through a `RemoteImageHandle` that the node
// detaches when it leaves the tree, which is how "a request whose node leaves the tree is
// cancelled" is enforced without the source knowing about nodes.
//
// **Threading.** Everything here runs on the UI thread. A source delivers its changes by calling
// `RemoteImageWaiter::on_remote_image_changed` from the completion-queue drain, never from the
// paint pass and never from a worker.
namespace tessera::ui::paint {

enum class RemoteImageState : std::uint8_t {
    idle = 0, // no lease (a detached handle, or no source installed)
    pending,  // a lease exists and no bytes are available yet
    ready,    // `bytes` holds the encoded image
    failed,   // the load ended without usable bytes; `failure` says why
};

// Why a remote source failed, for diagnostics and tests. A failed source is a failed candidate: the
// sink walks to the next one and reports `onError` only when the chain is exhausted.
enum class RemoteImageFailure : std::uint8_t {
    none = 0,
    rejected,    // not an `https://` URL (the scheme rule, image_src.hpp)
    no_source,   // no `RemoteImageSource` is installed in this app
    offline,     // `NetErrorKind::offline` with no disk-cache entry
    timeout,     // the per-attempt deadline passed
    network,     // any other transport failure (dns, connect, tls, redirects)
    http_status, // a status other than 200 (or 304 to a conditional request)
    too_large,   // the body exceeded `max_response_bytes`
    bad_format,  // the signature is not PNG, JPEG or WebP
    limit,       // the declared dimensions exceed the decode limits
    refused,     // the client refused the request (at its in-flight bound)
};

struct RemoteImageView {
    RemoteImageState state = RemoteImageState::idle;
    RemoteImageFailure failure = RemoteImageFailure::none;
    // Borrowed encoded bytes; valid until the next completion drain (never during a paint pass).
    std::span<const std::uint8_t> bytes;
    // Bumped every time a URL's bytes are replaced (a revalidation that returned new content), so a
    // caller can tell a refresh from the bytes it already decoded.
    std::uint64_t generation = 0;
};

class RemoteImageWaiter {
public:
    virtual ~RemoteImageWaiter() = default;
    // The lease's view changed (bytes arrived, were replaced, or the load failed).
    virtual void on_remote_image_changed() = 0;
};

class RemoteImageSource {
public:
    virtual ~RemoteImageSource() = default;

    // Registers `waiter` for `url` and starts the load unless one is already in flight or cached
    // (dedup: concurrent requests for one URL share a fetch). Returns the lease id, or 0 when the
    // URL is refused outright (not `https://`); a refused URL has no lease to release.
    [[nodiscard]] virtual std::uint64_t acquire(std::string_view url,
                                                RemoteImageWaiter* waiter) = 0;
    // Drops a lease. Releasing the last lease of an unfinished load cancels it. Unknown ids are a
    // no-op, so a double release is harmless.
    virtual void release(std::uint64_t lease) noexcept = 0;
    [[nodiscard]] virtual RemoteImageView view(std::uint64_t lease) const = 0;

    // The UI thread's installed source, which a generated `Image` binds to when it is created. The
    // app's composition root installs one (a `NetImageLoader`); with none installed every network
    // image fails with `no_source` and falls through its chain. Returns the previous source.
    [[nodiscard]] static RemoteImageSource* current() noexcept;
    static RemoteImageSource* install_current(RemoteImageSource* source) noexcept;
};

// A node's view of its network sources: what the paint payload holds (`PaintImageStyle::remote`)
// and the sink resolves through. `detach` is called by the scene when the node is destroyed or its
// payload replaced by one without this handle; afterwards the handle holds no lease and resolves
// every URL as `idle`.
class RemoteImageHandle : public std::enable_shared_from_this<RemoteImageHandle> {
public:
    virtual ~RemoteImageHandle() = default;
    // The state of `url` for this node, acquiring a lease on first use (this is where a lazy image
    // starts its fetch: the paint pass only reaches nodes near the viewport).
    [[nodiscard]] virtual RemoteImageView resolve(std::string_view url) = 0;
    // Drops every lease except `keep`'s (the node's `src` changed to `keep`).
    virtual void retain_only(std::string_view keep) noexcept = 0;
    virtual void detach() noexcept = 0;
};

// RAII installer for `RemoteImageSource::current()`, for a composition root or a test scope.
class ScopedRemoteImageSource {
public:
    explicit ScopedRemoteImageSource(RemoteImageSource* source) noexcept
        : previous_(RemoteImageSource::install_current(source)) {}
    ~ScopedRemoteImageSource() {
        (void)RemoteImageSource::install_current(previous_);
    }
    ScopedRemoteImageSource(const ScopedRemoteImageSource&) = delete;
    ScopedRemoteImageSource& operator=(const ScopedRemoteImageSource&) = delete;

private:
    RemoteImageSource* previous_ = nullptr;
};

} // namespace tessera::ui::paint
