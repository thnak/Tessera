// SPDX-License-Identifier: MIT

#include "tessera/appfw/update/engine.hpp"
#include "tessera/runtime/steady_clock.hpp"
#include "tool_support.hpp"

#ifdef TESSERA_NET_HAS_CURL
#include "tessera/appfw/net_curl.hpp"
#endif
#ifdef TESSERA_NET_HAS_WINHTTP
#include "tessera/appfw/net_winhttp.hpp"
#endif

#include <cstdio>
#include <memory>

#ifdef _WIN32
// clang-format off
#include <windows.h> // before bcrypt.h, which needs its types
#include <bcrypt.h>
// clang-format on
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace tool {

using namespace tessera::appfw::update;

std::optional<Seed> random_seed() {
    Seed seed{};
#ifdef _WIN32
    if (::BCryptGenRandom(nullptr, seed.data(), static_cast<ULONG>(seed.size()),
                          BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        return std::nullopt;
    }
#else
    const int descriptor = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    const bool filled = descriptor >= 0 && ::read(descriptor, seed.data(), seed.size()) ==
                                               static_cast<ssize_t>(seed.size());
    if (descriptor >= 0) {
        ::close(descriptor);
    }
    if (!filled) {
        return std::nullopt;
    }
#endif
    return seed;
}

bool write_secret(const std::string& path, std::string_view text) {
#ifdef _WIN32
    // The file inherits the folder's ACL: create it in a folder only the owner reads.
    const HANDLE handle = ::CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const bool done =
        ::WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != 0 &&
        written == text.size();
    ::CloseHandle(handle);
    return done;
#else
    const int descriptor = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (descriptor < 0) {
        return false;
    }
    const bool done =
        ::write(descriptor, text.data(), text.size()) == static_cast<ssize_t>(text.size());
    return ::close(descriptor) == 0 && done;
#endif
}

std::optional<Seed> read_seed(tessera::hal::FileSystem& files, const std::string& path) {
    auto text = files.read(path, 128);
    if (!text) {
        return std::nullopt;
    }
    if (text->ends_with('\n')) {
        text->pop_back();
    }
    // A seed is 32 bytes of hex, the same shape as a public key.
    const auto bytes = parse_public_key(*text);
    return bytes ? std::optional<Seed>(*bytes) : std::nullopt;
}

namespace {

BlockingHttp platform_http(tessera::runtime::Clock& clock) {
#if defined(TESSERA_NET_HAS_CURL)
    return blocking_http(
        [](tessera::runtime::CompletionQueue& queue) {
            return std::make_unique<tessera::appfw::CurlTransport>(queue);
        },
        clock);
#elif defined(TESSERA_NET_HAS_WINHTTP)
    return blocking_http(
        [](tessera::runtime::CompletionQueue& queue) {
            return std::make_unique<tessera::appfw::WinHttpTransport>(queue);
        },
        clock);
#else
    (void)clock;
    return {};
#endif
}

int report(const UpdateError& error) {
    std::fprintf(stderr, "tessera-update: %s: %s\n", error.rule.c_str(), error.message.c_str());
    return 1;
}

} // namespace

int client_command(const std::string& command, Options& options, tessera::hal::FileSystem& files) {
    EngineConfig config;
    config.install.root = options["root"];
    config.install.id = options["app"];
    config.install.platform = options["platform"];
    const auto key = parse_public_key(options["key"]);
    if (!key || config.install.root.empty()) {
        std::fputs("tessera-update: --root and --key are required\n", stderr);
        return 2;
    }
    config.install.keys = {*key};
    config.target_channel = options["channel"];
    config.channel_consent = !config.target_channel.empty();
    config.auto_apply = options["auto"] == "yes";
    SourceConfig source_config;
    source_config.location = options["source"];
    apply_policy(system_policy(files, config.install.id), config, source_config);
    const auto host = native_update_host();

    if (command == "boot") {
        const auto info = launch_boot(config.install, files, *host);
        if (!info) {
            return report(info.error());
        }
        std::printf("%s %s %s\n", info->version.c_str(), info->executable.c_str(),
                    info->action == BootAction::Apply      ? "applied"
                    : info->action == BootAction::Rollback ? "rolled-back"
                                                           : "launch");
        return 0;
    }
    if (command == "confirm") {
        const auto done = confirm_healthy(config.install, files, *host, options["version"]);
        return done ? 0 : report(done.error());
    }
    if (command == "approve") {
        const auto done = approve_staged(config.install, files, *host, false);
        return done ? 0 : report(done.error());
    }
    tessera::runtime::SteadyClock clock;
    auto source = make_source(source_config, files, platform_http(clock));
    if (!source) {
        return report(source.error());
    }
    UpdateEngine engine(config, files, *host, **source);
    const auto result = engine.check({});
    if (!result) {
        return report(result.error());
    }
    if (!result->offer) {
        std::printf("no update (%s)\n", result->decision.reason.c_str());
        return 0;
    }
    if (const auto staged = engine.stage(*result->offer, {}); !staged) {
        return report(staged.error());
    }
    std::printf("staged %s\n", result->offer->manifest.version.c_str());
    return 0;
}

} // namespace tool
