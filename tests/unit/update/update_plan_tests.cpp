// SPDX-License-Identifier: MIT
//
// The vectors scripts/release_client.py also runs, the channel file, SemVer, the state table and
// the strict documents.

#include "tessera/appfw/update/semver.hpp"
#include "tessera/harness/json_parse.hpp"
#include "update_test_support.hpp"

#include <fstream>
#include <sstream>

using namespace update_test;
using tessera::harness::JsonValue;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string text(const JsonValue& object, const char* key) {
    const auto* value = object.find(key);
    return std::string(value == nullptr ? "" : value->as_string().value_or(""));
}

bool flag(const JsonValue& object, const char* key) {
    const auto* value = object.find(key);
    return value != nullptr && value->as_bool().value_or(false);
}

void test_vectors() {
    const auto channels = parse_channel_policy(slurp(TESSERA_CHANNELS_FILE));
    CHECK(channels.has_value());
    const auto json = tessera::harness::parse_json(slurp(TESSERA_PLAN_VECTORS), 8);
    CHECK(json.has_value());
    if (!channels || !json) {
        return;
    }
    const auto* vectors = json->find("vectors")->as_array();
    CHECK(vectors != nullptr && vectors->size() >= 20);
    for (const JsonValue& item : *vectors) {
        // The built-in table is the shipped channel file.
        for (ChannelPolicy policy : {*channels, default_channel_policy()}) {
            policy.signed_downgrades = flag(item, "signedDowngrades");
            std::optional<ReleaseView> release;
            if (const auto* row = item.find("release"); row != nullptr && !row->is_null()) {
                release = ReleaseView{text(*row, "version"), flag(*row, "artifact"),
                                      flag(*row, "signed")};
            }
            const UpdateDecision decision =
                plan_update(policy, release,
                            {text(item, "installedChannel"), text(item, "installedVersion"),
                             text(item, "targetChannel"), flag(item, "consent"),
                             flag(item, "signatureVerified"), flag(item, "allowDowngrade")});
            const JsonValue& expect = *item.find("expect");
            const char* kind = decision.kind == DecisionKind::Offer      ? "offer"
                               : decision.kind == DecisionKind::UpToDate ? "up-to-date"
                                                                         : "blocked";
            if (text(expect, "kind") != kind || text(expect, "reason") != decision.reason ||
                text(expect, "applyMode") != decision.apply_mode) {
                report_failure(text(item, "name"), __FILE__, __LINE__);
            }
        }
    }
    CHECK(!apply_allowed({DecisionKind::Offer, "none", "1", "prompt", false}, true).allowed);
    CHECK(apply_allowed({DecisionKind::Offer, "none", "1", "prompt", false}, false).detail ==
          "prompt");
    CHECK(!parse_channel_policy("{\"channels\":[{\"id\":\"stable\",\"consent\":\"prompt\"},"
                                "{\"id\":\"beta\",\"consent\":\"prompt\"}],\"transitions\":[]}"));
}

void test_semver() {
    for (const char* bad : {"", "1", "1.2", "1.2.3.4", "01.2.3", "1.2.3-", "1.2.3+", "a.b.c",
                            "1.2.3-a..b", "99999999999999999999.0.0"}) {
        CHECK(!SemVer::parse(bad));
    }
    const auto less = [](const char* a, const char* b) {
        return SemVer::parse(a)->compare(*SemVer::parse(b)) < 0 &&
               SemVer::parse(b)->compare(*SemVer::parse(a)) > 0;
    };
    CHECK(less("1.0.0-alpha", "1.0.0-alpha.1"));
    CHECK(less("1.0.0-alpha.1", "1.0.0-alpha.beta"));
    CHECK(less("1.0.0-beta.11", "1.0.0-rc.1"));
    CHECK(less("1.0.0-rc.1", "1.0.0"));
    CHECK(less("1.9.0", "1.10.0"));
}

