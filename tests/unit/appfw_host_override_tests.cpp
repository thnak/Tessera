// SPDX-License-Identifier: MIT
//
// The dev-only host override (issue #1899): the rule document, precedence, the rewrite, token
// references, reload keeping the last good table, per-rule cleartext through a real `NetClient`,
// and the banner over a real `OverlayHost`. Hand-driven clock, executor, watcher and file system.

#include "tessera/app/host.hpp"
#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/appfw/host_override.hpp"
#include "tessera/appfw/host_override_banner.hpp"
#include "tessera/appfw/net_client.hpp"
#include "tessera/appfw/net_fake.hpp"
#include "tessera/appfw/secret_store_fake.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/hal/manual_file_watcher.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace tessera::appfw;
namespace ui = tessera::ui;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "appfw_host_override: " << message << "\n";
        ++g_failures;
    }
}

constexpr std::string_view kEnvToken = "env-token-VALUE";
constexpr std::string_view kSecretToken = "keystore-token-VALUE";
const std::string kRules = "/dev/overrides.json";

constexpr std::string_view kBasic = R"({"rules":[
  {"match":{"host":"api.example.com"},
   "rewrite":{"scheme":"http","host":"localhost","port":8080},
   "allowCleartext":true,
   "auth":{"header":"Authorization","scheme":"Bearer","token":{"env":"TEST_TOKEN"}}}]})";

struct Harness {
    tessera::runtime::ManualClock clock;
    tessera::runtime::TimerQueue timers;
    tessera::runtime::CompletionQueue completions;
    tessera::runtime::ManualIoExecutor io;
    tessera::hal::ManualFileWatcher watcher;
    ui::UpdateScheduler scheduler;
    FakeFileSystem files;
    tessera::diagnostics::MemoryLogSink sink;
    tessera::diagnostics::Logger logger;
    FakeSecretBackend keystore;
    SecretStore secrets{SecretStoreConfig{}, io, keystore};
    std::unique_ptr<Config> config;
    std::unique_ptr<HostOverrideService> service;
    InterceptorConfig interceptors;

    explicit Harness(std::string_view rules = kBasic) {
        logger.add_sink(sink);
        if (!rules.empty()) {
            files.put(kRules, rules);
        }
        std::vector<std::unique_ptr<ConfigSource>> sources;
        sources.push_back(
            std::make_unique<TextFileConfigSource>(files, kRules, std::string(kHostOverrideKey)));
        sources.push_back(std::make_unique<ProcessEnvConfigSource>(
            [](const std::string& name) -> std::optional<std::string> {
                if (name == "TEST_TOKEN") {
                    return std::string(kEnvToken);
                }
                return std::nullopt;
            }));
        config = std::make_unique<Config>(
            ConfigHost{scheduler, completions, io, timers, clock, &watcher, &logger},
            ConfigSchema{
                ConfigKeys({std::string(kHostOverrideKey), "TEST_TOKEN", "UNSET"}), {}, {}},
            std::move(sources));
        static_cast<void>(config->load());
    }

    void start(HostOverrideOptions options = {}, bool with_secrets = true) {
        service = std::make_unique<HostOverrideService>(
            HostOverrideHost{*config, scheduler, with_secrets ? &secrets : nullptr, &logger},
            options);
        service->install(interceptors);
        pump();
    }

    void pump() {
        completions.run(32);
        io.run(32);
        io.run_completions(32);
        completions.run(32);
        scheduler.flush();
    }

    void save(std::string_view rules) {
        files.put(kRules, rules);
        reload();
    }

    void reload() {
        watcher.emit("/dev", tessera::hal::FileWatchSignal::Changed);
        completions.run(32);
        clock.advance(0.25);
        timers.fire_due(clock.now_seconds());
        pump();
    }

    NetRequest send(std::string url, NetHeaders headers = {}) const {
        NetRequest request;
        request.url = std::move(url);
        request.headers = std::move(headers);
        for (const auto& interceptor : interceptors.request) {
            interceptor(request);
        }
        return request;
    }

