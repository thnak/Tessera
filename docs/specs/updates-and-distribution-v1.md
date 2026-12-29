# Updates and distribution v1

Status: accepted (owner decisions of 2026-12-16, issue #1862); implemented as sections 6.4-6.6 say (Big Step F, production breadth; see [`AGENTS.md`](../../AGENTS.md#big-steps-group-work-dont-micro-step)). Decision:
[ADR-031](../../decisions/ADR-031-production-tooling-and-distribution.md) (production tooling and
distribution). Companion to
[`build-and-packaging.md`](../design/build-and-packaging.md), [`packaging.md`](../guides/packaging.md),
and [`security.md`](../design/security.md).

Terms: **V1** is the first release scope ([`AGENTS.md`](../../AGENTS.md#non-negotiables), item 8);
**v1.1** in this file means the release after V1. **SemVer** is Semantic Versioning (see
[`versioning-v1.md`](versioning-v1.md)). **SBOM** is a software bill of materials. **MDM** is
mobile/enterprise device management. **Health check** is defined in section 6.1. See also the
[glossary](../reference/glossary.md). Gap ids (`G-23`, `Q-22`) refer to rows in
[`app-completeness-gap-resolutions-v1.md`](../architecture/app-completeness-gap-resolutions-v1.md).

Desktop apps need a safe update path; mobile apps use store updates but still need versioning,
signing, and rollback discipline.

## 1. Versioning and channels

- SemVer for the app; build metadata includes commit/toolchain/config hash.
- Channels: `stable`, `beta`, `nightly` (`nightly` is optional per app), per-platform.
- Update manifest is signed; channel/version/platform/arch are explicit.
- Downgrades require an explicit policy/signature; no silent rollback across incompatible data.
- Data/schema migrations run once and are forward-compatible (the cases where this cannot hold are not specified; see section 7, data migration guarantees).

## 2. Update manifest

```json
{
  "manifestVersion": 1,
  "channel": "stable",
  "version": "1.4.0",
  "platform": "windows-x64",
  "url": "https://updates.example.com/app-1.4.0.zip",
  "sha256": "...",
  "signature": "...",
  "minOs": "10.0.19041",
  "notesUrl": "https://example.com/releases/1.4.0"
}
```

- HTTPS only; certificate/signature verification; no downgrade/rollback without signature.
- Size/hash/signature checked before install; partial/corrupt downloads rejected.
- Delta/full packages; delta base version must match exactly.
- Manifest cached with ETag; offline/no-network is a normal state.

## 3. Update flow

```text
check -> download (background, resumable) -> verify -> stage
  -> prompt/auto policy -> apply on restart/next launch -> health check
  -> success or rollback to previous version
```

- Download off the UI thread, bounded, resumable; never block startup.
- Apply atomically (new dir/slot); keep the previous version until health check passes.
- Rollback on launch failure/crash loop; never leave a half-installed app.
- User consent policy is explicit; security updates may be prioritized (the prioritization rule is not specified).
- No update while critical unsaved work is active; prompt/save first.
- Update does not run arbitrary scripts from the manifest.

## 4. Platform mapping

| Platform | Mechanism |
|---|---|
| Windows | signed installer/MSIX or app-managed updater; per-user/per-machine policy |
| macOS | signed/notarized `.app`/pkg; Sparkle-like or app-managed; hardened runtime |
| Linux | AppImage/Flatpak/tarball; sandbox permissions; distribution repo package (which distros are not specified) |
| Android | Play/App Bundle or enterprise MDM; in-app update API |
| iOS | App Store/TestFlight; no side-loaded updater |

- Code signing/notarization is mandatory on every platform whose OS requires it (see the
  platform mapping above for macOS and Windows).
- Installer/portable choice is documented per app.
- Uninstall preserves/removes user data by explicit policy.

## 5. Security

- Verify TLS + signature + hash before executing/installing.
- Pin update roots/keys; rotate keys with a signed transition.
- No update URL from untrusted input; allowlist hosts.
- Least privilege: updater runs with the minimum permissions; no elevation unless the OS install
  step requires it.
- SBOM/notices are shipped with the update; reproducibility documented.
- Crash/telemetry from old versions is version-matched and redacted.

## 6. Testing

- Manifest parsing/signature/hash/channel/platform/arch.
- Resume/corrupt download/partial file/offline.
- Atomic stage/apply/rollback/health check.
- Migration across versions; downgrade policy.
- Signing/notarization checks on clean VMs.
- Crash loop -> rollback; no data loss.
- Headless updater tests with fake transport/filesystem.

## 6.1 Detail design

Ownership:

| Component | Owns | Does not own |
|---|---|---|
| `UpdateClient` | check/download/verify/stage/apply/rollback | App data migration |
| `UpdateManifest` | channel/version/platform/url/hash/signature/minOs | Release build/signing keys |
| `UpdateStorage` | staging dir, previous version, atomic swap | User documents |
| Platform installer | OS install/notarization/store policy | App update policy |

State machine:

```text
Idle -> Checking -> UpToDate
             \-> Available -> Downloading -> Verifying -> Staged
                                                       -> Applying -> HealthCheck
                                                          -> Healthy (commit)
                                                          -> Rollback (previous)
```

- `Checking/Downloading` run off the UI thread; progress is a resource/state, not a blocking
  modal.
- `Verifying`: TLS + manifest signature + package hash + platform identity; any failure aborts.
- `Staged`: package is complete and immutable; apply only on restart/next launch (section 3) with
  no unsaved work active.
- `HealthCheck`: launch/version/first-frame sentinel; failure/crash loop -> rollback.
- Previous version/data migration backup is retained until health check succeeds.

Manifest/signing:

- Manifest fields are canonicalized and signed; unknown fields rejected or ignored depending on the manifest version (the rule per version is
  not specified).
- Public keys are pinned; key rotation uses a signed transition manifest.
- Delta base version/build id must match; otherwise full package.
- `minOs`/arch/channel mismatch -> no offer.
- HTTPS allowlist; no URL from app content/user input.

Apply/rollback:

- Atomic directory/slot swap or platform installer transaction; never patch in place.
- Preserve user data/config; migration is idempotent and versioned.
- Rollback restores the previous binary and compatible data; incompatible migration is explicit.
- Do not apply while unsaved work is active; save/prompt first.
- If the app crashes before health check, count attempts and roll back after N attempts (G-23 below sets N = 2 failed launches).

Failure/edge cases:

- Offline/partial download -> resume/cancel; no partial install.
- Signature/hash mismatch -> delete package, diagnostic, no install.
- Disk full/permission denied -> abort with actionable error.
- Power loss during swap -> recover previous/complete slot.
- Downgrade -> blocked by default; explicit signed policy only.

Gap-closure decisions:

- **G-23/Q-22**: full package is V1; delta is deferred to v1.1. Manifest signing is Ed25519 with
  pinned keys and signed key rotation. Health check = version/first frame on next launch; two
  failed launches trigger rollback. Consent: check/download may be automatic, applying requires
  an explicit policy (`onRestart`/`prompt`/`manual`). Downgrades are blocked unless explicitly
  signed.

## 6.2 Implemented: channel file, release ledger and the manifest gate (issue #193)

The distribution half of this specification now has data and a gate; the signing half does not, and
the sections above say why. Rationale and the client contract that is *not* implemented are in
[`packaging.md`](../guides/packaging.md) section 15.

Documents:

| Document | Role | Where |
|---|---|---|
| Channel file | channels, ranks, consent, transition table, host allowlist, pinned keys | `release/channels.json` |
| Release ledger | append-only history: version, channel, date, commit, archive/symbol digests | `release/ledger.json` |
| Wire manifests | the section-2 manifest, one per (channel, platform), derived and committed | `release/manifests/` |

The manifest is the section-2 shape plus two fields this repository's artifacts need: `symbols`
(name, size, sha256, `tessera.symbols.v1`, build id) and `deprecations` with the computed
`earliestRemoval` (section 6.1 and
[`versioning-v1.md`](versioning-v1.md) section 11.5: two minors **and** ninety days).

`python -B scripts/check_release_manifest.py` is the gate (also `scripts/gates.py` gate
`release-manifest`). It fails a channel file without `stable`/`beta`, a missing or duplicate
transition row, a move to a less stable channel that is not `optIn`, a release whose archive digest or
symbol artifact does not match the shipped bytes, a removal before the deprecation window, and a
committed manifest that is not byte-identical to its projection or whose URL host is not allowlisted.
`scripts/gen_release_manifest.py` records a release from a real archive and projects the manifests;
both commands refuse rather than guess, so a metadata change cannot land on one side alone.

**The repository's own releases are not signed yet.** `release/channels.json` pins no key and the
projected manifest's `signature` is `null`, so `scripts/release_client.py` refuses them: an Ed25519
private key held by a release engineer does not exist for this project. The application updater
(sections 6.4-6.6) implements signing and verification for applications built with Tessera, with
their own keys. CDN, deltas and installers are not part of it.

Two details of the section-2 example differ from what this repository actually produces, and the
implementation follows the artifacts rather than the example:

- `platform` is `windows-x86_64` (and `linux-x86_64`, `macos-arm64`), not `windows-x64`: the value is
  the same `<os>-<arch>` string `cmake/tessera_packaging.cmake` puts in the archive's top-level
  directory, so a manifest and its artifact cannot name the platform differently.
- the manifest carries `size` in addition to `sha256`, because section 2 also says "size/hash checked
  before install" and a size that is not in the manifest can only be learned by downloading. It also
  carries `symbols` and `deprecations`, which section 2 does not list; see section 6.3.

## 6.3 What a client may do: the update policy seam

`scripts/release_client.py` implements the *decision* half of section 3 and no transport:

- `plan_update(channels, ledger, installed_channel=..., installed_version=..., platform=...,
  target_channel=..., consent=..., signature_verified=..., allow_downgrade=...)` returns
  `offer` / `up-to-date` / `blocked` plus the rule id that refused. The refusals, in order: unknown
  channel, no transition row, a move to a less stable channel without `consent`, no artifact for the
  platform, a downgrade while the channel file blocks one, an unsigned or unverified package.
- `signature_verified` is an **input**. This module cannot verify a signature (no key), so the
  refusal is what it guarantees: a caller that forgets the check gets `blocked`, never an install.
- The section-6.1 state machine is data (`STATES`, `TRANSITIONS`, `can_transition`), so a test walks
  `Idle -> Checking -> Available -> Downloading -> Verifying -> Staged -> Applying -> HealthCheck ->
  Healthy` with no socket; `HealthCheck -> Rollback` and `rollback_after(2)` encode G-23's two
  failed launches.
- `apply_allowed(decision, unsaved_work_active)` is section 3's "no update while critical unsaved
  work is active" rule, in one place.

`UpdateClientPolicy.check/download/stage/apply` stay unimplemented in Python: the client is the C++
one below. Both decision functions run `tests/unit/update/plan_vectors.json`
(`scripts/tests/test_release_vectors.py` and the `update_plan` test).

## 6.4 Release folder and signed documents (issue #1862)

This is what the C++ updater reads. It supersedes the section-2 example for that client: a manifest
lists the payload's files instead of one archive URL, so no URL comes from a manifest, no archive is
unpacked on a user's machine, and an interrupted download resumes file by file.

```text
<release>/
  keys/rotation-<n>.json(.sig)                  key rotations, n = 1, 2, ...
  manifests/<channel>-<platform>.json(.sig)     the current release of each channel
  releases/<version>/<platform>/<payload files>
  channels.json, ledger.json                    optional, checked by verify
```

Publishing is copying the folder to the source. A source is an HTTPS static host (it must answer
`Range` requests for files over 1 MiB), an SMB/UNC share, or a local folder or USB drive.

```json
{"manifestVersion":1,"id":"com.example.notes","channel":"stable","version":"1.1.0",
 "platform":"linux-x86_64","executable":"notes",
 "files":[{"path":"notes","size":12,"sha256":"…","executable":true},
          {"path":"payload.json","size":96,"sha256":"…"}]}
```

Optional fields: `minOs`, `notesUrl` (shown, never fetched), `security` (priority flag),
`downgradeFrom` (the one installed version this release may replace with a lower one, and only when
the app's channel table has `downgrade.policy: signed`). Any other field rejects the document.

- The signature is Ed25519 over `tessera-update-manifest-v1\n` followed by the file's exact bytes,
  written as 128 hex characters in `<name>.sig`. It is verified before any field is read.
- `id`, `channel` and `platform` must be what the client asked for, so a signed manifest of another
  app, channel or platform is refused.
- Paths are relative, `/`-separated printable ASCII; no `..`, `.` or empty component, no `\\`, `:`
  or other Windows-reserved character, no device name, no trailing dot or space, no `.part` suffix,
  no `.tessera` prefix; no two that differ only in case. Limits: 4 MiB manifest, 10 000 files,
  4 GiB payload, 240-byte paths, 16 levels.
- A client refuses a version lower than the installed one, and lower than one it was already offered
  on that channel (an old manifest served again).

**Keys.** The app pins root public keys (`InstallConfig::keys`). A rotation replaces the trusted set:
`{"rotationVersion":1,"id":…,"sequence":n,"keys":[hex]}`, signed (prefix
`tessera-update-rotation-v1\n`) by a key trusted before it, with `n` exactly the next number. Clients
store applied rotations and re-verify the chain from the pinned root each time. A later build that
pins a rotated key also sets `InstallConfig::key_sequence`.

**For release engineers.** `tessera-update keygen --secret <file>` writes the 32-byte seed (hex,
owner-readable only) and prints the public key to pin. Keep the seed off build and update hosts; in
CI it is a protected secret written to a file for the publish step only. Then:

```text
tessera-update publish --payload <staged payload> --release <folder> --secret <seed file>
tessera-update rotate  --release <folder> --secret <old seed> --app <id> --sequence 1 --new-key <hex>
tessera-update verify  --release <folder> --key <root public key>
```

`verify` checks rotations, signatures, strict shape, every file's size and digest, and, when
present, the channel table and the ledger's newest version per channel. Binaries and installers are
also signed for the OS (Authenticode; notarization on macOS); that is packaging's step, before
`publish`.

**Configuration.** `tessera package` turns `tessera.json`'s `updates` table into the payload's
`updater.json`, which the launcher and the app read (`find_install_settings`). It is part of the
signed release, so the running version's keys verify the next one.

```json
"updates": {"enabled": true, "channel": "stable", "source": "https://updates.example.com/app",
            "publicKey": "ed25519:<64 hex>", "keySequence": 0, "autoApply": "prompt",
            "applyWithoutAsking": false}
```

## 6.5 Install layout, apply and rollback

```text
<root>/<launcher>          small and never updated; calls launch_boot
<root>/current             "a\n" or "b\n"
<root>/state.json          the updater's state (with state.lock, stage.lock)
<root>/slots/a|b/          one payload each, with payload.json
```

An installer writes `slots/a` and `current`, and on a reinstall removes `state.json` and `slots/b`.
The launcher passes the enterprise policy to `launch_boot` through `InstallConfig::enabled`.

- Download goes into the slot that is not running: `.part` files, size and SHA-256 checked, then
  renamed. The slot's signed manifest is written last. The state says `staged` only after the whole
  slot verified.
- `launch_boot` is the only step that applies. It verifies the staged slot again (signature, every
  digest, no extra file), then switches with one atomic replace of `state.json`; `current` mirrors it.
- The new version has to be reported healthy (below). After two launches without a report, the
  next one returns to the previous slot and that version is not offered again. Nothing is downloaded
  while a confirmation is pending, so the previous slot stays whole.
- Every state change is one atomic file replace under `state.lock`; a process that dies at any point
  leaves a complete version to launch (the `update_crash` test kills it at every mutating call).

**Health report.** The window driver reports for the app: after the first frame a window presents,
once per process, on an I/O worker (`HealthReport::AfterFirstFrame`, the default). No app code is
needed.

- A process that fails or exits before a frame is presented reports nothing, so it counts as a
  failed launch. `--capture` and other windowless renders present nothing.
- The install is found from the working directory the launcher set (`<root>/slots/a|b`), read when
  the window device is created. Anywhere else, and in a payload without `updater.json`, the report
  does nothing. A read-only package never has a pending version, so nothing is written there.
- **Opting out.** Set `health_report = HealthReport::Manual` in `WindowDeviceOptions` (or in
  `WindowOptions` for a window that has its own device) and call `report_healthy()` on the
  `WindowDevice` or `WindowHost` once the app has proved itself, for example after its data loaded.
  An app that never does is rolled back.
- An app that may run a whole session without presenting a frame (a tray app that starts with no
  window) has to call `report_healthy()` itself.
- A program that does not use the window driver calls
  `appfw::update::report_healthy(files, host, <its slot directory>)`.

## 6.6 Consent, stores and enterprise policy

- Check and download may be automatic. Applying needs `approve_staged` (refused while the app reports
  unsaved work) unless the app set `auto_apply` (`applyWithoutAsking` in `tessera.json`); a channel whose consent is `manual` always needs
  `approve_staged`.
- A store build, or a read-only package (MSIX, Flatpak, AppImage), sets `InstallConfig::enabled` to
  false: nothing is checked, downloaded or applied.
- Policy, read by `system_policy`: Linux `/etc/tessera/<app id>/update-policy.json`
  (`{"policyVersion":1,"disableUpdates":…,"channel":…,"source":…,"autoApply":…}`); Windows
  `HKLM\SOFTWARE\Policies\Tessera\<app id>` (`DisableUpdates`, `AutoApply` DWORD; `Channel`, `Source`
  strings). A policy that cannot be read turns updates off. Policy never changes the trusted keys.

Modules: `tessera_appfw_update` (client, launcher side, policy; verification only) and
`tessera_appfw_update_publish` (signing and folder checks, linked by the `tessera-update` tool, not
by apps). Not implemented: deltas (v1.1), ETag caching of the manifest, manifest expiry (a source
that keeps serving an old manifest only delays an update), a data-migration backup.

## 7. Deferred/open questions

- Delta format/tooling and signing (planned for v1.1, per G-23 above).
- Quiet-hours UX (no decision yet).
- MDM distribution; silent install switches and a mirror tool are not in V1.
- Data migration guarantees across major versions.
