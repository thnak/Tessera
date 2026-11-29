// SPDX-License-Identifier: MIT

// The page's side of the asset editor (#581): the project's images and fonts, the references to the selected
// asset in source and CSS (a click opens the span), a dry run of a rename (how many references would move, what
// would collide) and a check of a file the person picks (format, size, dimensions, family and license).
//
// **What is not here yet.** The workspace holds text only: an asset's bytes are never read into the page and a
// locked file is never written, so the panel cannot preview the project's own copy, replace it or move it. Those
// need a byte plane in the project IO (see the issue that follows #581). The pieces that need none are here,
// and the worker already answers the replace plan the byte plane will ask for.

import { useCallback, useEffect, useRef, useState } from "react";
import { assetClass } from "../asset-info.js";
import { createAssetClient, type AssetClient, type AssetInfo, type AssetReference, type RenamePlan } from "./lib/asset-client";
import type { Problem } from "./lib/problems";
import type { Workspace } from "./page-workspace";

export interface AssetRow {
  path: string;
  name: string;
  class: "image" | "font";
}

export interface AssetsHandle {
  rows: AssetRow[];
  selected: string;
  /** The references to the selected asset; `null` while they load. */
  references: AssetReference[] | null;
  /** The dry-run answer of the last rename preview. */
  plan: RenamePlan | null;
  /** What the last file check read, with the file's name. */
  checked: { name: string; info: AssetInfo } | null;
  /** A refusal or a note as a sentence; empty when there is none. */
  message: string;
  select(path: string): void;
  previewRename(to: string): void;
  check(file: File): void;
  open(reference: AssetReference): void;
}

export interface AssetsDeps {
  workspace: Workspace;
  reveal: (problem: Problem) => void;
  visible: boolean;
  createClient?: () => AssetClient;
}

/** The size above which a picked file is not read for a check. */
export const CHECK_LIMIT_BYTES = 16 * 1024 * 1024;

export function assetRows(paths: readonly string[]): AssetRow[] {
  const rows: AssetRow[] = [];
  for (const path of paths) {
    const kind = assetClass(path);
    if (kind === "image" || kind === "font") {
      rows.push({ path, name: path.slice(path.lastIndexOf("/") + 1), class: kind });
    }
  }
  return rows;
}

export function useAssets(deps: AssetsDeps): AssetsHandle {
  const depsRef = useRef(deps);
  depsRef.current = deps;
  const clientRef = useRef<AssetClient | null>(null);
  const [selected, setSelected] = useState("");
  const [references, setReferences] = useState<AssetReference[] | null>(null);
  const [plan, setPlan] = useState<RenamePlan | null>(null);
  const [checked, setChecked] = useState<{ name: string; info: AssetInfo } | null>(null);
  const [message, setMessage] = useState("");

  const client = (): AssetClient => {
    clientRef.current ??= (depsRef.current.createClient ?? createAssetClient)();
    return clientRef.current;
  };
  useEffect(
    () => () => {
      clientRef.current?.dispose();
      clientRef.current = null;
    },
    [],
  );

  const files = deps.workspace.state.files;
  const dirty = deps.workspace.state.dirty;
  const rows = assetRows(files.map((file) => file.path));
  const current = rows.some((row) => row.path === selected) ? selected : (rows[0]?.path ?? "");

  const entries = useCallback((): [number, string, string][] => {
    const { workspace } = depsRef.current;
    return workspace.state.files.filter((file) => file.editable).map((file, index) => [index, workspace.textOf(file.path), file.path]);
  }, []);

  useEffect(() => {
    if (!deps.visible || current === "") {
      setReferences(current === "" ? [] : null);
      return;
    }
    let live = true;
    void client()
      .references(entries(), current)
      .then((outcome) => {
        if (!live || outcome === null) {
          return;
        }
        setReferences(outcome.ok ? outcome.value : []);
        setMessage(outcome.ok ? "" : outcome.message);
      });
    return () => {
      live = false;
    };
    // dirty is a dependency: an edit changes the text without changing the file list.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [deps.visible, current, files, dirty, entries]);

  const select = useCallback((path: string) => {
    setSelected(path);
    setReferences(null);
    setPlan(null);
    setMessage("");
  }, []);

  const previewRename = useCallback(
    (to: string) => {
      if (current === "") {
        return;
      }
      const allPaths = depsRef.current.workspace.state.files.map((file) => file.path);
      void client()
        .renamePlan(entries(), current, to.trim(), allPaths)
        .then((outcome) => {
          if (outcome === null) {
            return;
          }
          setPlan(outcome.ok ? outcome.value : null);
          setMessage(outcome.ok ? "" : outcome.message);
        });
    },
    [current, entries],
  );

  const check = useCallback(
    (file: File) => {
      if (file.size > CHECK_LIMIT_BYTES) {
        setMessage(file.name + " is over the " + CHECK_LIMIT_BYTES / (1024 * 1024) + " MiB limit.");
        return;
      }
      void file.arrayBuffer().then(async (bytes) => {
        const outcome = await client().inspect(entries(), file.name, bytes);
        if (outcome === null) {
          return;
        }
        if (outcome.ok) {
          setChecked({ name: file.name, info: outcome.value.info });
          setMessage("");
        } else {
          setMessage(outcome.message);
        }
      });
    },
    [entries],
  );

  const open = useCallback((reference: AssetReference) => {
    const { workspace, reveal } = depsRef.current;
    const shown = reference.specifier;
    if (!workspace.textOf(reference.path).startsWith(shown, reference.offset)) {
      setMessage("The file changed since this list was made; it is being read again.");
      return;
    }
    reveal({
      key: 0, severity: "info", code: "", message: "", file: reference.path,
      line: reference.line, column: reference.column, offset: reference.offset, length: reference.length,
    });
  }, []);

  return { rows, selected: current, references, plan, checked, message, select, previewRename, check, open };
}
