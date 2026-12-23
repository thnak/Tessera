// SPDX-License-Identifier: MIT
//
// The inotify backend of `hal::FileWatcher` (issue #1898). One thread polls the inotify descriptor
// and an eventfd that ends it. Directories are watched, not files, so a save by atomic rename is
// seen like any other write.

#include "tessera/hal/file_watcher.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <poll.h>
#include <string>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/vfs.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace tessera::hal {
namespace {

// No IN_ACCESS or IN_OPEN: the owner's own reads must not signal.
constexpr std::uint32_t kWatchMask = IN_CLOSE_WRITE | IN_MODIFY | IN_ATTRIB | IN_CREATE |
                                     IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF |
                                     IN_MOVE_SELF | IN_ONLYDIR;
constexpr int kRetryMs = 50;

// inotify accepts a watch on these and then stays silent for changes made on the other side.
bool is_remote_file_system(const std::string& directory) {
    struct statfs info{};
    if (::statfs(directory.c_str(), &info) != 0) {
        return false;
    }
    switch (static_cast<std::uint32_t>(info.f_type)) {
    case 0x6969U:     // NFS
    case 0x517BU:     // SMB
    case 0xFF534D42U: // CIFS
    case 0xFE534D42U: // SMB2
    case 0x01021997U: // 9p (WSL mounts of Windows drives)
    case 0x65735546U: // FUSE (sshfs and other remote mounts)
        return true;
    default:
        return false;
    }
}

class InotifyFileWatcher final : public FileWatcher {
public:
    InotifyFileWatcher()
        : inotify_(::inotify_init1(IN_NONBLOCK | IN_CLOEXEC)),
          stop_(::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) {}

    ~InotifyFileWatcher() override {
        if (thread_.joinable()) {
            const std::uint64_t one = 1;
            // An eventfd write of 8 bytes fails only when the counter would overflow.
            [[maybe_unused]] const auto written = ::write(stop_, &one, sizeof(one));
            thread_.join();
        }
        if (inotify_ >= 0) {
            ::close(inotify_);
        }
        if (stop_ >= 0) {
            ::close(stop_);
        }
    }

    [[nodiscard]] std::optional<FileWatchId> watch(std::string_view directory, Sink sink) override {
        const std::string path(directory);
        if (inotify_ < 0 || stop_ < 0 || !sink || is_remote_file_system(path)) {
            return std::nullopt;
        }
        const std::lock_guard lock(mutex_);
        // The same directory twice yields the same descriptor, so the entries share it.
        const int descriptor = ::inotify_add_watch(inotify_, path.c_str(), kWatchMask);
        if (descriptor < 0) {
            return std::nullopt;
        }
        const FileWatchId id = ++next_;
        entries_.emplace(id, Entry{descriptor, std::move(sink)});
        if (!thread_.joinable()) {
            thread_ = std::thread([this] { run(); });
        }
        return id;
    }

    void unwatch(FileWatchId id) override {
        const std::lock_guard lock(mutex_);
        const auto found = entries_.find(id);
        if (found == entries_.end()) {
            return;
        }
        const int descriptor = found->second.descriptor;
        entries_.erase(found);
        const bool shared = std::ranges::any_of(entries_, [descriptor](const auto& entry) {
            return entry.second.descriptor == descriptor;
        });
        if (!shared && descriptor >= 0) {
            ::inotify_rm_watch(inotify_, descriptor);
        }
    }

private:
    struct Entry {
        int descriptor = -1;
        Sink sink;
        // A signal the sink refused, delivered again by the retry timeout.
        std::optional<FileWatchSignal> pending{};
    };

    static void deliver(Entry& entry, FileWatchSignal signal) {
        // Lost outranks the others: it changes what the owner does.
        if (entry.pending == FileWatchSignal::Lost) {
            signal = FileWatchSignal::Lost;
        }
        if (entry.sink(signal)) {
            entry.pending.reset();
        } else {
            entry.pending = signal;
        }
    }

    void run() {
        std::array<pollfd, 2> fds{{{inotify_, POLLIN, 0}, {stop_, POLLIN, 0}}};
        for (;;) {
            int timeout = -1;
            {
                const std::lock_guard lock(mutex_);
                for (const auto& [id, entry] : entries_) {
                    if (entry.pending) {
                        timeout = kRetryMs;
                    }
                }
            }
            const int ready = ::poll(fds.data(), fds.size(), timeout);
            if (ready < 0 && errno != EINTR) {
                return;
            }
            if ((fds[1].revents & POLLIN) != 0) {
                return;
            }
            if ((fds[0].revents & POLLIN) != 0) {
                read_events();
            }
            const std::lock_guard lock(mutex_);
            for (auto& [id, entry] : entries_) {
                if (entry.pending) {
                    deliver(entry, *entry.pending);
                }
            }
        }
    }

    void read_events() {
        alignas(inotify_event) std::array<char, 16 * 1024> buffer{};
        for (;;) {
            const auto length = ::read(inotify_, buffer.data(), buffer.size());
            if (length <= 0) {
                return;
            }
            // One read is one batch: each watch hears about it once, however many files moved.
            std::map<int, FileWatchSignal> signals;
            bool overflow = false;
            for (std::ptrdiff_t at = 0; at < length;) {
                inotify_event event{};
                std::memcpy(&event, buffer.data() + at, sizeof(event));
                at += static_cast<std::ptrdiff_t>(sizeof(event) + event.len);
                if ((event.mask & IN_Q_OVERFLOW) != 0) {
                    overflow = true;
                } else if ((event.mask & (IN_IGNORED | IN_DELETE_SELF | IN_MOVE_SELF)) != 0) {
                    signals[event.wd] = FileWatchSignal::Lost;
                } else {
                    signals.try_emplace(event.wd, FileWatchSignal::Changed);
                }
            }
            const std::lock_guard lock(mutex_);
            for (auto& [id, entry] : entries_) {
                const auto found = signals.find(entry.descriptor);
                if (found != signals.end()) {
                    deliver(entry, found->second);
                    if (found->second == FileWatchSignal::Lost) {
                        entry.descriptor = -1; // the kernel may hand the number out again
                    }
                } else if (overflow) {
                    deliver(entry, FileWatchSignal::Overflow);
                }
            }
        }
    }

    const int inotify_;
    const int stop_;
    std::mutex mutex_;
    std::map<FileWatchId, Entry> entries_;
    FileWatchId next_ = 0;
    std::thread thread_;
};

} // namespace

std::unique_ptr<FileWatcher> create_native_file_watcher() {
    return std::make_unique<InotifyFileWatcher>();
}

} // namespace tessera::hal
