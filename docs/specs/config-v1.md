# App config v1

Status: implemented (issue #1898). The layered settings an app reads at run time through
`tessera::appfw::Config` (`include/tessera/appfw/config.hpp`, library `tessera_appfw_config`).
Rationale: [`../design/config.md`](../design/config.md). Build-time project settings are a different
thing: [`project-config-v1.md`](project-config-v1.md).

## 1. Layers

Later layers win, per key:

1. built-in defaults (`ConfigSchema::defaults`);
2. `tessera.json` `config.values` (`ConfigSchema::project`);
3. file and directory sources, in the order given;
4. the process environment;
5. the in-program override (`Config::set_override`).

The layer of a source decides its precedence, not its position in the list.

## 2. Keys and the allowlist

A key is `[A-Za-z_][A-Za-z0-9_.-]*`, at most 128 bytes. Only declared keys are read, from any layer;
every other key is ignored, and the environment is never enumerated. The environment variable of a
key has the same name, with no mapping (a shell cannot set a name with `.` or `-`; use
`[A-Za-z0-9_]` names for values meant to come from a shell). Reading an undeclared key returns
`undeclared`, an unset one `missing`. Values are text; `get_bool` accepts `true`, `false`, `1`, `0`
and `get_int` a whole decimal integer, else `wrong_type`. A value is at most 64 KiB.

## 3. Sources

| Source | Reads | Watched |
|---|---|---|
| `JsonFileConfigSource` | one JSON object, at most 1 MiB. Nested objects join with `.`; a string, number or boolean sets the key; `null` leaves it unset; an array or an object under a declared key is `bad_value`. A missing file is an empty layer | its parent directory |
| `DirectoryConfigSource` | entries in name order: `*.json` as above, any other file named like a declared key sets it to the file content with one trailing newline removed. Names starting with `.` are skipped; at most 256 used files. A missing directory is an empty layer | the directory |
| `TextFileConfigSource` | one file's whole content, at most 64 KiB, as the value of one declared key | its parent directory |
| `ProcessEnvConfigSource` | the declared names in the process block; on Windows also their registry values (below) | on `EnvironmentChanged` (Windows) |
| `MemoryConfigSource` | values set by a test or tool | never |

### 3.1 Environment changes (Windows)

Windows does not update the environment block of a running process. When the process has read its
environment, it also records, for each declared name, the persisted value: `HKCU\Environment` over
`HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Environment`, and for `PATH` the machine
value, `;`, then the user value. `REG_EXPAND_SZ` references `%NAME%` resolve from the same two keys,
else the process environment; an unknown name stays as written. A referenced name need not be
declared, and it is not exposed.

A later read compares with that record. Only a value that **differs** replaces the process value
(a deleted one unsets the key), so what a parent process set on purpose stays; a value changed back
restores the process value. A registry read that fails is an `unreadable` source (section 4).

The OS announces a change with `WM_SETTINGCHANGE` "Environment". The process platform records it
as the system event `EnvironmentChanged` ([os-events-v1](os-events-v1.md) section 2.7). The app
receives it through `appfw::SystemEventBridge::environment()`, so pass the bridge as
`ConfigHost::system_events`; the reload is debounced and reads off the UI thread. Events reach the
bridge when a window host drains the platform's queue. An app with no bridge, or with no window and
no code of its own draining `Platform::poll_system_events` into the bridge, keeps the values it
started with (a reload for another reason still reads the registry). Other platforms cannot tell a
process of a change: the environment is read once.

## 4. Reading and reloading

`load()` is the synchronous startup read; call it before the first frame. A source that fails there
contributes nothing and the error is returned.

- `startup()`: the snapshot of that first read.
- `current()`: the newest snapshot, callable from any thread. A snapshot is immutable: take it once
  per request or tick.
- `changed()`: an `Observable` generation counter, notified at most once per scheduler flush.

A change signal starts a debounce (250 ms, restarted by further signals, at most 2 s from the first).
The read runs on the I/O executor's background lane and applies when the completion queue drains; an
older read never overwrites a newer one. A snapshot is published only when a value differs.

A reload applies every source or none. On any error the last good snapshot stays, `last_error()`
names it and one `Warn` record is logged per distinct failure, carrying the source's file name, an
error code and at most a key name. No value and no file content reaches a diagnostic.

Where a directory cannot be watched (absent, a network or WSL share, no watcher on the platform), or
the watch is lost, the sources are read every 2 s instead. A symlinked file is watched in the
directory of the link; a change made only to its target elsewhere is not seen.

## 5. `tessera.json`

```json
"config": {
  "allowed": ["api_base_url", "api.timeoutMs"],
  "values": { "api.timeoutMs": 5000 }
}
```

`allowed` is required when `config` is present; `values` is optional, its keys must be listed and its
values are strings, numbers or booleans. Other members are errors. `config.values` is compiled into
the app, so it must not hold secrets. `tessera_codegen` then emits `<module>_config.hpp` with
`config_schema(defaults)`, which returns the `ConfigSchema`.

## 6. Versioning

Adding a source kind or an optional member is a minor change; changing precedence, the key rule or
a file format is a new version of this document.
