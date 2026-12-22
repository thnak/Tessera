# Storage module: atomic writes on the I/O executor (AF7, issue #179)

Status: implemented. The normative contract is [ADR-050 section 8, row `storage`](../../decisions/ADR-050/modules-and-tiers.md#8-module-placement-each-module-keeps-or-gets-its-own-spec)
and the module's slice row AF7; the behavioural design record is
[`services/storage.md`](services/storage.md#41-implemented-shape-af7-issue-179) section 4.1. This note is the longer rationale, the failure table and
the test map. Code: `include/tessera/appfw/storage.hpp`, `src/appfw/storage*.cpp`,
`include/tessera/runtime/io_task_executor.hpp`, `src/hal/filesystem/`,
`src/platform/{windows,linux}/filesystem_*`.

## 1. What the module owns, and what it deliberately does not

It owns named project data: **documents** (opaque payloads) and **settings** (an ordered key/value
list in one entry). Both go through the same atomic-replace sequence and the same envelope. It also
provides **plain user-chosen files** (`read_file`/`write_file`, issue #1247, section 13): raw bytes
at an absolute path outside the sandbox, still bounded, off the UI thread and atomic on write.

It also owns **migrations** (section 9) and the bounded **cache** class (section 10). It also owns **streaming**
(section 11). It does not yet own the keystore (section 8); the header and section 4.1 of
[`services/storage.md`](services/storage.md) name it so a caller does not assume it exists.

## 2. The seam: `IoTaskExecutor`

Layer 0 already had three mechanisms: `WorkerExecutor` (a bounded thread pool that joins its
threads), `IoExecutor` (a bounded in-flight front end over that pool) and `CompletionQueue` (the
queue the UI thread drains). What it lacked was something a module could be *handed* without naming a
thread. AF7 adds that as one small interface with two implementations:

```cpp
struct IoTask {
    std::function<void()> work;
    std::function<void()> completion;
    IoLane lane = IoLane::Interactive;               // or Background
};

class IoTaskExecutor {
public:
    virtual bool post(IoTask task) = 0;              // never runs `work` inline
    virtual std::size_t capacity() const noexcept = 0;
    virtual std::size_t capacity(IoLane lane) const noexcept = 0;
};
```

`post()` only enqueues. That is the property that makes "never block the UI thread" structural rather
than a review note: a caller on the UI thread *cannot* perform the blocking call, because the body it
hands over does not run on its stack. The completion is delivered through the completion queue, so
the module's callback mutates UI-owned state on the UI thread.

**Why layer 0 and not the module.** ADR-050 section 1 rule 1: layer 0 gains seams, not concepts. An
abstract executor is the same kind of thing as the executors already in `src/runtime`; putting it in
`tessera_appfw_storage` would make every later module depend on storage to get an executor.

Two implementations, no third:

| | `WorkerIoExecutor` (production) | `ManualIoExecutor` (tests) |
|---|---|---|
| thread | two bounded pools (`WorkerExecutor`), one per lane, drained/bounded in the destructor | none |
| completion | posted to the shared `CompletionQueue` at the lane's priority | a FIFO the test drains |
| determinism | real scheduling | two stages per lane: `run_one()` runs a body, `run_completions()` delivers |
| at the bound | `post()` returns false and counts a rejection per lane | same, with a per-lane capacity |

The manual executor separates the two stages on purpose. `ManualExecutor` holds one FIFO of closures,
so a test cannot tell "the body ran" from "the completion ran"; here the completion only exists after
its body ran, which is the invariant the real executor has and the one a test needs to assert.

**Lanes and bounded shutdown (issue #1859, ADR-147).** `IoTask::lane` defaults to `Interactive`, so
`Storage` settings/documents keep their meaning; `CacheStore` (including the pipeline cache store
that uses it) opts into `IoLane::Background`, so cache saturation cannot reject or starve
interactive storage work. `WorkerIoExecutor` has independent in-flight bounds and worker pools per
lane, reports `Stats::interactive` / `Stats::background` (in-flight, peak, rejected, completed,
dropped completions) and `abandoned_workers` / `abandoned_tasks`, and shares one
`shutdown_deadline_seconds` budget across both lanes. On expiry a stuck worker is detached (the
single ADR-021 exit exception) so the process can exit. Cancellation also reaches a running file
call through the cancellable `hal::FileSystem` overloads (ADR-147 decision 2): `storage_cancel.hpp`
adapts the token to `hal::FileCancellation`, POSIX checks between bounded chunks and Windows
interrupts an overlapped call with `CancelIoEx`. See [`disk-saturation.md`](disk-saturation.md).

**I/O health and settings coalescing (ADR-147 decision 5).** `IoTaskExecutor::health()` reports
per-lane pending/oldest-age/congestion and `lane_stats()` the cumulative rejected/dropped counters,
so a refused submission is observable instead of a silent stall; `runtime::IoHealthMetrics`
publishes them into the diagnostics registry. For settings specifically,
`appfw::SettingsSaveCoalescer` (`settings_coalescer.hpp`) keeps one `save_settings` write in flight
per entry and replaces the pending value latest-wins, so a save-on-every-keystroke surface cannot
queue one write per keystroke. Every caller's completion runs exactly once with the outcome of the
write that carried or replaced its value (or `Busy`/`Cancelled` when the executor refused the
submission), and intermediate values are never written.

## 3. The atomic-write sequence

`appfw::atomic_replace` is the only code path that writes.

| # | Step | What it protects |
|---|---|---|
| 1 | create the parent directory | first run: an absent root is not an error |
| 2 | write the complete payload to `<target>.<generation>.tmp` | the target is never opened for writing, so there is nothing to tear |
| 3 | flush the temp file | the rename cannot make bytes visible that are still in the page cache |
| 4 | replace the target with the temp file | the only step a reader can observe |
| 5 | `Durable` only: flush the directory | on POSIX the new directory entry is the part not yet on disk |

Two invariants carry the guarantee:

- **Same directory.** The temp file is created beside the target, not in a system temp directory. A
  rename across devices is a copy in the kernel, and a copy is not atomic. `temp_path_for` is exposed
  so the rule is asserted rather than assumed.
- **One visible step.** Nothing before step 4 is observable under the target's name; step 4 itself is
  the platform's atomic replace. So every failure mode is "the old content, and a temp file to
  clean up", never "half the new content".

Step 4 is `hal::FileSystem::replace`, not `std::filesystem::rename`. Windows is where the portable
call is wrong twice: `std::rename` fails with `EEXIST` when the target exists, and
`std::filesystem::rename` is not specified to replace at all. The platform halves are
`MoveFileEx(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)` and `rename(2)`.

### 3.1 Durability, and why `BestEffort` is the default

Both policies flush the temp file; only `Durable` flushes the directory. The window `Durable` closes
is narrow: without it a crash may lose the *last* write, but a reader still sees the complete old
content or the complete new content because the rename is atomic either way. A directory flush per
write is a real cost for a UI-facing settings store, so it is opt-in per `StorageConfig` rather than
the default, and this note is the record of that choice.

| Platform | `Durable` step 5 |
|---|---|
| Windows | covered by `MOVEFILE_WRITE_THROUGH`; `platform_flush_directory` is a successful no-op (Win32 has no supported directory fsync) |
| Linux | `fsync` on an `O_DIRECTORY` descriptor; `ENOTSUP` is reported as `Unsupported` |

## 4. Failure table

Every row is induced in the suite; none is hoped for.

| Failure | Where it is induced | What the caller sees | State on disk |
|---|---|---|---|
| create-directory fails | fake fails `create_directory` | `Io`, step `create-directory` | target unchanged |
| temp write fails | fake fails `write` and leaves half the bytes | `Io`, step `write-temp` | target unchanged, partial temp removed |
| temp flush fails | fake fails `flush` | `Io`, step `flush-temp` | target unchanged, temp removed |
| cancelled mid-sequence | fake cancels the token from inside `flush` | `Cancelled`, step `cancelled` | target unchanged, temp removed |
| replace fails | fake fails `replace` | `Io`, step `replace` | target unchanged, temp removed |
| directory flush fails | fake fails `flush_directory` | `Io`, step `flush-dir` | **new** content visible, durability unconfirmed |
| foreign/truncated/flipped entry | test writes the bytes | `Corrupted` + a diagnostic | file left in place |
| missing entry | read an absent name | `NotFound` | nothing written |

The `flush-dir` row is the one where the new content is visible after a reported failure. That is
correct: the rename already happened, and reporting success would claim a durability the platform
did not provide.

## 5. Corruption fallback

An entry is not raw payload. A 24-byte header precedes it: magic `TSR1`, format version, entry kind
(document or settings), payload length, FNV-1a checksum. Each field has its own diagnostic step:

| Diagnostic step | What it means |
|---|---|
| `header-short` | fewer than 24 bytes: the shape a torn write would leave |
| `header-magic` | not a Tessera entry at all (a foreign file, a rename from another program) |
| `header-kind` | a settings entry read as a document, or the reverse |
| `header-version` | a format version this build does not know |
| `header-length` | the declared length disagrees with the bytes: a truncation |
| `checksum` | the length matches but a byte changed |

Every one returns `Corrupted`, records a bounded diagnostic (`StorageDiagnostics`, ring capacity from
`StorageConfig::diagnostic_capacity`) and **leaves the file alone**. A corrupt read never deletes the
user's data; the caller falls back to its own default, which is what the acceptance criterion asks.

The checksum is a corruption detector, not a security measure: an attacker who can write the file can
forge it. Integrity against tampering belongs to the encryption the restoration snapshot specifies
([`state-restoration-v1.md`](../specs/state-restoration-v1.md) section 3), not to this header.

## 6. Cancellation

Two cases, both covered:

- **Already cancelled at submit.** The operation returns false and nothing is posted, matching
  `runtime::IoExecutor::submit`. No slot is burned to report what the caller already knew.
- **Cancelled while the body runs.** Observed between whole steps and inside a running file call:
  the atomic sequence passes `TokenFileCancellation` into `write_no_follow`, `flush`,
  `flush_directory` and the streaming reads/writes, so a token (or a `cancel_after` deadline) makes
  the HAL return `FileErrorCode::Cancelled` (mapped to `StorageErrorCode::Cancelled`, step
  `cancelled`). The body removes its temp file and returns `Cancelled`; the target keeps its old
  bytes. `StorageDiagnostics` counts `aborted_writes` and `temp_files_removed` separately, because
  "the write was abandoned" and "no temp file survived" are two claims and both are asserted.
  Metadata calls (`replace`, `remove`, `list`, ...) remain short whole steps. The blocking fake
  (`FakeFileSystem::set_block_until_cancelled` + `wait_until_blocked`) proves the in-flight path in
  `appfw_storage_inflight_cancel_tests`.

The store's lifetime is not a cancellation hazard: a work body captures a `shared_ptr` to the
implementation, so destroying the store mid-flight cannot dangle.

## 7. Test map

One executable, `appfw_storage`, grouped by acceptance area (atomic, cancel, corruption, executor,
migration, cache, stream and file) over `appfw_storage_test_support.hpp`.

| Group | Proves |
|---|---|
| atomic | the step order (as a vector, so a reordering cannot pass), a failure at every step leaves the old content, a torn write, a failed first write, `Durable`'s extra step, distinct temp generations, name sandboxing |
| cancel | cancelled-before-start touches nothing, cancelled-mid-sequence removes the temp, the store's counters, a cancelled read, a cancelled first write |
| corruption | round trip, then magic/length/checksum/short-header/version/kind, a miss vs a corruption, the bounded ring |
| executor | the manual round trip (post does not run, body then completion), the capacity bound, a throwing body, settings round trip, the real file system's replace-over-existing, and one real-thread case proving the production seam |
| file | plain user files: no envelope, the shared path rule, `max_file_bytes` in both directions, cancellation before and mid-write, `AccessDenied`/redaction, and a real-file round trip through `NativeFileSystem` |

Determinism: `ManualIoExecutor` and a fake `FileSystem` for everything; no wall clock, no sleep, no
thread except the single seam test and the gated in-flight cancellation tests, whose real worker is
waited on through a condition-variable "blocked" handshake. The one real-file test writes under the
build tree (`TESSERA_STORAGE_SCRATCH_DIR`, passed by `src/appfw/CMakeLists.txt`), never `%TEMP%`.
`appfw_storage_inflight_cancel_tests` drives the native chunk-cancellation fallback against that same
scratch directory and the blocking fake through `WorkerIoExecutor` with ManualClock deadlines.

**Sensitivity is measured, not assumed.** Replacing step 4 with a truncate-in-place write makes six
assertions fail (the step-order vector, three old-content-intact checks, the no-target-after-failure
check, and the durable ordering), which is what the suite is for.

## 8. Open questions

- **Keystore.** Tracked in #841. The `Durability`/`FileSystem` seam has no encryption hook yet. Adding
  one is a `FileSystem` decorator, not a change to `Storage`, so the seam is already the right shape.
- **Streaming.** Landed (section 11). Open: a stream-aware keystore decorator (#841) and an
  incremental, resumable upload/download surface, neither of which the file contract needs yet.

## 9. Migrations (issue #411)

`MigrationChain` (`include/tessera/appfw/storage_migration.hpp`) is pure: step `N` turns a version-`N`
payload into version `N+1`; `run(stored, payload, target)` resolves the whole path first (so a gap is
reported before any step runs on the data), then runs the steps in order. Outcomes are named, never
guessed:

| Outcome | Meaning | `load_migrated` result | File |
|---|---|---|---|
| `Current` | already at the target | value, `migrated=false` | untouched |
| `Migrated` | steps ran | value at the new version, `migrated=true` | rewritten atomically once |
| `FutureVersion` | stored by a newer build (a downgrade) | `FutureVersion` + diagnostic | untouched |
| `MissingStep` | the chain has a gap at `failed_at` | `MigrationFailed` + diagnostic | untouched |
| `StepFailed` | a step rejected its input | `MigrationFailed` + diagnostic | untouched |

The chain runs inside the I/O body after the checksum passed. The write-back reuses `write_entry`
(so it is atomic and counted); a failed rewrite is a diagnostic, not a failed load, because the caller
already holds usable data and the next load simply migrates again. Plain `load` is unchanged: it still
rejects a version above `format_version` as `Corrupted`. Settings entries are not migrated by this
slice (the settings list is key/value, so a version bump there is additive by construction).

## 10. The bounded cache (issue #411)

`CacheStore` (`include/tessera/appfw/storage_cache.hpp`) is the evictable class. It shares the envelope
and `atomic_replace` with `Storage`, and keeps an in-memory index (name, on-disk bytes, tick).

- **Bounds.** `max_bytes` (envelope-inclusive, so it bounds disk use) and `max_entries`; a put that
  breaks either evicts least-recently-used entries until both hold. The just-written entry is never
  its own victim; an entry that cannot fit alone is refused at submit.
- **Kinds and per-kind budgets (ADR-145, issue #1860).** `CacheConfig::kinds` declares named
  subdirectories (`images`, `decoded-images`, `pipelines`, ...) with per-kind byte and entry bounds
  and an optional per-kind `max_entry_bytes`. The total bounds still apply beside every kind bound;
  a violated kind's LRU entry is evicted first (so one eviction can relieve both bounds). The
  kind-aware `put`/`get`/`remove` overloads require a registered kind; the existing flat `root`
  layout is the default empty kind and stays compatible.
- **Shared root.** With `CacheConfig::flat_entries = false` the store owns only its kinds'
  subdirectories: `scan` and `clear` never list, evict or delete a file directly in `root`, and the
  empty kind is refused at submit. A store rooted at a directory it does not own alone must set it;
  the window driver's pipeline cache does, because its root is the app's whole cache directory.
- **Privacy (ADR-145).** Framework runtime caches are unencrypted and disposable. A put with
  `CacheWritePolicy::no_store` or `app_sensitive` is refused at submit (counted in
  `privacy_refused`), never written or replaced; `clear` removes every kind and `clear_kind` one
  kind for logout or user-scoped clears. A cache write/read never blocks the UI thread.
- **Recency is a logical tick**, bumped on every put and hit, not a wall clock, so eviction order is
  reproducible. Victim choice is a linear scan: caches are bounded and eviction is off the UI thread.
- **Corrupt entries are deleted** by `get` (a cache entry is never the only copy) and stop counting
  against the quota. A failed victim removal is counted (`evict_failures`), not fatal.
- **Restart.** Ticks do not persist; `scan` rebuilds the index from the directory and every
  registered kind's directory in name order, skips `.tmp` files and enforces the total and per-kind
  bounds; missing kind directories are empty.
- **Concurrency.** The index has one mutex; no file operation runs under it.

Tests: `appfw_storage_migration_tests.cpp` (chain outcomes, upgrade-and-rewrite-once, future version,
gap/rejecting step, failed rewrite) and `appfw_storage_cache_tests.cpp` (exact byte accounting, entry
bound, multi-eviction, replacement, corrupt, remove, failed eviction, scan, per-kind and total
eviction, kind entry bounds, privacy refusal, clear and clear_kind, shared root), all on `ManualIoExecutor` and
the fake file system. The pipeline cache key/persistence path behind `CacheStore` is covered by
`appfw_pipeline_cache_tests.cpp` ([ADR-145](../../decisions/ADR-145-startup-caches-across-launches.md)).

## 11. Streaming reads and writes (issue #1047)

A document larger than `max_entry_bytes` (or one the caller does not want in memory) goes through
`Storage::save_stream` and `Storage::load_stream`. Memory use is one chunk, not the payload.

### 11.1 API shape and why

| Choice | Decision | Why not the alternative |
|---|---|---|
| Chunk callbacks vs a stream handle | **callbacks** (`ChunkSource`, `ChunkSink`) | A handle (open/write/commit) spans several UI-thread calls, so a forgotten `commit` or a destroyed owner leaves a temp file and a held executor slot. A callback runs inside one `IoTask`, so the module owns the whole lifetime and the existing submit/completion/cancel contract applies unchanged. |
| Where callbacks run | the I/O worker | A source can read a file or socket and a sink can write elsewhere without touching the UI thread (ADR-021). |
| Cancellation | token checked before every chunk and before the replace, and passed into the running `append`/`write_at`/`flush`/`read_at` call through `TokenFileCancellation` | Same rule as `save`: a cancel removes the temp file and the target keeps its old bytes. A sink returning false is `Cancelled` with step `sink`; an in-flight file call maps its `Cancelled` to the same code and step `cancelled`. |
| Result on disk | an ordinary document entry | `load` reads a streamed document that fits the cap, and `save` output is readable by `load_stream`. One format, one version. |

### 11.2 The checksum envelope when the header comes first

The header holds the payload length and FNV-1a checksum, which a streaming writer only knows at the
end. The writer therefore reserves the 24 bytes, streams the payload, then patches them:

| # | Step | HAL call |
|---|---|---|
| 1 | create the parent directory | `create_directory` |
| 2a | write a zeroed 24-byte placeholder to `<target>.<generation>.tmp` | `write` |
| 2b | append each chunk, folding length and checksum | `append` |
| 2c | overwrite the placeholder with the real header | `write_at` |
| 3-5 | flush, atomic replace, `Durable`: flush directory | as `atomic_replace` |

No format change is needed, and nothing before the replace is observable under the target's name, so
a placeholder-only or torn temp file is never read as an entry. The result is byte-identical to a
whole-buffer `save` of the same payload (asserted by the suite).

A read checks the header and the declared length against the file size **before the first chunk**
(a truncated file delivers nothing), then reads `stream_chunk_bytes` at a time. The checksum can only
be verified after the last chunk, so a sink receives bytes before they are verified: **treat them as
provisional until the completion reports success and discard them on `Corrupted`**. A corrupt file
is left in place, as for `load`.

### 11.3 HAL primitives

`hal::FileSystem` gains `append`, `write_at` and `read_at`. They are non-pure with an `Unsupported`
default so existing implementations stay legal; `NativeFileSystem` implements them portably with
`fstream` (no per-platform code) and `FakeFileSystem` records them as `append`, `write-at`, `read-at`
and can fail each. `write_at` only overwrites existing bytes, so it can patch a header but never grow
or sparsify a file.

### 11.4 Limits and failure rows

`StorageConfig::max_stream_bytes` (default 1 GiB) bounds a stream and is checked before each chunk is
appended (`TooLarge`, step `append-temp`); `stream_chunk_bytes` (default 64 KiB) sizes reads. A source
error is returned unchanged with the temp file removed. Every file-system failure (`write-temp`,
`append-temp`, `write-header`, `flush-temp`, `replace`) leaves the old content and no `.tmp`.

Tests: `tests/unit/appfw_storage_stream_tests.cpp`, including one case on the real file system.

## 12. Persisting a zustand store (issue #1227)

`tessera::appfw::Persist<Store>` (`include/tessera/appfw/persist.hpp`) saves a generated store through `Storage` and restores it, so the store the TSX declares is the store that is saved. Two lines of startup code, no hand-written serializer:

```cpp
tessera::appfw::Persist<tessera::store::PrefsStore> persist(storage, store, {.name = "prefs"});
persist.load();  // once, before the first frame
```

The generated store (`emit_store.cpp`) supplies `kPersistVersion`, `persist_encode` and `persist_decode`: every scalar member (`int`, `float`, `bool`, `length`, `string`, `color`) as a `name<TAB>value` line (`persist_fields.hpp`). List, optional and record members are not persisted and keep their initial value. The format is tolerant: an unknown field is ignored and a missing or malformed one keeps the initial value, so adding a member needs no migration.

| Behavior | Rule |
| --- | --- |
| Save | after each flush in which the state changed, one `Storage::save` (atomic replace on the I/O worker); several `set` calls in a tick are one save |
| Start | saving begins once `load` completed (or could not be posted), so defaults never overwrite data still being read |
| Restore | one `Observable::set`; not echoed back as a save |
| Entry | `tessera-persist v<N>` then the body, inside Storage's envelope; `N` is the store version, independent of `StorageConfig::format_version` |
| Older `N` | `Options::migrate(from, body)` returns the current body, or nothing (`MigrationFailed`, defaults kept); with no hook the body is decoded as is; the entry is rewritten once |
| Newer `N` | `FutureVersion`, defaults kept, saving disabled for the run so an older build never overwrites newer data |
| Missing, corrupt, foreign | `NotFound`, `Unreadable`, `BadEntry`: defaults kept, Storage records the diagnostic |
| Destroyed mid-load | the late completion is dropped |

Tests: `tests/unit/appfw_persist_tests.cpp` (adapter over a fake disk), `tests/unit/codegen_store_tsx_runtime_tests.cpp` (generated codec). The notes sample persists its `NotesUiStore` this way (`samples/notes/src/persistence.cpp`).

## 13. Plain user-chosen files (issue #1247)

A file the user picked through a shell dialog is not an app-private entry: it must be a real `.json`
(or any other) file another program can open, with no `TSR1` header and no storage-root path. The
storage module adds two bounded entry points that skip the envelope and the root:

| Call | Behavior |
| --- | --- |
| `Storage::read_file(path, token, callback)` | reads the raw bytes (`std::expected<std::string, StorageError>`), bounded by `StorageConfig::max_file_bytes` |
| `Storage::write_file(path, data, token, callback)` | atomically replaces `path` with `data` through `atomic_replace`: same-directory temp, flush, replace, `Durability` applies |

The path is the security boundary, and it is the **same** rule as the shell's: `shell_path_check`
(`include/tessera/appfw/shell_path.hpp`) requires an absolute path, no `..` component, no NUL, at most
`kMaxShellPathBytes`, and a non-executable extension. That source file is built into
`tessera_appfw_core` so storage enforces the rule without linking the shell module (sibling layer-1
modules do not depend on each other). The rule is still string-only: the platform open is what
touches the file system on the I/O worker.

- **Bounds.** `StorageConfig::max_file_bytes` defaults to 16 MiB. A larger write is refused at submit
  (the submit contract: return false, no completion); a larger read reports `TooLarge`, step
  `read-file`.
- **Permission.** A platform refusal maps to `StorageErrorCode::AccessDenied` (both the plain-file
  read path and `atomic_replace`'s `io_error` now map `hal::FileErrorCode::AccessDenied`); it is
  recorded in diagnostics under the redacted entry name `user-file`, never the full path (section 8
  of `platform-shell-v1.md`).
- **Cancellation and executor.** Pre-submit cancellation returns false untouched; a cancellation
  during the write removes the temp file and keeps the target's old bytes; completions run on the
  draining thread. No new thread or blocking call exists.
- **Platforms.** `NativeFileSystem`'s `read`/`write`/`replace`/flush on Windows and Linux back the
  calls; `FakeFileSystem` records the same steps. A `FileSystem` that does not implement a primitive
  reports `Unsupported` through its existing default; there is no streaming plain-file form
  (`load_stream`/`save_stream` stay envelope entries).

Tests: `tests/unit/appfw_storage_file_tests.cpp` (raw round trip with no envelope, path refusals
before any I/O, both size directions, pre-submit and mid-write cancellation, `AccessDenied` and
redaction, and a real native-file round trip under the scratch directory).
