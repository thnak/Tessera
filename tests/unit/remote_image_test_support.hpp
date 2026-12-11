// SPDX-License-Identifier: MIT
//
// Shared fixtures for the network-image suites (#1300): a 1x1 PNG, and a scripted
// `RemoteImageSource` whose state per URL a test sets by hand. No network, clock or thread.

#pragma once

#include "tessera/ui/paint/remote_image.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace remote_image_test {

// A valid 1x1 RGB PNG (one red pixel).
inline const std::vector<std::uint8_t>& tiny_png() {
    static const std::vector<std::uint8_t> bytes = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48,
        0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x02, 0x00, 0x00,
        0x00, 0x90, 0x77, 0x53, 0xDE, 0x00, 0x00, 0x00, 0x0C, 0x49, 0x44, 0x41, 0x54, 0x08,
        0xD7, 0x63, 0xF8, 0xCF, 0xC0, 0x00, 0x00, 0x03, 0x01, 0x01, 0x00, 0x18, 0xDD, 0x8D,
        0xB0, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82};
    return bytes;
}

inline std::string tiny_png_string() {
    const auto& bytes = tiny_png();
    return std::string(bytes.begin(), bytes.end());
}

// A PNG signature and IHDR declaring `width` x `height`; the body is truncated, which is enough for
// a header probe (the loader's dimension check) and fails a real decode.
inline std::string png_header(std::uint32_t width, std::uint32_t height) {
    std::string out(reinterpret_cast<const char*>(tiny_png().data()), 33);
    const auto put = [&out](std::size_t at, std::uint32_t value) {
        out[at] = static_cast<char>((value >> 24) & 0xFF);
        out[at + 1] = static_cast<char>((value >> 16) & 0xFF);
        out[at + 2] = static_cast<char>((value >> 8) & 0xFF);
        out[at + 3] = static_cast<char>(value & 0xFF);
    };
    put(16, width);
    put(20, height);
    return out;
}

// Scripted source: every URL starts pending; `set_ready`/`set_failed` change it and notify every
// waiter, exactly as a completion drain would.
class FakeRemoteSource final : public tessera::ui::paint::RemoteImageSource {
public:
    using State = tessera::ui::paint::RemoteImageState;
    using View = tessera::ui::paint::RemoteImageView;
    using Failure = tessera::ui::paint::RemoteImageFailure;

    std::uint64_t acquire(std::string_view url,
                          tessera::ui::paint::RemoteImageWaiter* waiter) override {
        acquired.emplace_back(url);
        const std::uint64_t id = ++next_;
        leases_[id] = Lease{std::string(url), waiter};
        return id;
    }
    void release(std::uint64_t lease) noexcept override {
        if (leases_.erase(lease) != 0) {
            ++released;
        }
    }
    [[nodiscard]] View view(std::uint64_t lease) const override {
        const auto found = leases_.find(lease);
        if (found == leases_.end()) {
            return {};
        }
        const auto entry = urls_.find(found->second.url);
        if (entry == urls_.end()) {
            return View{State::pending, Failure::none, {}, 0};
        }
        return entry->second.view_of();
    }

    void set_ready(const std::string& url, std::vector<std::uint8_t> bytes) {
        Entry& entry = urls_[url];
        entry.state = State::ready;
        entry.bytes = std::move(bytes);
        ++entry.generation;
        notify(url);
    }
    void set_failed(const std::string& url, Failure failure) {
        Entry& entry = urls_[url];
        entry.state = State::failed;
        entry.failure = failure;
        notify(url);
    }
    [[nodiscard]] std::size_t live_leases() const {
        return leases_.size();
    }

    std::vector<std::string> acquired;
    std::size_t released = 0;

private:
    struct Lease {
        std::string url;
        tessera::ui::paint::RemoteImageWaiter* waiter = nullptr;
    };
    struct Entry {
        State state = State::pending;
        Failure failure = Failure::none;
        std::vector<std::uint8_t> bytes;
        std::uint64_t generation = 0;
        [[nodiscard]] View view_of() const {
            return View{state, failure, std::span<const std::uint8_t>(bytes.data(), bytes.size()),
                        generation};
        }
    };
    void notify(const std::string& url) {
        for (auto& [id, lease] : leases_) {
            if (lease.url == url && lease.waiter != nullptr) {
                lease.waiter->on_remote_image_changed();
            }
        }
    }

    std::map<std::uint64_t, Lease> leases_;
    std::map<std::string, Entry> urls_;
    std::uint64_t next_ = 0;
};

} // namespace remote_image_test
