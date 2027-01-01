// SPDX-License-Identifier: MIT
//
// The whole flow against a fake share and fake HTTP: check, stage, apply at the next launch,
// health, rollback, resume, and every refusal.

#include "update_test_support.hpp"

using namespace update_test;

namespace {

void test_apply_and_confirm() {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    const auto result = world.fetch();
    CHECK(result && result->offer && result->decision.apply_mode == "prompt");
    CHECK(world.state().staged.has_value());
    CHECK(world.host.executables.contains(World::slot("b") + "/notes.part") == false);
    CHECK(world.host.executables.contains(World::slot("b") + "/notes"));

    const LaunchInfo first = world.boot();
    CHECK(first.action == BootAction::Apply);
    CHECK(first.version == "1.1.0");
    CHECK(first.executable == World::slot("b") + "/notes");
    CHECK(world.fs.files[std::string(kRoot) + "/current"] == "b\n");
    CHECK(confirm_healthy(world.install(), world.fs, world.host, "1.1.0").has_value());
    CHECK(world.boot().action == BootAction::Launch);
    CHECK(world.boot().version == "1.1.0");
    CHECK(world.fetch()->decision.kind == DecisionKind::UpToDate);
}

void test_two_failed_launches_roll_back() {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    CHECK(world.fetch().has_value());
    CHECK(world.boot().action == BootAction::Apply);  // failed launch 1
    CHECK(world.boot().action == BootAction::Launch); // failed launch 2
    // Nothing may overwrite the rollback target while the check is pending.
    CHECK(world.publish("1.2.0").has_value());
    const auto pending = world.fetch();
    CHECK(!pending && pending.error().rule == "update.health-pending");
    const LaunchInfo back = world.boot();
    CHECK(back.action == BootAction::Rollback);
    CHECK(back.version == "1.0.0");
    CHECK(back.executable == World::slot("a") + "/notes");
    CHECK(world.fs.files[std::string(kRoot) + "/current"] == "a\n");
    CHECK(has_failed(world.state(), "1.1.0"));

    CHECK(world.publish("1.1.0").has_value()); // the same bytes again change nothing
    World again;
    CHECK(again.publish("1.1.0").has_value());
    CHECK(again.fetch().has_value());
    (void)again.boot();
    (void)again.boot();
    (void)again.boot();
    const auto refused = again.fetch();
    CHECK(refused && refused->decision.reason == "update.rolled-back");
}

void test_consent_and_unsaved_work() {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    EngineConfig ask = world.engine_config();
    ask.auto_apply = false;
    CHECK(world.fetch(ask).has_value());
    CHECK(world.boot().action == BootAction::Launch); // staged, not agreed to
    const auto unsaved = approve_staged(world.install(), world.fs, world.host, true);
    CHECK(!unsaved && unsaved.error().rule == "update.unsaved-work");
    CHECK(world.boot().action == BootAction::Launch);
    CHECK(approve_staged(world.install(), world.fs, world.host, false).has_value());
    CHECK(world.boot().action == BootAction::Apply);
}

void test_bad_signatures_and_tampering() {
    {
        World world;
        const Seed stranger = test_seed(9);
        CHECK(world.publish("1.1.0", {}, &stranger).has_value());
        const auto result = world.fetch();
        CHECK(!result && result.error().code == UpdateErrorCode::BadSignature);
        CHECK(!world.state().staged);
    }
    {
        World world;
        CHECK(world.publish("1.1.0").has_value());
        auto& manifest =
            world.fs.files[std::string(kShare) + "/manifests/stable-linux-x86_64.json"];
        manifest.insert(manifest.size() - 2, " ");
        const auto result = world.fetch();
        CHECK(!result && result.error().code == UpdateErrorCode::BadSignature);
    }
    {
        World world;
        CHECK(world.publish("1.1.0").has_value());
        world.fs.files[std::string(kShare) + "/releases/1.1.0/linux-x86_64/notes"] = "evil   1.1.0";
        const auto result = world.fetch();
        CHECK(!result && result.error().code == UpdateErrorCode::HashMismatch);
        CHECK(!world.state().staged);
        CHECK(world.boot().version == "1.0.0");
    }
    // Changed after staging: the launch refuses the slot.
    for (const bool extra : {false, true}) {
        World world;
        CHECK(world.publish("1.1.0").has_value());
        CHECK(world.fetch().has_value());
        world.fs.files[World::slot("b") + (extra ? "/planted.so" : "/notes")] = "evil";
        const LaunchInfo info = world.boot();
        CHECK(info.action == BootAction::Launch);
        CHECK(info.version == "1.0.0");
        CHECK(info.rejected == "slot.verify");
        CHECK(!world.state().staged);
    }
}

void test_downgrade_and_replay() {
    World world;
    CHECK(world.publish("0.9.0").has_value());
    CHECK(world.fetch()->decision.reason == "channels.downgrade");

    // A signed downgrade is honoured only when the app's channel file allows signed downgrades,
    // and only from the version it names.
    PublishRequest back;
    back.downgrade_from = "1.0.0";
    CHECK(world.publish("0.8.0", back).has_value());
    CHECK(world.fetch()->decision.reason == "channels.downgrade");
    EngineConfig allowed = world.engine_config();
    allowed.channels.signed_downgrades = true;
    CHECK(world.fetch(allowed)->decision.kind == DecisionKind::Offer);

    // Replay: after 1.2.0 was seen, the server offering the older 1.1.0 again is refused.
    World replay;
    CHECK(replay.publish("1.1.0").has_value());
    const auto old_files = replay.fs.files;
    const std::string manifest = std::string(kShare) + "/manifests/stable-linux-x86_64.json";
    const std::string old_manifest = old_files.at(manifest);
    const std::string old_signature = old_files.at(manifest + ".sig");
    CHECK(replay.publish("1.2.0").has_value());
    EngineConfig ask = replay.engine_config();
    ask.auto_apply = false;
    CHECK(replay.fetch(ask).has_value());
    replay.fs.files[manifest] = old_manifest;
    replay.fs.files[manifest + ".sig"] = old_signature;
    CHECK(replay.fetch()->decision.reason == "channels.downgrade");
}

void test_downgrade_then_newer() {
    World world;
    CHECK(world.publish("1.2.0").has_value());
    CHECK(world.fetch().has_value());
    CHECK(world.boot().version == "1.2.0");
    CHECK(confirm_healthy(world.install(), world.fs, world.host, "1.2.0").has_value());
    PublishRequest back;
    back.downgrade_from = "1.2.0";
    CHECK(world.publish("1.1.0", back).has_value());
    EngineConfig allowed = world.engine_config();
    allowed.channels.signed_downgrades = true;
    CHECK(world.fetch(allowed).has_value());
    CHECK(world.boot().version == "1.1.0");
    CHECK(confirm_healthy(world.install(), world.fs, world.host, "1.1.0").has_value());
    CHECK(world.publish("1.1.1").has_value());
    CHECK(world.fetch()->decision.kind == DecisionKind::Offer);
}

void test_tampered_slot_is_downloaded_again() {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    CHECK(world.fetch().has_value());
    world.fs.files[World::slot("b") + "/planted.so"] = "evil";
    CHECK(world.boot().rejected == "slot.verify");
    const auto first = world.fetch();
    CHECK(!first && first.error().rule == "slot.verify");
    CHECK(world.fetch().has_value());
    CHECK(!world.fs.files.contains(World::slot("b") + "/planted.so"));
    CHECK(world.boot().version == "1.1.0");
}

void test_corrupt_and_unreadable_state() {
    World world;
    const std::string state = std::string(kRoot) + "/state.json";
    world.fs.files[state] = "{";
    CHECK(world.boot().version == "1.0.0");
    CHECK(load_state(world.install(), world.fs).has_value()); // rebuilt
    world.fs.files[state] = std::string(2 * 1024 * 1024, 'x');
    CHECK(world.boot().version == "1.0.0");
    CHECK(world.fs.files[state].size() == 2 * 1024 * 1024); // left alone
}

void test_wrong_identity_and_channels() {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    EngineConfig other = world.engine_config();
    other.install.id = "com.example.other";
    const auto wrong = world.fetch(other);
    CHECK(!wrong && wrong.error().rule == "manifest.identity");

    PublishRequest beta;
    beta.channel = "beta";
    CHECK(world.publish("1.3.0-beta.1", beta).has_value());
    // The beta manifest copied over the stable one is still signed, and still refused.
    const std::string folder = std::string(kShare) + "/manifests/";
    world.fs.files[folder + "stable-linux-x86_64.json"] =
        world.fs.files[folder + "beta-linux-x86_64.json"];
    world.fs.files[folder + "stable-linux-x86_64.json.sig"] =
        world.fs.files[folder + "beta-linux-x86_64.json.sig"];
    const auto swapped = world.fetch();
    CHECK(!swapped && swapped.error().rule == "manifest.identity");

    EngineConfig target = world.engine_config();
    target.target_channel = "beta";
    CHECK(world.fetch(target)->decision.reason == "channels.transition-direction");
    target.channel_consent = true;
    CHECK(world.fetch(target)->decision.kind == DecisionKind::Offer);
}

void test_min_os_and_empty_source() {
    World world;
    const auto empty = world.fetch(); // nothing published: an error, not a decision
    CHECK(!empty && empty.error().code == UpdateErrorCode::Unavailable);
    PublishRequest needs;
    needs.min_os = "10.0.19041";
    CHECK(world.publish("1.1.0", needs).has_value());
    EngineConfig old = world.engine_config();
    old.os_version = "10.0.17763";
    CHECK(world.fetch(old)->decision.reason == "update.min-os");
    old.os_version = "10.0.22000";
    CHECK(world.fetch(old)->decision.kind == DecisionKind::Offer);
}

// A source that gives up after a number of reads: the share was unplugged.
class Unplugged final : public UpdateSource {
public:
    Unplugged(UpdateSource& inner, int reads)
        : inner_(inner),
          left_(reads) {}
    std::expected<std::string, UpdateError>
    read(std::string_view relative, std::uint64_t offset, std::size_t max_bytes,
         const tessera::runtime::CancellationToken& token) override {
        offsets.push_back(offset);
        if (left_-- <= 0) {
            return std::unexpected(
                UpdateError{UpdateErrorCode::Unavailable, "source.unavailable", "gone"});
        }
        return inner_.read(relative, offset, max_bytes, token);
    }
    std::vector<std::uint64_t> offsets;

private:
    UpdateSource& inner_;
    int left_;
};

void test_interrupted_download_resumes() {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    const auto share = world.source();
    for (int reads = 2; reads < 30; reads += 3) {
        Unplugged flaky(*share, reads);
        UpdateEngine engine(world.engine_config(), world.fs, world.host, flaky);
        const auto checked = engine.check({});
        if (!checked || !checked->offer) {
            continue;
        }
        const auto staged = engine.stage(*checked->offer, {});
        if (!staged) {
            CHECK(staged.error().code == UpdateErrorCode::Unavailable);
            CHECK(!world.state().staged);
        }
    }
    // Each attempt continued where the last stopped, so the whole payload is there by now.
    Unplugged steady(*share, 1000);
    UpdateEngine engine(world.engine_config(), world.fs, world.host, steady);
    const auto checked = engine.check({});
    CHECK(checked && checked->offer && engine.stage(*checked->offer, {}).has_value());
    CHECK(steady.offsets.size() <= 4); // manifest, signature, rotation probe
    CHECK(world.boot().version == "1.1.0");
}

void test_offline_cancel_disk_full_and_disabled() {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    world.fs.offline.insert(std::string(kShare));
    const auto offline = world.fetch();
    CHECK(!offline && offline.error().code == UpdateErrorCode::Unavailable);
    world.fs.offline.clear();

    const auto share = world.source();
    UpdateEngine engine(world.engine_config(), world.fs, world.host, *share);
    const auto checked = engine.check({});
    CHECK(checked && checked->offer);
    tessera::runtime::CancellationSource cancel;
    cancel.cancel();
    const auto cancelled = engine.stage(*checked->offer, cancel.token());
    CHECK(!cancelled && cancelled.error().code == UpdateErrorCode::Cancelled);

    world.fs.free_bytes = 20;
    const auto full = engine.stage(*checked->offer, {});
    CHECK(!full && full.error().code == UpdateErrorCode::Io);
    world.fs.free_bytes = -1;
    CHECK(!world.state().staged);
    CHECK(engine.stage(*checked->offer, {}).has_value());

    InstallConfig off = world.install();
    off.enabled = false;
    const auto kept = launch_boot(off, world.fs, world.host);
    CHECK(kept && kept->action == BootAction::Launch && kept->version == "1.0.0");
}

void test_concurrency() {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    {
        const auto other = world.host.lock(std::string(kRoot) + "/stage.lock");
        const auto busy = world.fetch();
        CHECK(!busy && busy.error().code == UpdateErrorCode::Busy);
    }
    CHECK(world.fetch().has_value());
    {
        const auto other = world.host.lock(std::string(kRoot) + "/state.lock");
        const LaunchInfo info = world.boot(); // launches what is current, changes nothing
        CHECK(info.version == "1.0.0" && world.state().staged.has_value());
    }
    // A process that started before the apply must not download over itself.
    CHECK(world.boot().action == BootAction::Apply);
    CHECK(confirm_healthy(world.install(), world.fs, world.host, "1.1.0").has_value());
    CHECK(world.publish("1.2.0").has_value());
    EngineConfig stale = world.engine_config();
    stale.running_version = "1.0.0";
    const auto refused = world.fetch(stale);
    CHECK(!refused && refused.error().rule == "update.restart-first");
}

void test_key_rotation() {
    World world;
    const Seed next = test_seed(11);
    const auto rotation = encode_rotation({"com.example.notes", 1, {to_hex(public_key(next))}});
    const auto signed_rotation = sign_document(SignedKind::Rotation, *rotation, world.seed);
    const std::string path = std::string(kShare) + "/keys/rotation-1.json";
    world.fs.files[path] = signed_rotation.document;
    world.fs.files[path + ".sig"] = signed_rotation.signature;
    CHECK(world.publish("1.1.0", {}, &next).has_value());
    CHECK(world.fetch().has_value());
    CHECK(world.boot().version == "1.1.0");
    CHECK(world.state().rotations.size() == 1);
    CHECK(confirm_healthy(world.install(), world.fs, world.host, "1.1.0").has_value());
    // The replaced key no longer signs anything.
    CHECK(world.publish("1.2.0").has_value());
    const auto old_key = world.fetch();
    CHECK(!old_key && old_key.error().code == UpdateErrorCode::BadSignature);

    // A later build pins the new key and says which rotations it already includes.
    World repinned;
    repinned.fs.files[path] = signed_rotation.document;
    repinned.fs.files[path + ".sig"] = signed_rotation.signature;
    CHECK(repinned.publish("1.1.0", {}, &next).has_value());
    EngineConfig pinned = repinned.engine_config();
    pinned.install.keys = {public_key(next)};
    pinned.install.key_sequence = 1;
    CHECK(repinned.fetch(pinned)->decision.kind == DecisionKind::Offer);

    // A rotation the trusted keys did not sign, and a stored one edited on disk, are refused.
    World forged;
    const Seed thief = test_seed(12);
    const auto bad = sign_document(
        SignedKind::Rotation,
        *encode_rotation({"com.example.notes", 1, {to_hex(public_key(thief))}}), thief);
    forged.fs.files[path] = bad.document;
    forged.fs.files[path + ".sig"] = bad.signature;
    CHECK(forged.publish("1.1.0", {}, &thief).has_value());
    const auto refused = forged.fetch();
    CHECK(!refused && refused.error().code == UpdateErrorCode::BadSignature);
    UpdateState tampered = forged.state();
    tampered.rotations = {bad};
    CHECK(trusted_keys(forged.install(), tampered).sequence == 0);
}

} // namespace

int main() {
    test_apply_and_confirm();
    test_two_failed_launches_roll_back();
    test_consent_and_unsaved_work();
    test_bad_signatures_and_tampering();
    test_downgrade_and_replay();
    test_downgrade_then_newer();
    test_tampered_slot_is_downloaded_again();
    test_corrupt_and_unreadable_state();
    test_wrong_identity_and_channels();
    test_min_os_and_empty_source();
    test_interrupted_download_resumes();
    test_offline_cancel_disk_full_and_disabled();
    test_concurrency();
    test_key_rotation();
    return g_failures == 0 ? 0 : 1;
}
