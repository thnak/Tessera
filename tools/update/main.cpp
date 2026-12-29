// SPDX-License-Identifier: MIT

// `tessera-update`: the release engineer's commands (keygen, publish, rotate, verify) and the
// client's steps by hand, for an administrator or a test of an install (fetch, boot, confirm).

#include "tessera/appfw/update/engine.hpp"
#include "tessera/appfw/update/publish.hpp"
#include "tool_support.hpp"

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace tessera::appfw::update;
using tool::Options;

constexpr const char* kUsage =
    "usage: tessera-update <command> [--option value]...\n"
    "  keygen  --secret <file>                       new key; prints the public key\n"
    "  publish --payload <dir> --release <dir> --secret <file> [--channel c] [--security yes]\n"
    "          [--min-os v] [--notes-url u] [--downgrade-from v]\n"
    "  rotate  --release <dir> --secret <file> --app <id> --sequence <n> --new-key <hex>\n"
    "  verify  --release <dir> --key <hex>\n"
    "  fetch   --root <dir> --app <id> --platform <p> --key <hex> --source <https|folder>\n"
    "          [--channel c] [--auto yes]            check, download and stage\n"
    "  approve|boot|confirm --root <dir> --app <id> --platform <p> --key <hex> [--version v]\n";

int fail(const std::string& message) {
    std::fprintf(stderr, "tessera-update: %s\n", message.c_str());
    return 1;
}

int fail(const UpdateError& error) {
    return fail(error.rule + ": " + error.message);
}

int keygen(Options& options, tessera::hal::FileSystem& files) {
    const auto seed = tool::random_seed();
    if (!seed || files.exists(options["secret"]) ||
        !tool::write_secret(options["secret"], to_hex(*seed) + "\n")) {
        return fail("cannot create the secret file (it is never overwritten)");
    }
    std::printf("%s\n", to_hex(public_key(*seed)).c_str());
    return 0;
}

int publish(Options& options, tessera::hal::FileSystem& files) {
    const auto seed = tool::read_seed(files, options["secret"]);
    if (!seed) {
        return fail("cannot read the secret key");
    }
    PublishRequest request;
    request.payload_dir = options["payload"];
    request.release_dir = options["release"];
    request.channel = options.count("channel") != 0 ? options["channel"] : "stable";
    request.security = options["security"] == "yes";
    request.min_os = options["min-os"];
    request.notes_url = options["notes-url"];
    request.downgrade_from = options["downgrade-from"];
    const auto manifest = publish_release(request, *seed, files);
    if (!manifest) {
        return fail(manifest.error());
    }
    std::printf("published %s on %s: %zu files\n", manifest->version.c_str(),
                manifest->channel.c_str(), manifest->files.size());
    return 0;
}

int rotate(Options& options, tessera::hal::FileSystem& files) {
    const auto seed = tool::read_seed(files, options["secret"]);
    KeyRotation rotation{options["app"], 0, {options["new-key"]}};
    rotation.sequence = std::strtoull(options["sequence"].c_str(), nullptr, 10);
    const auto encoded = encode_rotation(rotation);
    if (!seed || !encoded || !parse_rotation(*encoded) || rotation.sequence == 0) {
        return fail("bad secret, sequence or key");
    }
    const SignedDocument document = sign_document(SignedKind::Rotation, *encoded, *seed);
    const std::string path =
        options["release"] + "/keys/rotation-" + std::to_string(rotation.sequence) + ".json";
    if (!files.write(path + ".sig", document.signature) || !files.write(path, document.document)) {
        return fail("cannot write the rotation");
    }
    return 0;
}

int verify(Options& options, tessera::hal::FileSystem& files) {
    const auto key = parse_public_key(options["key"]);
    if (!key) {
        return fail(key.error());
    }
    const auto problems = verify_release_folder(options["release"], {&*key, 1}, files);
    for (const std::string& problem : problems) {
        std::fprintf(stderr, "%s\n", problem.c_str());
    }
    if (problems.empty()) {
        std::puts("ok");
    }
    return problems.empty() ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string name = argv[i];
        if (!name.starts_with("--")) {
            return fail(kUsage);
        }
        options[name.substr(2)] = argv[i + 1];
    }
    const std::string command = argc > 1 ? argv[1] : "";
    const auto files = tessera::hal::create_native_file_system();
    if (command == "keygen") {
        return keygen(options, *files);
    }
    if (command == "publish") {
        return publish(options, *files);
    }
    if (command == "rotate") {
        return rotate(options, *files);
    }
    if (command == "verify") {
        return verify(options, *files);
    }
    if (command == "fetch" || command == "approve" || command == "boot" || command == "confirm") {
        return tool::client_command(command, options, *files);
    }
    std::fputs(kUsage, stderr);
    return 2;
}