    bool logged(std::string_view text) const {
        for (const auto& record : sink.records()) {
            if (record.message.find(text) != std::string::npos) {
                return true;
            }
        }
        return false;
    }
};

std::string header(const NetRequest& request, std::string_view name) {
    const std::string* value = find_header(request.headers, name);
    return value == nullptr ? std::string() : *value;
}

void the_document_is_validated_without_echoing_it() {
    const auto refused = [](std::string_view rule, std::string_view why) {
        const auto table = HostOverrideTable::parse(R"({"rules":[)" + std::string(rule) + "]}");
        expect(!table.has_value(), why);
        if (!table) {
            expect(table.error().find("PASTED") == std::string::npos, "no value in the error");
        }
    };
    const std::string match = R"("match":{"host":"a.example"},)";
    const std::string https = R"("rewrite":{"scheme":"https","host":"t.example"})";
    expect(HostOverrideTable::parse(R"({"rules":[{)" + match + https + "}]}").has_value(),
           "a minimal rule parses");
    refused("{" + match + https + R"(,"auth":{"header":"Authorization","token":"PASTED-TOKEN"}})",
            "a literal token is refused");
    refused("{" + match + https + R"(,"PASTED":1})", "an unknown member is refused");
    refused("{" + match + R"("rewrite":{"scheme":"http","host":"localhost"}})",
            "cleartext needs allowCleartext");
    refused("{" + match + R"("rewrite":{"scheme":"ftp","host":"t.example"}})", "a scheme");
    refused("{" + match + R"("rewrite":{"scheme":"https","host":"t.example/PASTED"}})",
            "a host carries nothing else");
    refused("{" + match + R"("rewrite":{"scheme":"https","host":"u@t.example"}})", "no userinfo");
    refused("{" + match + R"("rewrite":{"scheme":"https","host":"t.example","port":0}})", "port");
    refused(R"({"match":{"host":"a.example","pathPrefix":"v1"},)" + https + "}", "prefix");
    expect(!HostOverrideTable::parse("PASTED"), "not JSON");
}

void the_most_specific_rule_wins() {
    const auto rule = [](std::string_view match, std::string_view target) {
        return R"({"match":{)" + std::string(match) + R"(},"rewrite":{"scheme":"https","host":")" +
               std::string(target) + R"("}})";
    };
    const auto table =
        HostOverrideTable::parse(R"({"rules":[)" + rule(R"("host":"a.example")", "any") + "," +
                                 rule(R"("host":"a.example","pathPrefix":"/v1")", "v1") + "," +
                                 rule(R"("host":"a.example","port":8443)", "port") + "]}");
    expect(table.has_value(), "parses");
    if (!table) {
        return;
    }
    const auto target = [&](std::string_view url) {
        const auto parsed = parse_url(url);
        const HostOverrideRule* found = table->match(*parsed);
        return found == nullptr ? std::string("none") : found->target_host;
    };
    expect(target("https://A.example/x") == "any", "host match ignores case");
    expect(target("https://a.example/v1/pets") == "v1", "the longer prefix wins");
    expect(target("https://a.example/v10") == "any", "a prefix is whole segments");
    expect(target("https://a.example:8443/x") == "port", "a port rule beats a bare one");
    expect(target("https://b.example/v1") == "none", "another host");
}

void a_match_is_rewritten_and_authenticated() {
    Harness h;
    h.start();
    const NetRequest request =
        h.send("https://api.example.com/v1/pets?q=1",
               {{"Authorization", "Bearer production"}, {"Cookie", "s=1"}, {"Accept", "a"}});
    expect(request.url == "http://localhost:8080/v1/pets?q=1", "scheme, host and port rewritten");
    expect(header(request, "Authorization") == "Bearer " + std::string(kEnvToken), "token");
    expect(header(request, "Cookie").empty() && header(request, "Accept") == "a",
           "production credentials are dropped, the rest kept");
    const NetRequest other = h.send("https://other.example/x", {{"Authorization", "keep"}});
    expect(other.url == "https://other.example/x" && header(other, "Authorization") == "keep",
           "an unmatched request is untouched");
}