void test_paths() {
    for (const char* good : {"notes", "bin/notes.exe", "assets/a b/logo.png", "a.part.txt"}) {
        CHECK(valid_release_path(good));
    }
    for (const char* bad : {"",
                            "/etc/passwd",
                            "../x",
                            "a/../../x",
                            "a/..",
                            "./a",
                            "a//b",
                            "a/",
                            "C:/x",
                            "a\\b",
                            "x:stream",
                            "nul",
                            "dir/CON.txt",
                            "com1",
                            "trail.",
                            "trail ",
                            "x.part",
                            ".tessera-slot",
                            "a/.TESSERA-x",
                            "a\tb",
                            "caf\xc3\xa9"}) {
        CHECK(!valid_release_path(bad));
    }
    CHECK(!valid_release_path(std::string(300, 'a')));
    CHECK(!valid_release_path("a/a/a/a/a/a/a/a/a/a/a/a/a/a/a/a/a"));
    CHECK(!valid_token("../stable") && !valid_token("Stable") && valid_token("linux-x86_64"));
}

void test_manifest_shape() {
    Manifest manifest;
    manifest.id = "com.example.notes";
    manifest.channel = "stable";
    manifest.version = "1.0.0";
    manifest.platform = "linux-x86_64";
    manifest.executable = "notes";
    manifest.files = {{"notes", 1, std::string(64, 'a'), true},
                      {"payload.json", 1, std::string(64, 'b'), false}};
    const std::string good = *encode_manifest(manifest);
    CHECK(parse_manifest(good).has_value());
    const auto broken = [&](std::string_view from, std::string_view to) {
        std::string copy = good;
        const std::size_t at = copy.find(from);
        CHECK(at != std::string::npos);
        copy.replace(at, from.size(), to);
        return !parse_manifest(copy).has_value();
    };
    CHECK(broken("\"manifestVersion\":1", "\"manifestVersion\":2"));
    CHECK(broken("\"id\"", "\"url\":\"https://evil.test\",\"id\""));
    CHECK(broken("\"channel\":\"stable\"", "\"channel\":\"../stable\""));
    CHECK(broken("\"version\":\"1.0.0\"", "\"version\":\"1.0.0/..\""));
    CHECK(broken("\"path\":\"notes\"", "\"path\":\"../notes\""));
    CHECK(broken("\"size\":1", "\"size\":-1"));
    CHECK(broken("\"size\":1", "\"size\":99999999999"));
    CHECK(broken("\"executable\":\"notes\"", "\"executable\":\"other\""));
    CHECK(broken("aaaa\"", "AAAA\""));
    manifest.files.push_back({"NOTES", 1, std::string(64, 'a'), false});
    CHECK(!parse_manifest(*encode_manifest(manifest)).has_value());
    manifest.files.back().path = "notes/inside";
    CHECK(!parse_manifest(*encode_manifest(manifest)).has_value());
}

void test_signatures() {
    const Seed seed = test_seed(3);
    const PublicKey key = public_key(seed);
    SignedDocument document = sign_document(SignedKind::Manifest, "body", seed);
    CHECK(verify_signature(SignedKind::Manifest, document, {&key, 1}).has_value());
    // A manifest signature is not a rotation signature.
    CHECK(!verify_signature(SignedKind::Rotation, document, {&key, 1}));
    CHECK(!verify_signature(SignedKind::Manifest, document, {}));
    document.document += " ";
    CHECK(!verify_signature(SignedKind::Manifest, document, {&key, 1}));
    CHECK(!verify_signature(SignedKind::Manifest, {"body", "zz"}, {&key, 1}));
    CHECK(!parse_public_key("00"));
}

void test_state() {
    UpdateState state;
    state.active_version = "1.0.0";
    state.channel = "stable";
    state.staged = SlotRef{Slot::B, "1.1.0", "stable"};
    state.failed = {"0.9.0"};
    note_highest(state, "stable", "1.1.0");
    note_highest(state, "stable", "1.0.5");
    CHECK(highest_seen(state, "stable") == "1.1.0");
    const auto decoded = decode_state(*encode_state(state));
    CHECK(decoded && decoded->staged && decoded->staged->version == "1.1.0" &&
          decoded->failed == state.failed);
    for (const char* bad : {"", "{}", "[1]", "{\"stateVersion\":1}"}) {
        CHECK(!decode_state(bad));
    }
    CHECK(can_transition(ClientPhase::Verifying, ClientPhase::Staged));
    CHECK(!can_transition(ClientPhase::Idle, ClientPhase::Applying));
    CHECK(client_phase_name(ClientPhase::HealthCheck) == "HealthCheck");
}

} // namespace

int main() {
    test_vectors();
    test_semver();
    test_paths();
    test_manifest_shape();
    test_signatures();
    test_state();
    return g_failures == 0 ? 0 : 1;
}
