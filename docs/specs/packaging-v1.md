# Packaging v1: `tessera package`, the install layout and the formats

Status: implemented for the Linux formats; the Windows formats are generated and checked on Linux
and have not run on Windows (section 8). Issue #1863. How to use it:
[`app-packaging.md`](../guides/app-packaging.md). Update flow:
[`updates-and-distribution-v1.md`](updates-and-distribution-v1.md). Identity (names, icons, id):
[`app-identity-v1.md`](app-identity-v1.md). The framework's own release archive is a different
thing ([`packaging.md`](../guides/packaging.md) section 5).

Terms: **payload** is the files of one app version; **slot** is a directory holding one payload;
**launcher** is the small program that starts the active slot; **SBOM** is a software bill of
materials.

## 1. Command

`tessera package` (also installed in an SDK as `tessera_package`) takes a project directory and a
built executable and writes artifacts and a `SHA256SUMS` file into `--out` (default
`<project>/dist`). It builds nothing. Artifact names are
`<app.name>-<app.version>-<os>-<arch><suffix>`, with `<os>-<arch>` as in the release manifests
(`linux-x86_64`, `windows-x86_64`).

Output is deterministic for the same inputs: entries are sorted, owned by uid 0 and stamped with
`SOURCE_DATE_EPOCH` (default 1980-01-01). The MSI is the exception: its compiler writes its own
ids and times.

With no `--format`, every format of the platform is built and one whose host tool is missing is
reported and skipped. A format named in `--format` that cannot be built is an error.

## 2. Install layout

Every format carries the same tree, which is the one the updater switches
([updates](updates-and-distribution-v1.md) section 3, "new dir/slot"):

| Path | Content | Written by |
|---|---|---|
| `<name>[.exe]` | launcher; shortcuts and links point here | installer |
| `current` | `a` or `b` and a newline; switched by writing a temporary file and renaming it | installer, updater |
| `slots/a/` | payload | installer |
| `slots/b/` | next payload | updater only |

A slot holds `<name>[.exe]`, the resource directories of the project (`assets/`, `locales/`,
`packages/`, `ui/`, without `.tsx`, `.ts`, `.jsx`, `.js`, `.cpp`, `.hpp`, `.h`), the paths of
`package.include`, `licenses/`, on Linux `share/` (desktop entry, icons, MIME types), and
`payload.json`:

```json
{"manifestVersion": 1, "id": "com.acme.notes", "version": "1.2.0", "platform": "linux-x86_64",
 "executable": "notes", "data": [{"kind": "cache", "path": "com.acme.notes"}],
 "files": [{"path": "notes", "size": 1, "sha256": "..."}]}
```

`files` lists every file of the slot except `payload.json`. Every path is printable ASCII,
`/`-separated and relative; no component ends in `.` or a space or is a Windows device name, none
ends in `.part`, and none starts with `.tessera`. A project file that breaks this fails the run, as
does a symbolic link.

The launcher reads `current`, sets the working directory to that slot (the app reads its resources
relative to it), sets `TESSERA_LAUNCH_CWD` to the directory it was started from, and starts
`slots/<current>/<its own file name>`. A relative path argument therefore resolves in the slot.

With `updates.enabled` in `tessera.json` the payload carries `updater.json`, and the launcher runs the
updater's `launch_boot` first: it applies a consented update and rolls a twice-failed one back
([updates](updates-and-distribution-v1.md) section 6.5). The app host reports the new version
healthy after its first presented frame. AppImage, Flatpak and MSIX installs run with the updater
off.

Licenses: `slots/a/licenses/` holds `LICENSE`, `THIRD_PARTY_NOTICES.md`,
`THIRD_PARTY_LICENSES.txt` and `sbom.spdx.json` of the framework
([packaging](../guides/packaging.md) section 5), and `APP-LICENSE` when the project has a
`LICENSE`. A run without the four framework files fails.

## 3. The `package` table of `tessera.json`

Optional; an unknown member is an error.

| Field | Type | Default | Notes |
|---|---|---|---|
| `include` | string[] | `[]` | extra project-relative files or directories, copied whole |
| `data` | `{kind, path}`[] | see below | `kind`: `cache`, `settings`, `documents`; `path` is relative to the platform base of the kind |
| `protocols` | string[] | `[]` | URI schemes the app opens |
| `fileAssociations` | `{extension, mimeType, name}`[] | `[]` | `extension` without the dot |
| `perMachine` | boolean | `false` | allows a per-machine install (`--system`, the second MSI) |
| `network` | boolean | `false` | Flatpak `--share=network` |
| `msixPublisher` | string | unsigned subject | the signing certificate's subject, `CN=...` |

Path segments are letters, digits, space, `.`, `_`, `-`, never `.` or `..`: an uninstaller deletes
them. With no `data`, the app declares cache, settings and documents directories named by `app.id`,
and a second cache directory named by the window title as the framework's image cache writes it.

