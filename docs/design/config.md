# Layered app config

Why [`../specs/config-v1.md`](../specs/config-v1.md) looks as it does (issue #1898).

## Shape

A process is not told when its environment changes, so there is no "watch env". The design is a
layered config with per-source change notification, where only files and directories change. The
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

## Not done

- **Windows environment changes.** `WM_SETTINGCHANGE("Environment")` does not update the environment
  block of a running process, so re-reading it returns the old values. Seeing new ones means reading
  the registry or building a fresh block, which would override variables the parent process set
  explicitly. That precedence choice is not made; the environment is read once.
- Migrating the existing `getenv` call sites: most are in layers below `appfw`.
- FSEvents and mobile watch backends (those platforms poll, except Android, which uses inotify).
