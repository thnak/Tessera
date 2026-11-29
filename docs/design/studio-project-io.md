# Studio project IO (issue #391): zip container and path confinement

Status: the two modules are wired into the React shell (section 5): Open folder, Open zip and drop, Save with a
conflict check, Download project.
Issue: [#391](https://github.com/thnak/Tessera/issues/391), studio slices D-S2 and D-S4.
Spec: [`designer-studio-v1.md`](../specs/designer-studio-v1.md) section 7 (project load, edit and save)
and section 10 (the path rule).
Predecessors: [`studio-page.md`](studio-page.md) (the merged page this was going to extend).

The owner's decision of 2026-11-16 made the studio an IDE in the browser: open a folder of a UI project,
edit it through a file tree, save back. That is D-S2 (the shell) and D-S4 (project IO). **ADR-054**
(issue #422) then made the front end React 19 + Vite, and `AGENTS.md` now lists #422 as blocking #391,
so the shell work waits for that rewrite.

Two pieces of #391 are not about the shell at all, and they are the two the issue cannot be accepted
without: the **zip container** (the load and export route in every browser without the File System
Access API) and the **path-confinement rule** (the one place the feature can do real harm, because it
reads arbitrary files a person selected and writes some back). Both are plain ES modules with no
imports and no DOM, so the React shell imports them unchanged. This note is their contract, so the next
lane does not re-derive it.

## 1. The zip container: `designer/web/studio-zip.js`

```js
import { writeZip, readZip, crc32, ZipError } from './studio-zip.js';

const bytes = writeZip([{ path: 'ui/App.tsx', bytes: new TextEncoder().encode(text) }]);
const entries = await readZip(bytes);   // [{ path, bytes }]
```

**`writeZip(entries) -> Uint8Array`.** STORE only (method 0), because a preview project is text and
deflate would be a compression implementation for a few hundred kilobytes. Deterministic: entries are
sorted by path and the timestamp is fixed at 1980-01-01, so the same project writes the same bytes twice.
That is a requirement, not a nicety: it is what lets "Download project" produce a comparable archive and
what lets the round-trip test compare bytes rather than "equivalent archives".

**`readZip(bytes) -> Promise<[{ path, bytes }]>`.** STORE **and** DEFLATE. A zip a person actually has
came from Finder, Explorer or `zip -r` and is deflated, so a STORE-only reader would refuse almost every
real file. The inflater is the platform's `DecompressionStream('deflate-raw')` (a platform
primitive), so there is still no dependency. Every entry's CRC-32 is verified.

**`crc32(bytes) -> number`** is exported because writing a zero there produces a file that opens in
some readers and fails in others.

**Every refusal is a named `ZipError`**, never a half-loaded project. A shell branches on `code`:

| Case | `code` |
|---|---|
| a corrupt or truncated body | `crc` / `truncated` |
| an encrypted entry | `encrypted` |
| a compression method nothing here reads | `method` |
| a Unix symlink entry (a path out of the archive) | `symlink` |
| the same entry name twice | `duplicate` |
| a ZIP64 archive | `zip64` |
| a file that is not a zip | `signature` |
| a body that inflates past its declared size | `crc` |

The last row is the zip-bomb guard: the central directory declares the exact uncompressed size, so the
reader stops the stream one byte past it and cancels the decompressor, instead of buffering a gigabyte
before the CRC could disagree.

**What it deliberately does not do: path safety.** `readZip` returns entry names verbatim and says
nothing about whether they are safe. Confinement is one decision in one place (section 2), so a caller
must run every entry through `confinePath` before using it. This is why the two modules are separate
files.

## 2. Path confinement: `designer/web/project-paths.js`

**The rule.** Every project-relative path the studio handles — a zip entry name, a
`FileSystemHandle` name joined to its parent, a path a shell constructed, a path a save will write —
must name a file *inside* the opened project folder. `confinePath` is that rule and the only place it is
decided.

```js
import { confinePath, PathError, isConfined } from './project-paths.js';

confinePath('ui/App.tsx');    // 'ui/App.tsx'
confinePath('./ui//App.tsx'); // 'ui/App.tsx'  (normalized)
confinePath('../outside.tsx'); // throws PathError { code: 'traversal' }
confinePath('/etc/passwd');    // throws PathError { code: 'absolute' }
```

**The canonical form** is the compiler's `ModuleSource::file` form
(`include/tessera/compiler/lowering/node_lowering.hpp`): project-relative, POSIX separators, no leading
`./`. A string that reaches a `FileSystemDirectoryHandle`, a zip entry or the compiler is this form.

**What it refuses, with the code a message names:**

| Input | `code` | Why |
|---|---|---|
| `/etc/passwd`, `C:/Windows/...` | `absolute` | outside the root |
| `../outside.tsx`, `ui/../..` | `traversal` | leaves the root |
| `ui\App.tsx`, `\\server\share` | `backslash` | a Windows escape or a malformed entry; APPNOTE 4.4.17.1 requires `/` |
| `NUL`, `con`, `ui/COM1.tsx` | `reserved` | a Win32 device, not a file; the stem before the first dot is what Windows resolves |
| `ui/\u0000App.tsx` | `control` | not a path |
| `''`, `'.'`, `'./'` | `empty` | names no file |
| longer than `LIMITS.maxPathBytes` | `too-long` | refused, never truncated |

**The property a caller leans on**, asserted over the whole accepted corpus in the test: a canonical path
never starts with `/`, never contains `..`, never contains a backslash, and canonicalizing it again
changes nothing. That is what makes "never construct a path outside the opened folder" true by
construction rather than by review.

**Agreement with the compiler.** `joinProjectPath(base, specifier)` mirrors the C++
`join_project_path` (`src/compiler/lowering/src/project_path.cpp`), so the file the studio thinks an
import names is the file the compiler reads. A disagreement here would be a preview of a different file
than the build compiles, so the cases are copied from the C++ function.

**The accepted-file rule.** `classifyPath(path, context) -> FILE_KIND` is the spec's section 7 set:
`source` (`.tsx`/`.jsx`), `stylesheet` (`.css`), `config` (`tessera.json`), `theme` (`assets.theme`), and
`asset` (a font or image the config names). Everything else — C++, generated output, `node_modules`,
build output, a stray binary — is `other`, `isTextKind(kind)` is false, and that single decision produces
the tree's lock badge *and* the "never sent to the viewer, never written" guarantee. **Locked does not mean
hidden** (the owner's decision of 2026-11-17, `designer-studio-v1.md` section 7): a locked *text* file (C++, a
generated header, a README; `FILE_KIND.viewOnly`, `isViewOnlyKind`) opens in the editor read-only, read lazily
when opened and under the per-file cap. `isTextKind` stays false for it, so the viewer guarantee is still one
branch: Save, Download and the viewer all filter on the text kinds, which is asserted by a marker that never
appears in anything they take. A binary, an over-cap file and anything under an opaque directory (`node_modules`,
`build`, ...) stays name and size only. ADR-040's "the developer class is never edited" is therefore one branch,
not a check the UI has to remember.

**The limits are the real ones**, not `ui.limits.*` (documented but unread, issue #405):
`maxFileBytes` is the compiler's own `TESSERA_JSX_LIMIT_FILE_SIZE` (1 MiB), so a file this module
accepts is a file the front end will read rather than refuse one stage later. The rest are the owner's
figures of 2026-11-16 in issue #391 (500 files, 20 MiB total), plus `maxTreeEntries` (a tree a hostile
folder cannot flood) and `maxArchiveBytes`. `limitMessage(key)` gives each a sentence that names it, so a
refusal is never "a limit was exceeded".

## 3. What the React shell (#422) needs from this layer

The shell has to build the tree, the editor, the save and the export. What it can take from here without
re-deciding anything:

1. **Confinement on every way in.** Call `confinePath` on a zip entry name before using it, and on each
   `FileSystemHandle.name` joined to its parent directory as the folder walk descends. A handle whose
   name is refused should stop the walk with the `PathError`'s code rather than be skipped silently — a
   skipped directory is a project that looks complete and is not.
2. **Confinement on the way out.** A save must re-confine each path it writes and resolve it from the
   root by path (split the confined result on `/` and walk `getDirectoryHandle`/`getFileHandle`), never
   from a handle remembered at load. Then a renamed or removed directory in the in-memory model cannot
   redirect a write. `writeProject` in the deferred pane did exactly this and is worth re-deriving the
   same way.
3. **The accepted set decides reading, editing and sending.** `classifyPath` + `isTextKind`: a path that
   is not a text kind is a row with a size and a lock. Nothing else should have an opinion, or the tree
   and the viewer will disagree about what is locked.
4. **`readZip`/`writeZip` for the zip route**, and `ZipError.code` for the message. `writeZip` needs the
   *current* text of every editable file, so an unsaved edit is in the export.
5. **`LIMITS` and `limitMessage`** for the size and count refusals, so the numbers live in one place.
6. **`extensionOf`, `parentOf`, `baseName`, `isUnder`** for the tree: the folder view is derived from a
   flat path list, so the zip route and the folder route produce the same tree for the same project.

What the shell must still decide, and this layer does not: which file is the entry (`tessera.json`'s
`app.entry`, else the first `.tsx` in path order); what a save writes (only the files that changed);
when it writes (an explicit action — there is no autosave anywhere in the studio); and how a conflict is
presented (keep mine / take disk / cancel, before writing anything).

## 4. Tests

Both are Node, need no browser, and are the only verification this change has:

| Command | Cases | Covers |
|---|---|---|
| `node scripts/ci/preview_project_io.mjs` | 16 | the zip round trip, determinism, binary data, a deflated entry, and all eight named refusals including the zip bomb |
| `node scripts/ci/preview_project_paths.mjs` | 41 | every confinement case as a table, the total/closed properties, `joinProjectPath` against the C++ function, `classifyPath`, `isTextKind`, the limits, and the no-DOM/no-imports claim |

Both suites read the module's own source for the last assertion, so "the React shell imports this
unchanged" is checked rather than described.

## 5. The shell wiring (the rest of #391)

`designer/web/project-io.js` is the third framework-independent module. It reduces a folder handle, a zip
and a test's path list to the same *raw entries* (`path`, `size`, `lastModified`, a lazy `read`) and
`buildProject` turns them into the project: every path through `confinePath`, every file through
`classifyPath` (with the `assets` of `tessera.json` as context), every limit checked **from sizes alone before
a byte is read**, and nothing read at load for a locked file (a view-only one is read when opened). A folder and the zip of that folder are therefore the
same project (asserted by `scripts/ci/preview_project_load.mjs`). The page side is `src/page-project-io.ts` and
`src/regions/ProjectBar.tsx`.

| Piece | Behaviour |
|---|---|
| Open folder | `showDirectoryPicker({ mode: "readwrite" })`; a browser without it says so and points at the zip. The handle is used through its public methods only, so the Node gate drives it with a fake and the browser probe with an OPFS directory |
| Open zip / drop | a file input and a drop on the workspace; a zip of a folder (one wrapper directory above `tessera.json`) loads with that directory as the root |
| Opaque directories | `node_modules`, `.git`, `build`, `dist`, `out`, `.vite` are **not walked**: each is one locked row, so a hostile folder cannot flood the tree. This narrows the issue's "listed locked" to one row per directory |
| Limits | 500 editable files, 1 MiB per file, 20 MiB total, 5000 tree entries, 64 MiB archive: refused with the sentence `limitMessage` gives, and a refused open leaves the previous project in place |
| Replace | opening over unsaved edits asks first |
| Save | explicit only (Ctrl/Cmd+S or the button); `queryPermission`/`requestPermission` first; before writing, each file's `lastModified` is compared with the value recorded at load. A changed file raises *Keep mine / Take disk / Cancel* and nothing is written until the person chooses |
| Focus | when the tab regains focus the note says how many files changed on disk (no file watcher exists) |
| New file / Rename / Delete | buttons under the load bar act on the selected row. A new path is confined and must be an accepted text type (`.tsx`, `.jsx`, `.css`, `.json`); a duplicate, a path under a file, or a folder's path is refused with a sentence. **Nothing touches the disk until Save**: a created file is written then, a renamed file is a create plus a delete, and a deleted file is removed from the folder by `deleteFiles` (confined, text kinds only, a missing file is fine). Deleting asks for confirmation at the click, and a file deleted in the page but changed on disk is a conflict like any other write. Rename does **not** rewrite imports in other files, and the note says so (the owner's decision, 2026-11-16) |
| Recent projects | the folders opened before are kept in IndexedDB (`recent-folder.js`): a bounded list (10) of name, last-opened time and the `FileSystemDirectoryHandle`, newest first, one entry per directory (`isSameEntry`). The project bar shows a *Recent projects* dropdown; picking one is the click that lets `ensureWritable` ask for access again (`queryPermission`, then `requestPermission`). A folder that no longer resolves is removed with a message, never a silent empty project. *Forget* clears the list and touches no file. A zip has no handle, so it is not listed (a loaded zip says it is a copy). The old single remembered folder is migrated as the first entry. Storage that is unavailable means nothing is remembered and nothing breaks (`scripts/ci/preview_recent_projects.mjs`) |
| Entry component | the canvas apply report carries `components` (the components the **entry file** declares, in source order, from the compiler's own evaluation) and `component` (the one previewed). With more than one, a *Component* dropdown appears in the preview column; picking one passes its name to `tessera_canvas_apply`, an unknown name is an error and never a fallback, and a refused apply keeps the last good list. Opening another project resets the choice to the entry's first |
| Drafts | unsaved edits are kept in this browser's IndexedDB (`drafts.js`) every two seconds while there are any, and when the tab is hidden, under a key of the project's source and name. Each entry records the text it was edited **from**; after a load the draft is *offered* (**Restore draft** / **Discard**), never applied silently, and an entry is restored only onto a file whose text is still exactly that base. A file that changed on disk since is skipped and named, a stale draft (nothing fits) is dropped, and a file the person has already started editing again is not overwritten. Saving clears the draft; storage that is unavailable means no draft and no error. Bounded like a project (500 files, 1 MiB each, 20 MiB total) |
| Version history (#583) | `snapshots.js`, `snapshot-store.js` and `line-diff.js` are the framework-independent half of per-file local snapshots. A snapshot is a file's text at a save (or before a format or rename), kept per project key in this browser's IndexedDB (`tessera-studio-history`), never uploaded and never in a share link. Bounded at 50 per file and 20 MiB per project (oldest first; a file over 1 MiB is refused by name), a save equal to the file's newest snapshot adds nothing, and ids are `<path hash>-<content hash>-<sequence>` so a history replays to the same ids. Restore is `restoreEdit`: one minimal UTF-16 replacement, applied as an ordinary editor transaction so Undo returns the working text. The diff is Myers' line diff with UTF-16 spans per segment, bounded (past 2000 edited lines it reports one replacement). Storage that is missing or throws is an empty history, and a full quota is the named result `quota` after one retry with half the budget. `node scripts/ci/preview_snapshots.mjs` (no browser). The page side: `page-history.ts` records a snapshot after the folder write of a save (hook from `page-project-io.ts`), from `onBeforeFormat` in `editor/editor-target.ts` (the text Format Document or format-on-save is about to rewrite, formattable files only) and before a rename (the history then moves with the file or folder: `renamePath`, `renameTree`). `regions/HistoryPanel.tsx` (`view.history`) lists the active file's versions newest first with the lines each differs by and the changed lines of the selected one (`lib/history-model.ts`, capped at 400 lines). Restore records the working text as a "Before restore" version, then dispatches the one minimal edit as a single CodeMirror transaction (`applyEditorEdit`), so Ctrl+Z undoes it in one step; a file the editor does not show gets its buffer written. `history.restorePrevious` restores the newest version that differs. `node scripts/ci/preview_history_model.mjs` (after `build:chrome`) |
| View-only files | a locked text file is listed with a lock badge and, when selected, opens read-only in the editor (`page-view-only.ts`): `readViewOnly` in `project-io.js` reads it then, refuses an over-cap size before reading, and reports `binary` for a NUL byte or invalid UTF-8. The text is kept as `viewText`, a field no sender, saver or exporter reads; the editor shows a banner and cannot change it |
| Stale generated files | a view-only `<Component>.g.hpp` / `.g.h` whose source is newer gets a `stale?` badge in the tree and a one-line "May be out of date" note above the editor (`generated-staleness.js`, owner decision 2026-11-17). The source is the `.tsx` named for the component, else the single file declaring it; no source, an ambiguous one or an unknown time (a zip carries none) shows nothing. It compares load-time `lastModified` values (a saved source uses its new time) and is advisory: it never blocks viewing, saving or the preview. It is not re-statted on focus, so a header regenerated while the tab is open is judged at the next open |
| Download | a deterministic *project package* (section 7): the accepted text files with the editor's text, the locked text files that fit the cap, and a manifest with each file's time |

**Verification.** `node scripts/ci/preview_project_load.mjs` (18 cases, no browser) and
`scripts/ci/preview_browser_project_io.mjs` (Chromium, run by hand from a directory whose `node_modules` has
playwright: the zip route, Download round trip, the named refusals, and the folder route against a real
origin-private-file-system handle including a conflict, the file operations and the remembered folder). The one thing neither can do is the OS folder picker,
which needs a user gesture and is checked by hand.

## 6. Still not implemented

Rewriting imports on rename, and the picker's OS dialog under automation. **Empty folders (#963)**: the model
still has no empty directory on disk or in a zip, but a session may hold some. `file.newFolder` (File menu, tree
context menu) adds a path to `WorkspaceState.emptyDirs`; the tree unions it with the file prefixes, Rename and
Delete act on it, nested ones follow a folder move or delete, and it is never written at Save or zipped (the note
says "not saved until it holds a file"). Rules: `planNewFolder`, `planEmptyDirMove`, `moveEmptyDirs`,
`dropEmptyDirs` in `project-folder-ops.js`; the apply step is `page-workspace-dirs.ts`. Renaming/moving and deleting a directory are done as plans over the files under the prefix
(`designer/web/project-folder-ops.js`, gate `preview_project_folder_ops.mjs`): Rename and Delete act on a
selected folder row, every file moves or goes together (a new path plus a pending delete each, written at Save),
a folder holding a locked file is refused naming it, and the target is confined like any path. The probe's section 6 and 7 cover the file operations and the remembered folder. Version history (#583) is wired (panel, save/format/rename hooks, restore command); `scripts/ci/preview_browser_history.mjs` is its by-hand Playwright probe (a folder project: two saves, `history.restorePrevious`, the Before restore version, one Ctrl+Z per restore).

## 7. The project package (version 1)

A zip carries no modification times, so a project that travels as a plain zip cannot say whether a generated
header is older than its source. **Download project** therefore writes a *project package*: an ordinary zip
plus one manifest, `tessera-project.json`, at the archive root (`designer/web/project-package.js`, no new
dependency; the CRC-32 is the one the zip container already computes).

```json
{ "format": "tessera-project", "version": 1,
  "files": { "ui/Home.tsx": [1700000500, 25, "9a3c01ef"], "gen/Home.g.hpp": [1700000100, 28] } }
```

| Field | Meaning |
|---|---|
| `format` | the constant `"tessera-project"`; anything else is refused (`format`) |
| `version` | an integer; this reader understands up to **1** |
| `files` | project-relative POSIX path to `[seconds, size, crc32?]`: modification time in whole epoch seconds (compact, and enough for an older-than comparison), byte size, and an optional lower-case 8-digit hex CRC-32 |

**Rules.**
- **Forward compatible.** Unknown top-level keys, unknown row items after the third and an unlisted file are
  ignored (an unlisted file just has an unknown time). A manifest of a **newer version is refused** with a
  message naming both versions (`version`), because a reader cannot know what a newer writer meant; a version
  that is not a positive integer is `malformed`. Changing a field's meaning needs a new version; adding an
  optional field does not.
- **Integrity.** A listed file whose size differs from the manifest is refused (`size`), and one whose
  checksum differs is refused (`hash`): the package was changed after it was written, and a refusal names the
  file. The manifest is a record of what was written, not a signature; it gives no protection against a
  hostile author, only against accidents.
- **Not a project file.** The manifest is removed before the project is built, so it never appears in the
  tree, the limits or a save. It is found at the root, or one wrapper directory down together with
  `tessera.json`.
- **Plain zips still open.** No manifest means no times (`0`), so the stale advice is silent, exactly as
  before. Every refusal is a `PackageError` with a `code`; the page shows its message.
- **Deterministic.** Keys are sorted and the writer is handed each file's time, so the same project writes the
  same bytes. An edited file is stamped with the time of the download, an untouched one keeps the time it had
  on disk.
- **What it holds.** The accepted text files with their edits, plus the locked *text* files that fit the file
  cap (read the way the view-only editor reads them), so the generated headers travel and the stale advice
  works after the package is reopened. A binary or over-cap locked file is not included.

`node scripts/ci/preview_project_package.mjs` covers the round trip with times, byte determinism, a plain zip,
a newer version, unknown keys, a changed size, a changed checksum, a malformed manifest and the stale advice
end to end.

## 6. The byte plane for assets (#1144)

`designer/web/project-io-bytes.js` is the only other writer besides `writeFiles`, and it is narrower: the
`asset` kind only (fonts and images, by `tessera.json` `assets` or extension), every path re-confined and
resolved from the root, an 8 MiB per-asset cap (`MAX_ASSET_BYTES`, above the 1 MiB text cap).

- **Read.** An asset entry from `loadDirectory` or `loadZip` carries a lazy `readBytes()`; nothing is read at
  load. `readBytes(root, path)` re-reads one from the folder.
- **Write.** `applyBinaryChanges(root, changes, baseline, context)` takes `write` (replace or add), `rename`
  (move; an existing target is a `duplicate` refusal) and `delete`. It validates the whole list and runs
  `findConflicts` first: a file changed on disk since load returns `conflicts` and nothing is written.
  `loadDirectory`'s baseline now includes assets for that check.
- **Zip.** The bytes are in memory, so the page applies the same change list to its model.

Not wired yet (tracked in #1144's follow-up): the workspace's pending binary changes, the Assets panel
preview, replace and rename actions (with `renamePlan` reference edits), and the Playwright case.
Verification: `node scripts/ci/preview_project_bytes.mjs` (9 cases, no browser).
