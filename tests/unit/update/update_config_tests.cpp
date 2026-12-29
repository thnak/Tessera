// SPDX-License-Identifier: MIT
//
// What decides where updates come from: the HTTPS source, enterprise policy and the installed
// settings file.

#include "tessera/appfw/update/install_settings.hpp"
#include "tessera/appfw/update/policy.hpp"
#include "update_test_support.hpp"

#include <charconv>

using namespace update_test;

namespace {

void test_https_source() {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    std::vector<std::string> urls;
    // A static web server over the share, with range requests.
    const BlockingHttp server = [&](tessera::appfw::NetRequest request,
                                    tessera::runtime::CancellationToken) {
        urls.push_back(request.url);
        CHECK(request.redirect == tessera::appfw::RedirectPolicy::Manual);
        tessera::appfw::NetResponse response;
        const std::string name = request.url.substr(std::string("https://updates.test/app").size());
        const auto found = world.fs.files.find(std::string(kShare) + name);
        if (found == world.fs.files.end()) {
            response.status = 404;
            return tessera::appfw::NetResult(response);
        }
        const std::string& range = request.headers.front().second;
        std::uint64_t from = 0;
        std::uint64_t to = 0;
        const std::size_t dash = range.find('-');
        std::from_chars(range.data() + 6, range.data() + dash, from);
        std::from_chars(range.data() + dash + 1, range.data() + range.size(), to);
        response.status = from < found->second.size() ? 206 : 416;
        if (response.status == 206) {
            response.body = found->second.substr(from, to - from + 1);
        }
        return tessera::appfw::NetResult(response);
    };
    SourceConfig config;
    config.location = "https://updates.test/app/";
    config.allowed_hosts = {"updates.test"};
    auto source = make_source(config, world.fs, server);
    CHECK(source.has_value());
    UpdateEngine engine(world.engine_config(), world.fs, world.host, **source);
    const auto checked = engine.check({});
    CHECK(checked && checked->offer && engine.stage(*checked->offer, {}).has_value());
    CHECK(world.boot().version == "1.1.0");

    const auto refused = [&](SourceConfig bad) {
        return !make_source(bad, world.fs, server).has_value();
    };
    CHECK(refused({"http://updates.test/app", {}, false}));
    CHECK(refused({"https://evil.test/app", {"updates.test"}, false}));
    CHECK(refused({"https://user@updates.test/app", {}, false}));
    CHECK(refused({"relative/folder", {}, false}));
    CHECK(!refused({"https://intranet.test/app", {"updates.test"}, true}));
    CHECK(!refused({"\\\\server\\updates", {}, false}));
    CHECK(!refused({"file:///mnt/usb", {}, false}));
}

void test_policy() {
    World world;
    const EnterprisePolicy off = parse_policy("{\"policyVersion\":1,\"disableUpdates\":true}");
    CHECK(off.disabled && off.error.empty());
    for (const char* broken :
         {"", "{", "{\"policyVersion\":2}", "{\"policyVersion\":1,\"disableUpdate\":false}",
          "{\"policyVersion\":1,\"autoApply\":\"no\"}",
          "{\"policyVersion\":1,\"channel\":\"../x\"}"}) {
        const EnterprisePolicy policy = parse_policy(broken);
        CHECK(policy.disabled && !policy.error.empty());
    }
    CHECK(!read_policy_file(world.fs, "/etc/none.json").disabled);
    world.fs.files["/etc/p.json"] = "{\"policyVersion\":1,\"channel\":\"beta\",\"source\":"
                                    "\"/srv/u\",\"autoApply\":false}";
    EngineConfig config = world.engine_config();
    SourceConfig source;
    apply_policy(read_policy_file(world.fs, "/etc/p.json"), config, source);
    CHECK(config.target_channel == "beta" && config.channel_consent && !config.auto_apply);
    CHECK(source.location == "/srv/u" && source.from_policy);

    CHECK(world.publish("1.1.0").has_value());
    EngineConfig locked = world.engine_config();
    apply_policy(off, locked, source);
    const auto result = world.fetch(locked);
    CHECK(!result && result.error().code == UpdateErrorCode::Disabled);
}

void test_install_settings() {
    World world;
    InstallSettings settings;
    settings.install = world.install();
    settings.source = std::string(kShare);
    settings.auto_apply = true;
    const std::string text = encode_install_settings(settings);
    const auto read = parse_install_settings(text);
    CHECK(read && read->source == kShare && read->auto_apply &&
          read->install.keys == settings.install.keys);
    CHECK(!parse_install_settings("{}"));
    std::string extra = text;
    extra.insert(1, "\"url\":\"x\",");
    CHECK(!parse_install_settings(extra));

    const std::string root(kRoot);
    CHECK(!find_install_settings(world.fs, world.host, root));
    CHECK(report_healthy(world.fs, world.host, World::slot("a")).has_value());
    world.fs.files[World::slot("a") + "/updater.json"] = text;
    const auto found = find_install_settings(world.fs, world.host, root);
    CHECK(found && found->install.enabled && found->install.root == root);
    world.host.managed = true; // AppImage, Flatpak, MSIX
    CHECK(!find_install_settings(world.fs, world.host, root)->install.enabled);
    world.host.managed = false;

    // A launch with nothing to do writes nothing.
    const auto before = world.fs.files;
    CHECK(world.boot().action == BootAction::Launch);
    CHECK(world.fs.files == before);

    // The app's report from its own folder settles a pending update.
    CHECK(world.publish("1.1.0").has_value());
    CHECK(world.fetch().has_value());
    CHECK(world.boot().action == BootAction::Apply);
    CHECK(report_healthy(world.fs, world.host, World::slot("b")).has_value());
    CHECK(!world.state().pending);
}

} // namespace

int main() {
    test_https_source();
    test_policy();
    test_install_settings();
    return g_failures == 0 ? 0 : 1;
}
