# Trying the Metal backend on a Windows dev box (WSM)

Task guide for getting a fast, **non-authoritative** edit-build-run loop for the native Metal backend
([ADR-053](../../decisions/ADR-053-native-metal-backend.md), [its README](../../src/rendering/backend/metal/README.md))
without a Mac. The backend itself is described in [Metal backend](../design/gpu/metal-backend.md);
the tier and conformance rules are in [Writing a backend](writing-a-backend.md).

This is an optional local convenience. It is not a CI lane, not a source of goldens and not a
performance reference.

## 1. What WSM is

[WSM](https://github.com/mxhm11cr/WSM) (Apache-2.0, third-party, started December 2026) runs a macOS
guest under QEMU with WHPX on Windows, and exposes a virtual GPU to the guest. Per its README the
vGPU is built on `reims-vgpu` and `metal2vulkan` (both GPL-2.0-or-later OR LGPL-3.0-or-later), so
**guest Metal calls are translated to Vulkan on the Windows host GPU**. It states that it is not yet
stable.

## 2. What it can and cannot tell you

| Question | Trust WSM? |
| --- | --- |
| Does the `.mm` code compile with AppleClang/libc++? | Yes |
| Does it link, and do the mapping tables and MSL tables build? | Yes |
| Does it crash, or does the Metal API validation layer complain? | Mostly: a validation error is a real finding, a crash may come from the translation layer |
| Are pixels right (conformance, `tolerance.json`)? | **No.** Confirm on a real Mac or the `metal` CI job |
| Is it fast or slow, how long are frames? | **No.** Translated Metal says nothing about Apple GPUs |
| Does a missing feature (storage buffers, MSAA formats) work? | **No.** The translation layer may lack it; a failure there is not a Tessera bug until reproduced elsewhere |

Goldens still come from lavapipe only (ADR-009, ADR-053 decision 3). A green WSM run is never
evidence that the backend works, in the same way a green Windows lane is not (see the Metal README's CI section).

## 3. Before you install

- **Licence.** Running macOS on non-Apple hardware is outside Apple's macOS licence. That is your call
  to make for private debugging; do not put it in CI, a script other contributors are expected to run,
  or a release process.
- **Trust.** The WSM repository holds the host C++, the guest scripts and the QEMU patches. The
  release installer also ships "prepared runtime binaries and firmware" that are not in the
  repository, so the `.exe` cannot be reproduced from source. Prefer a spare machine or a disposable
  Windows VM that exposes WHPX; if you use your main box, expect the following (found by reading the
  source, not by running it):
  - installer is per-user (`PrivilegesRequired=lowest`) and the service autostarts through `HKCU\...\Run`;
  - a local HTTP API listens on `127.0.0.1:17421`; we did not verify that it authenticates callers;
  - the guest is reachable by SSH on a forwarded host port (2222 by default, key-based), and your
    Windows drives are exposed to the guest (`~/Windows`, WebDAV with a token);
  - the updater polls the GitHub releases API and checks the installer against the SHA-256 published
    in the same release, which detects corruption, not a compromised release.
- **Cost.** About 20 GB of disk, 6 GB of RAM minimum, a Vulkan GPU, and 40-60 minutes of first setup
  (the guest downloads macOS from Apple). Respect the machine's build limits: one build at a time.

## 4. Loop

1. Install WSM and finish its setup wizard, then use its Terminal app or SSH into the guest.
2. In the guest install the toolchain the CI job uses: Xcode (or its command-line tools), CMake, Ninja,
   and `brew install shaderc spirv-cross` (the MSL table is built from the cross-compile path).
3. Keep the checkout on Windows and reach it from the guest through `~/Windows`. Building directly on
   that mount is slow and can confuse file locking; prefer `rsync` or `git clone` into the guest's
   own disk and build there (`ccache` helps).
4. Configure and build exactly as the [Metal README](../../src/rendering/backend/metal/README.md)
   (Building section) says (`-DTESSERA_BUILD_METAL=ON -DTESSERA_SHADER_CROSS=ON`, other backends off).
5. Run the conformance runner and the mapping tests. Turn the Metal debug layers on for every run:

   ```bash
   export MTL_DEBUG_LAYER=1
   export MTL_SHADER_VALIDATION=1
   ```

6. When something fails, ask first: does it fail on the `metal` job (`gh workflow run macOS --ref <branch> -f metal_only=true`)?
   If not, it is a translation-layer artefact; do not change the backend for it.

## 5. Better long-term options

A real Mac (a used M-series mini reachable over SSH) removes every caveat above, including the
licence, and can host the sanitizer and golden-tolerance runs. The hosted `metal` job stays the
reference until one exists.