## 4. Install and uninstall (Linux tarball)

`install.sh` installs for the current user without elevation:

| What | Where |
|---|---|
| layout | `~/.local/opt/<id>/` |
| command | `~/.local/bin/<name>` (a link; an unrelated file there is left alone) |
| desktop entry, icons, MIME types | `$XDG_DATA_HOME` (default `~/.local/share`) |

`install.sh --system` (only with `perMachine`, as root) uses `/opt/<id>`, `/usr/local/bin` and
`/usr/local/share`; `TESSERA_SYSTEM_PREFIX` stages it under another root. A directory the installer
did not make is never overwritten. A reinstall replaces the slots and the updater's state files.

`uninstall.sh` (in the install directory) removes the program, the updater's files (`slots/b`,
`state.json`, its lock and temporary files), the desktop files and the **caches**.
Settings and documents are **kept** unless `--purge` is given or the answer at the prompt is yes;
without a terminal they are kept. A per-machine uninstall touches no user's data. Base directories:
cache `$XDG_CACHE_HOME`, settings `$XDG_CONFIG_HOME`, documents `$XDG_DATA_HOME`.

## 5. Formats

| Format | Artifact | Needs on the packaging host |
|---|---|---|
| 5.1 `tar` | `.tar.gz`: `root/`, `install.sh`, `uninstall.sh` | nothing |
| 5.2 `portable` | `-portable.tar.gz` (Linux), `-portable.zip` (Windows): the layout | nothing |
| 5.3 `appimage` | `.AppImage` | `mksquashfs` and a type 2 runtime file |
| 5.4 `flatpak` | `-flatpak.tar.gz` (manifest and sources); `.flatpak` when built | `flatpak-builder`, runtime and SDK for the bundle |
| 5.5 `msix` | `.msix` | the ThorVG rasterizer in the tool (logos) |
| 5.6 `msi` | `-wix.zip` (WiX v3 source); `.msi` when compiled; `-machine` variants | `wixl`, or WiX 3 `candle` and `light` |

**MSI.** `wixl` has no `RemoveFile` element, so an `.msi` it builds leaves the updater's state files
behind on reinstall and uninstall. The `-wix.zip` source keeps those rows, and `candle` and `light`
build an installer that removes them.

**AppImage.** The runtime file is prepended to a zstd SquashFS. Owner decision (2026-12-29):
AppImage stays supported; the publisher supplies the runtime (`--appimage-runtime`) and takes on
its LGPL libfuse obligations; Tessera does not bundle it. The upstream type 2 runtime is MIT but
statically links libfuse (LGPL-2.1), so an AppImage distributes LGPL code next to the app.

**Flatpak.** Runtime `org.freedesktop.Platform`, with `--device=dri`, Wayland with X11 fallback,
and `--share=network` only on request.

**MSIX.** Stored (uncompressed) entries with a SHA-256 block map; capability `runFullTrust`;
protocols and file associations as manifest extensions. The identity name is `app.id` with `_`
replaced by `-`, cut to 50 characters. Without `msixPublisher` the publisher carries the unsigned
OID, which Windows 11 installs only with `Add-AppxPackage -AllowUnsigned`.

**MSI.** Per-user into `%LOCALAPPDATA%\\Programs\\<display name>` with no elevation; with
`perMachine`, a second installer into `Program Files` for Group Policy. Major upgrades replace the
previous version. It adds a Start menu shortcut, protocol handlers and file associations. It does
not remove caches or the updater's `slots/b`; it does remove the updater's state files, on install
and uninstall, so an upgrade starts from what it installed.

## 6. Signing

`--sign-command "<command> {file}"` runs on each executable before it is packaged (so
`payload.json` hashes the signed bytes) and on the finished AppImage, MSIX and MSI. A failing
command fails the run. Without it nothing is signed; release manifest signing is the updater's.

## 7. Verification

`scripts/ci/package_e2e.py` scaffolds an app, builds and packages it, installs, renders
(`--capture`, against the scaffold golden), switches slots, applies signed updates through the installed launcher (rolling back one that fails
before its first frame and keeping one the launched app confirms, so it needs a display),
uninstalls the Linux formats, and
checks the Windows formats from stand-in PE files. CI runs it in the `new-project-capture` job.
`tests/unit/package_tests.cpp` covers the archive writers and the `package` table.

## 8. Not done

- Nothing has been installed on Windows. MSIX was unpacked by Microsoft's MSIX SDK on Linux
  (block map and manifest validation, signature skipped); the MSI was built and read by msitools.
- The Flatpak bundle has not been built or run in a sandbox.
- The bootstrapper with TSX installer pages, its size budget and its goldens.
- Version resources on the Windows launcher; notarization and macOS formats.
- `tessera package` writes no signed release folder: `tessera-update publish` makes one from a
  payload, and `tessera package verify` checks it
  ([updates](updates-and-distribution-v1.md) sections 6.4-6.6).
