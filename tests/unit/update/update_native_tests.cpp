// SPDX-License-Identifier: MIT
//
// The real file system and host in a temporary folder: locks, the executable bit, renames and a
// whole update from a local folder.

#include "update_test_support.hpp"

#include <filesystem>

using namespace update_test;
namespace fs = std::filesystem;

int main() {
    const fs::path work = fs::current_path() / "update_native_work";
    fs::remove_all(work);
    const std::string base = work.generic_string();
    const auto files = hal::create_native_file_system();
    const auto host = native_update_host();
    const Seed seed = test_seed(5);

    const std::string install_root = base + "/install";
    CHECK(files->write(install_root + "/slots/a/notes", "binary 1.0.0").has_value());
    CHECK(files->write(install_root + "/slots/a/payload.json", payload_json("1.0.0")).has_value());
    CHECK(files->write(install_root + "/current", "a\n").has_value());

    const std::string payload = base + "/payload";
    CHECK(files->write(payload + "/notes", "binary 1.1.0").has_value());
    CHECK(files->write(payload + "/assets/deep/logo.txt", "logo").has_value());
    CHECK(files->write(payload + "/payload.json", payload_json("1.1.0")).has_value());
    PublishRequest request;
    request.payload_dir = payload;
    request.release_dir = base + "/share";
    CHECK(publish_release(request, seed, *files).has_value());
    const PublicKey key = public_key(seed);
    CHECK(verify_release_folder(request.release_dir, {&key, 1}, *files).empty());

    // Leftovers of an older release in the slot about to be written.
    CHECK(files->write(install_root + "/slots/b/old/stale.so", "x").has_value());

    EngineConfig config;
    config.install.root = install_root;
    config.install.id = "com.example.notes";
    config.install.platform = "linux-x86_64";
    config.install.keys = {key};
    config.auto_apply = true;
    SourceConfig where;
    where.location = request.release_dir;
    auto source = make_source(where, *files);
    CHECK(source.has_value());
    UpdateEngine engine(config, *files, *host, **source);
    const auto checked = engine.check({});
    CHECK(checked && checked->offer);
    if (checked && checked->offer) {
        {
            const auto other = host->lock(install_root + "/stage.lock");
            CHECK(other.has_value());
            const auto busy = engine.stage(*checked->offer, {});
            CHECK(!busy && busy.error().code == UpdateErrorCode::Busy);
        }
        const auto staged = engine.stage(*checked->offer, {});
        CHECK(staged.has_value());
    }
    CHECK(!files->exists(install_root + "/slots/b/old/stale.so"));
    const auto info = launch_boot(config.install, *files, *host);
    CHECK(info && info->action == BootAction::Apply && info->version == "1.1.0");
#ifndef _WIN32
    CHECK((fs::status(install_root + "/slots/b/notes").permissions() & fs::perms::owner_exec) !=
          fs::perms::none);
#endif
    CHECK(confirm_healthy(config.install, *files, *host, "1.1.0").has_value());
    const auto current = files->read(install_root + "/current", 8);
    CHECK(current && *current == "b\n");

    where.location = base + "/unplugged";
    auto gone = make_source(where, *files);
    UpdateEngine offline(config, *files, *host, **gone);
    const auto unavailable = offline.check({});
    CHECK(!unavailable && unavailable.error().code == UpdateErrorCode::Unavailable);
    fs::remove_all(work);
    return g_failures == 0 ? 0 : 1;
}
