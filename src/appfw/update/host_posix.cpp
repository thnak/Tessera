// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/host.hpp"

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace tessera::appfw::update {
namespace {

class PosixLock final : public HeldLock {
public:
    explicit PosixLock(int descriptor)
        : descriptor_(descriptor) {}
    ~PosixLock() override {
        ::close(descriptor_); // releases the flock
    }

private:
    int descriptor_;
};

class PosixHost final : public UpdateHost {
public:
    std::expected<std::unique_ptr<HeldLock>, UpdateError> lock(std::string_view path) override {
        const std::string target(path);
        const int descriptor =
            ::open(target.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644);
        if (descriptor < 0) {
            return std::unexpected(
                UpdateError{UpdateErrorCode::Io, "lock.open", "cannot open the lock file"});
        }
        if (::flock(descriptor, LOCK_EX | LOCK_NB) != 0) {
            const bool busy = errno == EWOULDBLOCK;
            ::close(descriptor);
            return std::unexpected(UpdateError{busy ? UpdateErrorCode::Busy : UpdateErrorCode::Io,
                                               "lock.held",
                                               "another process holds the updater lock"});
        }
        return std::make_unique<PosixLock>(descriptor);
    }

    std::expected<void, UpdateError> make_executable(std::string_view path) override {
        const std::string target(path);
        struct stat status{};
        if (::stat(target.c_str(), &status) != 0 ||
            ::chmod(target.c_str(), status.st_mode | S_IXUSR | S_IXGRP | S_IXOTH) != 0) {
            return std::unexpected(
                UpdateError{UpdateErrorCode::Io, "slot.chmod", "cannot mark a file executable"});
        }
        return {};
    }

    bool managed_package(std::string_view root) override {
        // The AppImage runtime sets APPDIR to where it mounted the image; a Flatpak sandbox has
        // /.flatpak-info.
        const char* app_dir = std::getenv("APPDIR");
        const bool app_image = app_dir != nullptr && *app_dir != '\0' && root.starts_with(app_dir);
        return app_image || ::access("/.flatpak-info", F_OK) == 0;
    }
};

} // namespace

std::unique_ptr<UpdateHost> native_update_host() {
    return std::make_unique<PosixHost>();
}

} // namespace tessera::appfw::update
