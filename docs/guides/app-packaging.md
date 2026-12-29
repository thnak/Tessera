# Packaging an app

Status: how-to for [`packaging-v1.md`](../specs/packaging-v1.md), which is normative.

## 1. Build, then package

```bash
tessera new hello-app --template settings   # add a font under assets/fonts
cd hello-app
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DTESSERA_SOURCE_DIR=<checkout>
cmake --build build --target hello-app
tessera package --project . --build build
ls dist
```

`tessera` is the CLI target `tessera_harness_cli` of the framework build; an installed SDK has
`bin/tessera_package` with the same options. Set a real `app.id`, `publisher` and icon first
([identity guide](app-identity.md)).

Choose formats with `--format tar,appimage`. `tessera package --help` lists the options.

## 2. Declare what the app owns

```json
"package": {
  "protocols": ["hello"],
  "fileAssociations": [
    { "extension": "hello", "mimeType": "application/x-hello", "name": "Hello document" }
  ],
  "data": [
    { "kind": "cache", "path": "com.acme.hello" },
    { "kind": "settings", "path": "com.acme.hello" },
    { "kind": "documents", "path": "Hello" }
  ]
}
```

Uninstall removes caches, keeps settings and documents, and offers to remove them. List every
directory the app writes: what is not declared is never deleted.

## 3. Linux

```bash
tar xzf dist/hello-app-0.1.0-linux-x86_64.tar.gz
./hello-app-0.1.0-linux-x86_64/install.sh            # for you, no root
~/.local/opt/com.acme.hello/uninstall.sh             # add --purge to remove your data too
```

- **Portable:** unpack `-portable.tar.gz` anywhere and run `hello-app/hello-app`.
- **AppImage:** install `squashfs-tools`, download the
  [type 2 runtime](https://github.com/AppImage/type2-runtime/releases) and pass
  `--appimage-runtime`; read the license note in the spec (section 5).
- **Flatpak:** unpack `-flatpak.tar.gz` on a host with the freedesktop runtime and SDK and run
  `flatpak-builder --user --install build <id>.json`.

The Vulkan loader and a driver come from the system (or the Flatpak runtime). A binary built on a
newer distribution does not run on an older glibc: build on the oldest one you support.

With `updates.enabled`, a newly applied version is kept once it presents its first frame; nothing to
write in the app. To decide later yourself, see "Health report" in
[the update spec](../specs/updates-and-distribution-v1.md#65-install-layout-apply-and-rollback).

## 4. Windows

Build on Windows, then `tessera package --project . --build build\Release`. For a signed release:

```bash
tessera package --project . --build build \
  --sign-command "signtool sign /fd SHA256 /tr <timestamp-url> /td SHA256 /a {file}"
```

The MSIX publisher must equal the certificate subject (`package.msixPublisher`). The MSI needs
WiX 3 (`candle`, `light`) on `PATH`, or build it from `-wix.zip`. MSIX logos need a tool built with
ThorVG.
