// SPDX-License-Identifier: MIT

// Directory actions of the workspace (issue #391, #963): rename, delete and create a folder.
//
// Split from `page-workspace.ts` to keep that file inside the size limit. The rules are the pure plans in
// `project-folder-ops.js`; this applies a plan in one state update. A folder is a path prefix, so a
// move or delete is a set of file moves or deletes; an *empty* folder (one the session made with New
// folder, `emptyDirs`) is only a path in the state and is never written to disk or to a zip.

import { useCallback, type Dispatch, type MutableRefObject, type SetStateAction } from "react";
import { fileAt, projectFile, type ProjectFile } from "./lib/project";
import {
  dropEmptyDirs,
  filesUnder,
  moveEmptyDirs,
  planEmptyDirMove,
  planFolderDelete,
  planFolderMove,
  planNewFolder,
} from "../project-folder-ops.js";
import type { WorkspaceState } from "./page-workspace";

export function byPath(left: ProjectFile, right: ProjectFile): number {
  return left.path < right.path ? -1 : left.path > right.path ? 1 : 0;
}

interface DirOpsDeps {
  stateRef: MutableRefObject<WorkspaceState>;
  setState: Dispatch<SetStateAction<WorkspaceState>>;
  buffers: MutableRefObject<Map<string, string>>;
  removedTexts: MutableRefObject<Map<string, string>>;
  deleteFile: (path: string) => void;
}

export function useDirOps({ stateRef, setState, buffers, removedTexts, deleteFile }: DirOpsDeps) {
  const createDir = useCallback((path: string): string | null => {
    const plan = planNewFolder(stateRef.current.files, stateRef.current.emptyDirs, path);
    if (!plan.ok) {
      return plan.reason;
    }
    setState((previous) => ({ ...previous, emptyDirs: [...previous.emptyDirs, plan.path].sort(), selected: plan.path }));
    return null;
  }, []);

  const renameDir = useCallback((from: string, to: string): string | null => {
    const current = stateRef.current;
    const plan = planFolderMove(current.files, from, to);
    if (!plan.ok) {
      const empty = filesUnder(current.files, from).length === 0 ? planEmptyDirMove(current.files, current.emptyDirs, from, to) : plan;
      if (!empty.ok) {
        return empty.reason;
      }
      setState((previous) => ({
        ...previous,
        emptyDirs: empty.emptyDirs,
        selected: previous.selected === from ? to : previous.selected,
        collapsed: moveEmptyDirs(previous.collapsed, from, to),
      }));
      return null;
    }
    const byOld = new Map(plan.moves.map((move) => [move.from, move.to]));
    const moved = plan.moves.map((move) => {
      const source = fileAt(current.files, move.from) as ProjectFile;
      const text = buffers.current.get(move.from) ?? source.text;
      return { move, text, file: { ...projectFile(move.to, text), text } };
    });
    for (const { move, text } of moved) {
      const original = fileAt(current.files, move.from) as ProjectFile;
      if (!current.added.includes(move.from) && !removedTexts.current.has(move.from)) {
        removedTexts.current.set(move.from, original.text);
      }
      buffers.current.delete(move.from);
      buffers.current.set(move.to, text);
    }
    const renamed = (path: string): string => byOld.get(path) ?? path;
    setState((previous) => {
      const gone = (path: string): boolean => byOld.has(path);
      const wasAdded = (path: string): boolean => previous.added.includes(path);
      const open = previous.open.map(renamed);
      return {
        ...previous,
        files: [...previous.files.filter((file) => !gone(file.path)), ...moved.map((entry) => entry.file)].sort(byPath),
        open,
        preview: previous.preview === null ? null : renamed(previous.preview),
        active: renamed(previous.active),
        side: previous.side.map(renamed),
        selected: byOld.has(previous.selected) ? renamed(previous.selected) : previous.selected === from ? to : previous.selected,
        emptyDirs: moveEmptyDirs(previous.emptyDirs, from, to),
        collapsed: moveEmptyDirs(previous.collapsed, from, to),
        dirty: [...previous.dirty.filter((path) => !gone(path)), ...moved.map((entry) => entry.move.to)],
        added: [...previous.added.filter((path) => !gone(path)), ...moved.map((entry) => entry.move.to)],
        removed: [
          ...previous.removed.filter((path) => !moved.some((entry) => entry.move.to === path)),
          ...moved.map((entry) => entry.move.from).filter((path) => !wasAdded(path) && !previous.removed.includes(path)),
        ],
      };
    });
    return null;
  }, [setState]);

  const deleteDir = useCallback(
    (path: string): string | null => {
      const plan = planFolderDelete(stateRef.current.files, path);
      const hadEmpty = stateRef.current.emptyDirs.some((dir) => dir === path || dir.startsWith(`${path}/`));
      if (!plan.ok && !(hadEmpty && filesUnder(stateRef.current.files, path).length === 0)) {
        return plan.reason;
      }
      for (const file of plan.ok ? plan.paths : []) {
        deleteFile(file);
      }
      setState((previous) => ({ ...previous, emptyDirs: dropEmptyDirs(previous.emptyDirs, path) }));
      return null;
    },
    [deleteFile],
  );

  return { createDir, renameDir, deleteDir };
}
