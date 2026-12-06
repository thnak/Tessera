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
| Does the Metal API complain (bad descriptor, MSL compile error)? | Mostly: it is Apple's front end. Whether `MTL_DEBUG_LAYER` works in the guest is untested |
| Does it crash? | Maybe the translation layer, not us: reproduce elsewhere first |
| Are pixels right (conformance, `tolerance.json`)? | **No.** metal2vulkan records where its answers differ from Metal's (`accuracy-ledger.md`) |
| Is it fast? | **No** |
| Does `nextDrawable`/`presentDrawable:` work? | Unknown, and the riskiest part: metal2vulkan treats drawables as the consumer's job, so it depends on reims and WSM's window path. Test it first |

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
2. In the guest install Xcode (or its command-line tools), CMake, Ninja, and
   `brew install shaderc spirv-cross` (the MSL table is built from the cross-compile path).
3. Move code to the guest over SSH, not the share: `git clone` or `rsync` into the guest's own disk
   and build there (`ccache` helps). A build on the WebDAV mount is slow and has no reliable locking.
4. Configure and build as the [Metal README](../../src/rendering/backend/metal/README.md) says
   (Building section): `-DTESSERA_BUILD_METAL=ON -DTESSERA_SHADER_CROSS=ON`, other backends off.
5. Run the conformance runner and the mapping tests. Try the Metal debug layers on every run and note
   whether they take effect:

   ```bash
   export MTL_DEBUG_LAYER=1
   export MTL_SHADER_VALIDATION=1
   ```

6. The first thing to try is a real frame: the swapchain path has never presented one (README, Known
   gaps). If `nextDrawable` does not work in the guest, fall back to an offscreen target and read
   the texture back.
7. Before changing the backend for a failure, confirm it on the `metal` job.

## 6. Better long-term options

A real Mac (a used M-series mini over SSH) removes every caveat above, including the licence, and
can host the sanitizer and golden-tolerance runs. The hosted `metal` job stays the reference until
one exists.
