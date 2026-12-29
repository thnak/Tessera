// SPDX-License-Identifier: MIT

#include "archive.hpp"
#include "formats.hpp"
#include "install_scripts.hpp"
#include "linux_desktop.hpp"
#include "tessera/harness/json_write.hpp"

#include <system_error>

namespace tessera::packaging {
namespace {

namespace fs = std::filesystem;

Result<void> emit(const fs::path& file, std::string_view bytes, BuildResult& result,
                  std::uint32_t mode = kModeFile) {
    if (auto done = write_file(file, bytes, mode); !done) {
        return done;
    }
    result.artifacts.push_back(file);
    return {};
}

Result<void> write_archive(const Tree& tree, const fs::path& file, const BuildOptions& options,
                           BuildResult& result) {
    const Result<std::string> tar = write_tar(tree, options.mtime);
    if (!tar) {
        return std::unexpected(tar.error());
    }
    const Result<std::string> packed = gzip(*tar);
    if (!packed) {
        return std::unexpected(packed.error());
    }
    return emit(file, *packed, result);
}

Result<fs::path> fresh_directory(const fs::path& directory) {
    std::error_code error;
    fs::remove_all(directory, error);
    fs::create_directories(directory, error);
    if (error) {
        return std::unexpected("cannot create " + directory.generic_string());
    }
    return directory;
}

// The install layout under `usr/lib/<id>` plus the desktop files under `usr/share`, for an image
// that is mounted read-only.
Tree app_dir(const Payload& payload) {
    const std::string& id = payload.identity.id;
    const std::string& name = payload.identity.name;
    Tree tree;
    append_under(tree, "usr/lib/" + id, payload.root);
    append_under(tree, "usr/share", payload.share);
    tree.push_back(Entry{"AppRun",
                         "#!/bin/sh\nexec \"$(dirname -- \"$(readlink -f -- \"$0\")\")/usr/lib/" +
                             id + "/" + name + "\" \"$@\"\n",
                         kModeExecutable});
    for (const Entry& entry : payload.share) {
        if (entry.path == "applications/" + id + ".desktop") {
            tree.push_back(Entry{id + ".desktop", entry.data});
        } else if (entry.path == "icons/hicolor/256x256/apps/" + id + ".png") {
            tree.push_back(Entry{id + ".png", entry.data});
            tree.push_back(Entry{".DirIcon", entry.data});
        } else if (entry.path == "icons/hicolor/scalable/apps/" + id + ".svg") {
            tree.push_back(Entry{id + ".svg", entry.data});
        }
    }
    return tree;
}

std::string flatpak_manifest(const Payload& payload, const BuildOptions& options) {
    using harness::JsonValue;
    const std::string& id = payload.identity.id;
    const std::string& name = payload.identity.name;
    const auto text = [](std::string value) { return JsonValue::string(std::move(value)); };
    JsonValue::Array finish{text("--share=ipc"), text("--socket=wayland"),
                            text("--socket=fallback-x11"), text("--device=dri")};
    if (payload.config.network) {
        finish.push_back(text("--share=network"));
    }
    JsonValue::Array commands{
        text("mkdir -p /app/lib/" + id + " /app/bin /app/share"),
        text("cp -a root/. /app/lib/" + id + "/"),
        text("chmod 755 /app/lib/" + id + "/" + name + " /app/lib/" + id + "/slots/a/" + name),
        text("ln -s ../lib/" + id + "/" + name + " /app/bin/" + name),
        text("cp -a share/. /app/share/")};
    const JsonValue manifest = JsonValue::object(
        {{"app-id", text(id)},
         {"runtime", text("org.freedesktop.Platform")},
         {"runtime-version", text(options.flatpak_runtime_version)},
         {"sdk", text("org.freedesktop.Sdk")},
         {"command", text(name)},
         {"finish-args", JsonValue::array(std::move(finish))},
         {"modules",
          JsonValue::array({JsonValue::object(
              {{"name", text(name)},
               {"buildsystem", text("simple")},
               {"build-commands", JsonValue::array(std::move(commands))},
               {"sources", JsonValue::array({JsonValue::object(
                               {{"type", text("dir")}, {"path", text("files")}})})}})})}});
    const auto json = harness::to_json(manifest);
    return json ? *json + "\n" : std::string(); // every string above is validated UTF-8
}

} // namespace

Result<void> build_tarball(const Payload& payload, const BuildOptions& options,
                           BuildResult& result) {
    const std::string stem = artifact_stem(payload);
    Tree tree;
    append_under(tree, stem + "/root", payload.root);
    tree.push_back(Entry{stem + "/install.sh", install_script(payload), kModeExecutable});
    tree.push_back(Entry{stem + "/uninstall.sh", uninstall_script(payload), kModeExecutable});
    return write_archive(tree, options.out / (stem + ".tar.gz"), options, result);
}

Result<void> build_portable(const Payload& payload, const BuildOptions& options,
                            BuildResult& result) {
    const std::string stem = artifact_stem(payload) + "-portable";
    Tree tree;
    append_under(tree, payload.identity.name, payload.root);
    if (payload.os == Os::Linux) {
        return write_archive(tree, options.out / (stem + ".tar.gz"), options, result);
    }
    const Result<std::string> zip = write_zip(tree, options.mtime, Compression::Deflate);
    if (!zip) {
        return std::unexpected(zip.error());
    }
    return emit(options.out / (stem + ".zip"), *zip, result);
}

Result<void> build_appimage(const Payload& payload, const BuildOptions& options,
                            BuildResult& result) {
    const fs::path squash = find_program("mksquashfs");
    if (squash.empty()) {
        return std::unexpected("AppImage needs mksquashfs (squashfs-tools) on PATH");
    }
    if (options.appimage_runtime.empty()) {
        return std::unexpected("AppImage needs the type 2 runtime: pass --appimage-runtime or set "
                               "TESSERA_APPIMAGE_RUNTIME (github.com/AppImage/type2-runtime)");
    }
    const Result<std::string> runtime = read_file(options.appimage_runtime);
    if (!runtime || !runtime->starts_with("\x7f"
                                          "ELF")) {
        return std::unexpected("the AppImage runtime is not an ELF file");
    }
    const Result<fs::path> work = fresh_directory(options.work / "appimage");
    if (!work) {
        return std::unexpected(work.error());
    }
    if (auto done = write_tree(*work / "AppDir", app_dir(payload)); !done) {
        return done;
    }
    const fs::path image = *work / "image.squashfs";
    const std::string time = std::to_string(options.mtime);
    // mksquashfs refuses its own time options while SOURCE_DATE_EPOCH is set.
    if (!run_command(
            "env -u SOURCE_DATE_EPOCH " + quote_argument(squash) + " " +
            quote_argument(*work / "AppDir") + " " + quote_argument(image) +
            " -root-owned -noappend -no-progress -quiet -no-xattrs -comp zstd -mkfs-time " + time +
            " -all-time " + time)) {
        return std::unexpected("mksquashfs failed");
    }
    const Result<std::string> body = read_file(image);
    if (!body) {
        return std::unexpected(body.error());
    }
    const fs::path file = options.out / (artifact_stem(payload) + ".AppImage");
    if (auto done = emit(file, *runtime + *body, result, kModeExecutable); !done) {
        return done;
    }
    return sign_file(options, file);
}

Result<void> build_flatpak(const Payload& payload, const BuildOptions& options,
                           BuildResult& result) {
    const std::string& id = payload.identity.id;
    const std::string stem = artifact_stem(payload) + "-flatpak";
    Tree tree;
    append_under(tree, stem + "/files/root", payload.root);
    append_under(tree, stem + "/files/share", payload.share);
    const std::string manifest = flatpak_manifest(payload, options);
    tree.push_back(Entry{stem + "/" + id + ".json", manifest});
    // The sources a repository (Flathub) or a build host takes: unpack and run flatpak-builder.
    if (auto done = write_archive(tree, options.out / (stem + ".tar.gz"), options, result); !done) {
        return done;
    }
    const fs::path builder = find_program("flatpak-builder");
    const fs::path flatpak = find_program("flatpak");
    if (builder.empty() || flatpak.empty()) {
        result.notes.push_back("flatpak: wrote the manifest and sources only; flatpak-builder is "
                               "not installed, so no .flatpak bundle was built");
        return {};
    }
    const Result<fs::path> work = fresh_directory(options.work / "flatpak");
    if (!work) {
        return std::unexpected(work.error());
    }
    if (auto done = write_tree(*work, tree); !done) {
        return done;
    }
    const fs::path file = options.out / (artifact_stem(payload) + ".flatpak");
    if (!run_command(quote_argument(builder) + " --force-clean --repo=" +
                     quote_argument(*work / "repo") + " " + quote_argument(*work / "build") + " " +
                     quote_argument(*work / stem / (id + ".json"))) ||
        !run_command(quote_argument(flatpak) + " build-bundle " + quote_argument(*work / "repo") +
                     " " + quote_argument(file) + " " + id)) {
        return std::unexpected("flatpak-builder failed (are the runtime and SDK installed?)");
    }
    result.artifacts.push_back(file);
    return {};
}

} // namespace tessera::packaging