void the_application_auth_sees_the_new_host_and_cannot_replace_the_rule_header() {
    Harness h;
    std::string seen;
    h.interceptors.request.emplace_back([&seen](NetRequest& request) {
        seen = request.url;
        set_header(request.headers, "Authorization", "Bearer production");
    });
    h.start();
    const NetRequest request = h.send("https://api.example.com/");
    expect(seen.starts_with("http://localhost:8080/"), "auth runs after the rewrite");
    expect(header(request, "Authorization") == "Bearer " + std::string(kEnvToken),
           "the rule's header stands");
}

void reload_is_live_and_keeps_the_last_good_table() {
    Harness h;
    h.start();
    h.save(R"({"rules":[{"match":{"host":"api.example.com"},
        "rewrite":{"scheme":"https","host":"second.test"}}]})");
    expect(h.send("https://api.example.com/").url == "https://second.test/", "edited live");
    h.save(R"({"rules":[{"match":{"host":"api.example.com"},
        "rewrite":{"scheme":"https","host":"third.test"},
        "auth":{"header":"X-Key","token":{"env":"UNSET"}}}]})");
    expect(h.send("https://api.example.com/").url == "https://second.test/",
           "an unresolvable token keeps the last good table");
    expect(h.service->last_error().has_value(), "and says why");
    h.save("{ broken");
    expect(h.service->rule_count() == 1, "so does a broken file");
    expect(h.files.remove(kRules).has_value(), "removed");
    h.reload();
    expect(h.send("https://api.example.com/").url == "https://api.example.com/",
           "removing the file turns the layer off");
    expect(!h.logged(kEnvToken), "no token in the log");
}

void a_keystore_token_is_attached_and_never_shown() {
    Harness h(R"({"rules":[{"match":{"host":"api.example.com"},
        "rewrite":{"scheme":"https","host":"t.test"},
        "auth":{"header":"X-Key","token":{"secret":{"service":"dev","account":"t"}}}}]})");
    h.secrets.set({"dev", "t"}, SecretBytes::from_text(kSecretToken), {},
                  [](std::expected<void, SecretError>) {});
    h.pump();
    h.start();
    const NetRequest request = h.send("https://api.example.com/");
    expect(header(request, "X-Key") == kSecretToken, "the keystore value is attached");
    for (const std::string& line : host_override_lines(h.service->active())) {
        expect(line.find(kSecretToken) == std::string::npos, "not on the banner");
    }
    expect(!h.logged(kSecretToken), "not in the log");
}

void a_missing_keystore_entry_still_keeps_requests_off_the_real_host() {
    Harness h(R"({"rules":[{"match":{"host":"api.example.com"},
        "rewrite":{"scheme":"https","host":"t.test"},
        "auth":{"header":"X-Key","token":{"secret":{"service":"dev","account":"none"}}}}]})");
    h.start();
    const NetRequest request = h.send("https://api.example.com/", {{"Authorization", "prod"}});
    expect(request.url == "https://t.test/" && header(request, "X-Key").empty() &&
               header(request, "Authorization").empty(),
           "rewritten without any credential");
    expect(h.service->last_error().has_value(), "reported");

    Harness without(R"({"rules":[{"match":{"host":"api.example.com"},
        "rewrite":{"scheme":"https","host":"t.test"},
        "auth":{"header":"X-Key","token":{"secret":{"service":"dev","account":"t"}}}}]})");
    without.start({}, false);
    expect(without.service->rule_count() == 0, "a secret needs a store");
}

void disabled_and_deterministic_runs_ignore_the_rules() {
    for (const HostOverrideOptions options :
         {HostOverrideOptions{.enabled = false},
          HostOverrideOptions{.enabled = true, .deterministic = true}}) {
        Harness h;
        h.start(options);
        expect(h.send("https://api.example.com/").url == "https://api.example.com/", "no rewrite");
        expect(h.service->active().empty(), "no banner entry");
    }
}

