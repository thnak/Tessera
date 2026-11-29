// SPDX-License-Identifier: MIT

// The page's side of the `assets` service (#581, ADR-060, docs/specs/studio-services-v1.md section 17): the
// project's text files go to a worker as a snapshot and references, a rename plan, an inspection or a replace
// plan come back as plain data. Asset bytes ride inside the request that needs them. A newer request of a type
// supersedes the older (`null`), a killed worker is restarted from the next snapshot, and a refusal is a sentence.

import { ServiceClient } from "../../services/client.js";
import { assetServiceSource } from "../../services/asset-service.js";
import assetInfoText from "../../asset-info.js?raw";
import { browserWorker, type BrowserWorkerHandle } from "./service-worker";

export interface AssetReference {
  /** The snapshot id of the file, valid for the request it rode on. */
  file: number;
  path: string;
  offset: number;
  length: number;
  specifier: string;
  kind: "string" | "url";
  line: number;
  column: number;
}

export interface AssetInfo {
  class: "image" | "font" | "other";
  bytes: number;
  format?: string;
  width?: number;
  height?: number;
  family?: string;
  style?: string;
  fullName?: string;
  copyright?: string;
  license?: string;
  licenseUrl?: string;
  symbols?: string[];
  images?: number;
  note?: string;
  warnings: string[];
}

export type RenamePlan =
  | { ok: true; from: string; to: string; references: number; warnings: string[]; edits: { file: number; path: string; offset: number; length: number; newText: string }[] }
  | { ok: false; reason: string };

export type ReplacePlan = { ok: true; before: AssetInfo; after: AssetInfo; warnings: string[] } | { ok: false; reason: string };

export interface BudgetHint {
  level: "ok" | "warn" | "over";
  ratio: number;
  message: string;
}

export type Outcome<T> = { ok: true; value: T } | { ok: false; message: string };

/** The project's text files as [id, text, path]. */
export type AssetEntries = readonly [number, string, string][];

export interface AssetClient {
  references(entries: AssetEntries, path: string): Promise<Outcome<AssetReference[]> | null>;
  renamePlan(entries: AssetEntries, path: string, to: string, allPaths: readonly string[]): Promise<Outcome<RenamePlan> | null>;
  inspect(entries: AssetEntries, path: string, bytes: ArrayBuffer): Promise<Outcome<{ info: AssetInfo; references: number }> | null>;
  replacePlan(entries: AssetEntries, path: string, oldBytes: ArrayBuffer, newBytes: ArrayBuffer, maxBytes?: number): Promise<Outcome<ReplacePlan> | null>;
  budget(entries: AssetEntries, assetBytes: number, budgetBytes: number): Promise<Outcome<BudgetHint> | null>;
  dispose(): void;
}

const SUPERSEDED = new Set(["TESSERA_STUDIO_CANCELLED", "TESSERA_STUDIO_STALE"]);

export function createAssetClient(
  createWorker: () => BrowserWorkerHandle = () => browserWorker(assetServiceSource(assetInfoText)),
): AssetClient {
  const service = new ServiceClient({ name: "assets", createWorker });
  let starting: Promise<unknown> | null = null;

  const ask = async <T>(entries: AssetEntries, type: string, payload: Record<string, unknown>): Promise<Outcome<T> | null> => {
    try {
      starting ??= service.start().catch((error) => {
        starting = null;
        throw error;
      });
      await starting;
      const value = (await service.withRecovery(async () => {
        await service.setSnapshot(entries);
        return service.request(type, payload);
      })) as T;
      return { ok: true, value };
    } catch (error) {
      const code = (error as { code?: string }).code ?? "";
      if (SUPERSEDED.has(code)) {
        return null;
      }
      return { ok: false, message: String((error as Error).message ?? error) };
    }
  };

  return {
    async references(entries, path) {
      const outcome = await ask<{ references: AssetReference[] }>(entries, "references", { path });
      return outcome === null ? null : outcome.ok ? { ok: true, value: outcome.value.references } : outcome;
    },
    renamePlan: (entries, path, to, allPaths) => ask<RenamePlan>(entries, "renamePlan", { path, to, allPaths: [...allPaths] }),
    inspect: (entries, path, bytes) => ask(entries, "inspect", { path, bytes }),
    replacePlan: (entries, path, oldBytes, newBytes, maxBytes) =>
      ask<ReplacePlan>(entries, "replacePlan", maxBytes === undefined ? { path, oldBytes, newBytes } : { path, oldBytes, newBytes, maxBytes }),
    budget: (entries, assetBytes, budgetBytes) => ask<BudgetHint>(entries, "budget", { assetBytes, budgetBytes }),
    dispose: () => service.dispose(),
  };
}
