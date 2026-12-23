# Layered app config

Why [`../specs/config-v1.md`](../specs/config-v1.md) looks as it does (issue #1898).

## Shape

A process's environment block never changes under it, so there is no "watch env". The design is a
layered config with per-source change notification: files, directories and, on Windows, the
persisted environment. The
three read lifetimes follow .NET's `IOptions`, `IOptionsSnapshot` and `IOptionsMonitor`, except that
the monitor is an `Observable` delivered on the UI thread, not a callback on a watcher thread.

## Threads

- `hal::FileWatcher` (`include/tessera/hal/file_watcher.hpp`) owns one thread: inotify on Linux and
  Android, `ReadDirectoryChangesW` on Windows. Its sink only posts to the `CompletionQueue`; a post
  refused by a full queue is delivered again.
- The debounce and the polling fallback are `TimerQueue` entries, so `ManualClock` tests them.
- Reads are `IoTask`s, never on the UI thread. The sources are shared with the task, so a `Config`
  destroyed during a read is safe.

A signal carries no file name: any signal means "read every source again and compare". That one
rule covers rename-based saves, event overflow and touched-but-unchanged files. The comparison is of
the merged values, which is exact where a content hash would be approximate.

## Secrets

Values may be tokens. The snapshot has no dump, diagnostics name only sources and keys, parse errors
carry no position or excerpt, and nothing outside the allowlist is held.

## Windows environment changes

Owner decision of 2026-12-23: keep a live re-read, delivered through a registered dispatcher. The
dispatcher is the typed system-event path of #1849 (`Platform` queue, `SystemEventBridge` cell), not
a second mechanism: subscribing is an `Observable` subscription, so unsubscribing inside a
notification or after the bridge died is already safe. A registry read alone would override what a
parent process set, hence the comparison with the values at startup
([spec](../specs/config-v1.md#31-environment-changes-windows)). The HAL seam
(`hal::EnvironmentRegistry`) reads one value; merging, expansion and `PATH` are portable code, tested
with a fake. The broadcast needs a top-level window, so the platform owns a hidden one beside its
message-only window.

## Not done

- Migrating the existing `getenv` call sites: most are in layers below `appfw`.
- FSEvents and mobile watch backends (those platforms poll, except Android, which uses inotify).