void cleartext_is_allowed_only_for_the_rewritten_request() {
    Harness h;
    h.start();
    FakeNet net(h.completions, h.clock);
    NetClientConfig client_config;
    client_config.allow_cleartext_for = h.service->cleartext_predicate();
    NetClient client(client_config, net, h.io, h.completions, h.timers, h.clock);
    InterceptedHttpService http(client, h.completions, h.interceptors);

    NetRequest rewritten;
    rewritten.url = "https://api.example.com/pets";
    std::optional<NetResult> got;
    NetResponse redirect;
    redirect.status = 302;
    redirect.headers = {{"Location", "http://elsewhere.test/"}};
    net.push_response(redirect);
    expect(http.submit(rewritten, {}, [&](NetResult r) { got = std::move(r); }).has_value(),
           "the rewritten cleartext request is accepted");
    h.pump();
    net.deliver_due();
    h.pump();
    expect(net.received().size() == 1 && net.received()[0].url == "http://localhost:8080/pets",
           "sent to the test server only");
    expect(got && !got->has_value() && got->error().kind == NetErrorKind::Unsupported,
           "a redirect to another cleartext origin is refused");

    for (const char* url : {"http://localhost:8080/other", "http://elsewhere.test/"}) {
        NetRequest plain;
        plain.url = url;
        const auto refused = http.submit(plain, {}, [](NetResult) {});
        expect(!refused && refused.error().kind == NetErrorKind::Unsupported,
               "any other cleartext request stays refused");
    }
}

// A 400x800 window, as the compiler error overlay test uses.
struct Window {
    Window()
        : root(1),
          loop(clock) {
        ui::Node& base = root.add_child(std::make_unique<ui::Node>(2));
        base.set_element_kind("View");
        tessera::app::HostConfig config;
        config.width = 400.0f;
        config.height = 800.0f;
        host = std::make_unique<tessera::app::AppHost>(root, ui::style::compile_stylesheet(""),
                                                       loop, config);
    }

    tessera::runtime::ManualClock clock;
    ui::Node root;
    tessera::runtime::RuntimeLoop loop;
    std::unique_ptr<tessera::app::AppHost> host;
};

void the_banner_appears_on_the_first_match_and_names_it() {
    Harness h;
    h.start();
    Window window;
    ui::OverlayHost& overlays = window.host->overlays();
    HostOverrideBanner banner(overlays, *h.service);
    overlays.flush();
    expect(!banner.handle(), "no banner before a match");

    h.send("https://api.example.com/");
    h.scheduler.flush();
    overlays.flush();
    ui::Node* content = overlays.content(banner.handle());
    expect(content != nullptr && content->children().size() == 1, "one line");
    if (content != nullptr && content->children().size() == 1) {
        const auto& paint = content->children().front()->paint_data();
        expect(paint &&
                   paint->text ==
                       "TEST OVERRIDE api.example.com -> http://localhost:8080 (auth attached)",
               "the line names both hosts and the auth state");
    }
    h.send("https://api.example.com/again");
    h.scheduler.flush();
    expect(h.service->active().size() == 1, "one entry per override");

    h.save(R"({"rules":[{"match":{"host":"api.example.com"},
        "rewrite":{"scheme":"https","host":"second.test"}}]})");
    h.send("https://api.example.com/");
    h.scheduler.flush();
    overlays.flush();
    content = overlays.content(banner.handle());
    expect(content != nullptr && content->children().size() == 2 &&
               overlays.size(ui::OverlayLayer::Toast) == 1,
           "one banner, both overrides of the session");
}

} // namespace

int main() {
    the_document_is_validated_without_echoing_it();
    the_most_specific_rule_wins();
    a_match_is_rewritten_and_authenticated();
    the_application_auth_sees_the_new_host_and_cannot_replace_the_rule_header();
    reload_is_live_and_keeps_the_last_good_table();
    a_keystore_token_is_attached_and_never_shown();
    a_missing_keystore_entry_still_keeps_requests_off_the_real_host();
    disabled_and_deterministic_runs_ignore_the_rules();
    cleartext_is_allowed_only_for_the_rewritten_request();
    the_banner_appears_on_the_first_match_and_names_it();
    return g_failures == 0 ? 0 : 1;
}
