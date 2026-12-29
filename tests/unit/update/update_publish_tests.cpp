// SPDX-License-Identifier: MIT
//
// `verify_release_folder` accepts what `publish_release` wrote and rejects a tampered folder.

#include "update_test_support.hpp"

using namespace update_test;

namespace {

std::vector<std::string> verify(World& world) {
    const PublicKey key = public_key(world.seed);
    return verify_release_folder(std::string(kShare), {&key, 1}, world.fs);
}

std::string at(const char* name) {
    return std::string(kShare) + "/" + name;
}

} // namespace

int main() {
    World world;
    CHECK(!verify(world).empty()); // nothing there
    CHECK(world.publish("1.1.0").has_value());
    CHECK(verify(world).empty());

    const auto tamper = [&](const auto& change) {
        const auto saved = world.fs.files;
        change(world.fs.files);
        const bool rejected = !verify(world).empty();
        world.fs.files = saved;
        return rejected;
    };
    CHECK(tamper([](auto& files) { files[at("releases/1.1.0/linux-x86_64/notes")] = "evil"; }));
    CHECK(tamper(
        [](auto& files) { files.erase(at("releases/1.1.0/linux-x86_64/assets/logo.txt")); }));
    CHECK(tamper([](auto& files) { files[at("manifests/stable-linux-x86_64.json")] += " "; }));
    CHECK(tamper([](auto& files) { files.erase(at("manifests/stable-linux-x86_64.json.sig")); }));
    CHECK(tamper([](auto& files) {
        files[at("manifests/beta-linux-x86_64.json")] =
            files[at("manifests/stable-linux-x86_64.json")];
        files[at("manifests/beta-linux-x86_64.json.sig")] =
            files[at("manifests/stable-linux-x86_64.json.sig")];
    }));
    CHECK(tamper([](auto& files) { files[at("keys/rotation-1.json")] = "{}"; }));
    CHECK(tamper([](auto& files) { files[at("channels.json")] = "{}"; }));
    CHECK(tamper([](auto& files) {
        files[at("ledger.json")] =
            "{\"releases\":[{\"channel\":\"stable\",\"version\":\"1.2.0\"}]}";
    }));
    world.fs.files[at("ledger.json")] =
        "{\"releases\":[{\"channel\":\"stable\",\"version\":\"1.1.0\"}]}";
    CHECK(verify(world).empty());

    // The publisher refuses what a client would refuse, and never rewrites a version.
    world.fs.files["/bad/payload.json"] = payload_json("1.2.0");
    world.fs.files["/bad/notes"] = "x";
    world.fs.files["/bad/nul.txt"] = "x";
    PublishRequest request;
    request.payload_dir = "/bad";
    request.release_dir = kShare;
    CHECK(!publish_release(request, world.seed, world.fs));
    CHECK(!world.publish("not-a-version"));
    World twice;
    CHECK(twice.publish("1.1.0").has_value());
    twice.fs.files["/other/payload.json"] = payload_json("1.1.0");
    twice.fs.files["/other/notes"] = "different bytes";
    request.payload_dir = "/other";
    CHECK(!publish_release(request, twice.seed, twice.fs));
    CHECK(verify(twice).empty());
    return g_failures == 0 ? 0 : 1;
}
