// SPDX-License-Identifier: MIT

// An ordered list of per-iteration callbacks (issue #1238). `WindowHost` has one frame hook; this
// is how several owners (navigation, custom elements, the app) share it.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::app {

class FrameHooks final {
public:
    using Hook = void (*)(void* user);
    using Id = std::uint32_t;

    // Runs after the hooks already added. A hook added while `run()` is running starts with the
    // next run. A null hook is refused with id 0.
    Id add(Hook hook, void* user) {
        if (hook == nullptr) {
            return 0;
        }
        entries_.push_back(Entry{next_, hook, user});
        return next_++;
    }

    // A hook removed while `run()` is running is not called again, itself included.
    void remove(Id id) noexcept {
        for (Entry& entry : entries_) {
            if (entry.id == id) {
                entry.hook = nullptr;
                removed_ = true;
            }
        }
        compact();
    }

    // Calls every hook once, in order. Allocates nothing.
    void run() {
        ++running_;
        const std::size_t count = entries_.size();
        for (std::size_t index = 0; index < count; ++index) {
            // By value: a hook may add another and move the storage.
            const Entry entry = entries_[index];
            if (entry.hook != nullptr) {
                entry.hook(entry.user);
            }
        }
        --running_;
        compact();
    }

    [[nodiscard]] std::size_t size() const noexcept {
        std::size_t live = 0;
        for (const Entry& entry : entries_) {
            live += entry.hook != nullptr ? 1U : 0U;
        }
        return live;
    }

private:
    struct Entry {
        Id id = 0;
        Hook hook = nullptr;
        void* user = nullptr;
    };

    void compact() noexcept {
        if (running_ != 0 || !removed_) {
            return;
        }
        std::erase_if(entries_, [](const Entry& entry) { return entry.hook == nullptr; });
        removed_ = false;
    }

    std::vector<Entry> entries_;
    Id next_ = 1;
    int running_ = 0;
    bool removed_ = false;
};

} // namespace tessera::app
