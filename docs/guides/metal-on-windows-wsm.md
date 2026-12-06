# Trying the Metal backend on a Windows dev box (WSM)

Task guide for a fast, **non-authoritative** edit-build-run loop for the native Metal backend
([ADR-053](../../decisions/ADR-053-native-metal-backend.md), [its README](../../src/rendering/backend/metal/README.md))
without a Mac. The backend is described in [Metal backend](../design/gpu/metal-backend.md); the tier
and conformance rules are in [Writing a backend](writing-a-backend.md).

This is an optional local convenience. It is not a CI lane, not a source of goldens and not a
performance reference. The reference lane is the `metal` job
(`gh workflow run macOS --ref <branch> -f metal_only=true`).

## 1. What WSM is and how its Metal works

[WSM](https://github.com/mxhm11cr/WSM) (Apache-2.0, third-party) runs an x86-64 macOS guest under
QEMU with WHPX and shows guest windows as Windows windows. It says it is not yet stable. The GPU is
not WSM's: it comes from [reims-vgpu](https://github.com/steelbrain/reims-vgpu) and
[metal2vulkan](https://github.com/steelbrain/metal2vulkan) (both GPL-2.0-or-later OR
LGPL-3.0-or-later), whose docs (`docs/architecture.md`, `docs/accuracy-ledger.md`,
`docs/REFUSALS.md`, `docs/METAL-COVERAGE.md`) are the place to look.

```text
guest app -> Apple's Metal framework (real) + reims Metal bundle -> reims-graphics PCI device
  -> libreims_vgpu on the host -> metal2vulkan-runtime (AIR -> SPIR-V) -> the host's Vulkan driver
```

So the front half is Apple's: API misuse, the MSL compiler and the framework's checks come from
macOS. Only the device underneath is replaced. The guest needs macOS 26.4 or later.

## 2. What it can and cannot tell you

| Question | Trust WSM? |
| --- | --- |
| Does the `.mm` code compile with AppleClang and libc++? | Yes |
| Does it link, and do the mapping and MSL tables build? | Yes |
| Does the Metal API complain (bad descriptor, MSL compile error)? | Partly. The debug layer's device checks run (they caught a real texture storage-mode bug), but turning `MTL_DEBUG_LAYER`/`MTL_SHADER_VALIDATION` on makes the first command buffer abort: the layer calls `-[RgfxCmdBuffer isStatEnabled]`, which reims-graphics does not implement. That is the guest driver, not Tessera |
| Does it crash? | Maybe the translation layer, not us: reproduce elsewhere first |
| Are pixels right (conformance, `tolerance.json`)? | **No.** metal2vulkan records where its answers differ from Metal's (`accuracy-ledger.md`) |
| Is it fast? | **No** |
| Does `nextDrawable`/`presentDrawable:` work? | Yes, observed with `metal_window_probe`: clear, a storage-buffer triangle and a blit all presented every frame and the pixels matched. Run from an SSH session it reaches the guest's logged-in window server. `screencapture` does not work there; read a window's pixels with WSM's `POST /api/stream/dump` (body: the `wid` from `GET /api/stream/windows`, file in `cache\\tmp`) |

The classic Metal calls the backend uses (render encoder, blit copies, `replaceRegion`, samplers,
`newSharedEvent`, blending) are listed as implemented in metal2vulkan's coverage table; only the
`MTL4*` API is missing, and Tessera does not use it. Goldens still come from lavapipe only
(ADR-009, ADR-053 decision 3).

## 3. Before you install

- **Licence.** Running macOS on non-Apple hardware is outside Apple's macOS licence. That is your
  call for private debugging; keep it out of CI, shared scripts and release steps.
- **Trust.** The WSM repository holds the host C++, guest scripts and QEMU patches. The installer also
  ships prepared runtime binaries and firmware that are not in the repository, so the `.exe` cannot be
  rebuilt from it. The upstream `reims-ctl` install builds from source and is the more transparent
  route, at the cost of WSM's window integration. Prefer a spare machine or a disposable Windows VM
  with WHPX.
- **Cost.** About 20 GB of disk (the macOS download alone is about 19.7 GB), 6 GB of RAM minimum, a
  Vulkan GPU, and 40-60 minutes of first setup. The default guest is 4 vCPU and 4 GB; raise it in
  WSM's settings for builds, within the project's build-core limit.

## 4. Connections and mounts

Checked on a live install (WSM 0.2.5) by reading `wsmd`'s listeners and the source; nothing was
started or changed.

| What | Where | Notes |
| --- | --- | --- |
| `wsmd` HTTP API | `127.0.0.1:17421` | loopback only |
| Windows drives share (WebDAV) | `127.0.0.1:17422` | loopback, random token in the URL; the guest reaches it through QEMU's NAT as `10.0.2.2` |
| Guest SSH | `127.0.0.1:2222` -> guest `:22` | QEMU `hostfwd`, key-based |
| Guest agent | `127.0.0.1:4445` | QEMU `hostfwd` |
| QMP | `127.0.0.1:<qmp_port>` | QEMU monitor |

The guest mounts the share with `/sbin/mount_webdav` at `~/Windows`, one folder per fixed or
removable drive (`~/Windows/C`, `~/Windows/D`). The `install-in-guest.sh` script in the WSM
repository still uses SMB (`10.0.2.2/qemu`); the current code does not. `GET /api/vm/status`,
`/api/provision/status`, `/api/setup/progress` and `/api/system` are read-only and show setup
progress, whether the guest is connected, WHPX state and the GPU WSM picked.

### What to be careful about

- **The API has no authentication and answers `Access-Control-Allow-Origin: *`.** It is loopback,
  but any web page open in your browser can call it, and a text/plain POST needs no preflight. It
  can start the VM, install apps and attach USB devices (`/api/vm/start`, `/api/apps/install`,
  `/api/usb/attach`). Quit WSM from the tray when you are not using it, and do not browse the web
  while it runs on a machine you care about.
- **The guest can read and write every Windows drive.** Only the URL token protects the share, so
  anything running in the guest can read `~/.ssh`, tokens and this checkout. Turn the share off
  (`runtime\config\share-off` or `/api/share`).

## 5. Loop

1. Finish WSM's setup wizard; reach the guest through WSM's Terminal app or `ssh -p 2222`.
2. Toolchain in the guest (x86-64 macOS, where Homebrew is unsupported: its installer exits with
   "only supported on Apple Silicon processors"):
   - Command Line Tools: `sudo softwareupdate -i "Command Line Tools for Xcode <version>"` (list with
     `softwareupdate -l` after `touch /tmp/.com.apple.dt.CommandLineTools.installondemand.in-progress`).
     It brings AppleClang and the Metal, QuartzCore and AppKit SDK headers; the backend compiles MSL
     at run time with `newLibraryWithSource:`, so no Xcode is needed.
   - CMake (`cmake-<v>-macos-universal.tar.gz`) and Ninja (`ninja-mac.zip`) from their GitHub releases.
   - The LunarG Vulkan SDK for `glslc` and `spirv-cross`, which the cross-compile path needs:
     unzip `vulkan-sdk.zip`, run its installer binary with `--root ~/VulkanSDK --accept-licenses
     --default-answer --confirm-command install`, then `export VULKAN_SDK=~/VulkanSDK/macOS`.
3. Move code to the guest over SSH, not the share. The guest has no GitHub credentials, so stream the
   tree: `git archive HEAD | ssh -p 2222 wsm@127.0.0.1 'mkdir -p ~/Tessera && tar -x -C ~/Tessera'`.
   Build on the guest's own disk; a build on the WebDAV mount is slow and has no reliable locking.
4. Configure and build as the [Metal README](../../src/rendering/backend/metal/README.md) says
   (Building section): `-DTESSERA_BUILD_METAL=ON -DTESSERA_SHADER_CROSS=ON`, other backends off.
5. Run the mapping tests and the conformance runner (`ctest -R "metal_mapping|metal_shader_registry|retire_queue"`,
   `ctest -R gpu_conformance_metal`). Without the debug layers they pass (conformance: 11 pass, 1 skip
   for GPU timestamps). With them the run aborts as described in section 2, so use them only to see
   the device-level checks.
6. For a real frame, run `tools/poc/metal_window_probe` (built with the rest of the Metal backend;
   `--mode clear|triangle|blit --frames N --hold SECONDS`). It opens an NSWindow and presents through
   the swapchain, and works over SSH because the guest auto-logs in. The guest pauses when idle: if
   SSH times out, `POST /api/vm/start` on `127.0.0.1:17421` wakes it. Run it with `--hold` and read the
   window's pixels from outside as in section 2.
7. Before changing the backend for a failure, confirm it on the `metal` job.

## 6. Better long-term options

A real Mac (a used M-series mini over SSH) removes every caveat above, including the licence, and
can host the sanitizer and golden-tolerance runs. The hosted `metal` job stays the reference until
one exists.
