// SPDX-License-Identifier: MIT

// The byte plane of the studio's project IO (issue #1144, follow-up of #581): read, replace, rename and
// delete a project's binary assets (fonts, images) in the opened folder.
//
// `project-io.js` is the text plane and refuses anything that is not a text kind. This module is the only
// other place a write happens, and it is narrower: only the `asset` kind, every path re-confined and
// resolved from the root by path, an 8 MiB cap per asset, and the same `findConflicts` check as Save --
// a file that changed on disk since load is returned as a conflict and nothing is written until the
// caller resolves it. A rename moves the bytes and never overwrites an existing file. For a zip project
// the bytes live in memory (`entry.readBytes`); the page applies the same change list to its model.

import {
  MAX_ASSET_BYTES,
  ProjectIoError,
  assetTooLarge,
  ensureWritable,
  fileHandleAt,
  findConflicts,
} from './project-io.js';
import { FILE_KIND, classifyPath, confinePath } from './project-paths.js';

function assertAsset(path, context) {
  const confined = confinePath(path);
  if (classifyPath(confined, context) !== FILE_KIND.asset) {
    throw new ProjectIoError('not-accepted', `${JSON.stringify(path)} is not an asset the studio writes`);
  }
  return confined;
}

/**
 * Reads one asset from the opened root; `null` when it is absent.
 * @returns {Promise<{bytes: Uint8Array, lastModified: number} | null>}
 */
export async function readBytes(root, path) {
  const handle = await fileHandleAt(root, path, false);
  if (handle === null) {
    return null;
  }
  const file = await handle.getFile();
  if (file.size > MAX_ASSET_BYTES) {
    throw assetTooLarge(file.size);
  }
  return { bytes: new Uint8Array(await file.arrayBuffer()), lastModified: file.lastModified };
}

async function writeOne(root, path, bytes) {
  if (!(bytes instanceof Uint8Array)) {
    throw new ProjectIoError('not-accepted', `${JSON.stringify(path)}: the bytes to write are not a byte array`);
  }
  if (bytes.length > MAX_ASSET_BYTES) {
    throw assetTooLarge(bytes.length);
  }
  const handle = await fileHandleAt(root, path, true);
  const writable = await handle.createWritable();
  try {
    await writable.write(bytes);
  } finally {
    await writable.close();
  }
  return (await handle.getFile()).lastModified;
}

async function removeOne(root, path) {
  const segments = path.split('/');
  let directory = root;
  try {
    for (const segment of segments.slice(0, -1)) {
      directory = await directory.getDirectoryHandle(segment);
    }
    await directory.removeEntry(segments[segments.length - 1]);
  } catch (error) {
    if (error?.name !== 'NotFoundError') {
      throw error;
    }
  }
}

/**
 * Applies pending binary changes: `{op: 'write', path, bytes}` (replace or add), `{op: 'rename', from, to}`
 * (move; the target must not exist) and `{op: 'delete', path}`.
 *
 * Everything is validated and conflict-checked before the first write. When a touched file changed on
 * disk since load, nothing is written and `conflicts` lists them.
 *
 * @param {object} root a directory handle
 * @param {Array<object>} changes
 * @param {Map<string, number>} baseline each file's `lastModified` at load
 * @param {object} [context] `tessera.json`'s declared assets (what `loadDirectory` returns)
 * @returns {Promise<{conflicts: string[], written: Map<string, number>, removed: string[]}>}
 */
export async function applyBinaryChanges(root, changes, baseline, context = {}) {
  const plan = [];
  for (const change of changes) {
    if (change.op === 'write') {
      plan.push({ op: 'write', path: assertAsset(change.path, context), bytes: change.bytes });
    } else if (change.op === 'rename') {
      plan.push({ op: 'rename', from: assertAsset(change.from, context), to: assertAsset(change.to, context) });
    } else if (change.op === 'delete') {
      plan.push({ op: 'delete', path: assertAsset(change.path, context) });
    } else {
      throw new ProjectIoError('not-accepted', `unknown binary change ${JSON.stringify(change.op)}`);
    }
  }
  const touched = new Set(plan.flatMap((item) => (item.op === 'rename' ? [item.from] : [item.path])));
  const conflicts = await findConflicts(root, touched, baseline);
  const written = new Map();
  const removed = [];
  if (conflicts.length > 0) {
    return { conflicts, written, removed };
  }
  // A rename target that exists is refused up front, so a half-applied list is not a rename's doing.
  for (const item of plan) {
    if (item.op === 'rename' && (await fileHandleAt(root, item.to, false)) !== null) {
      throw new ProjectIoError('duplicate', `${JSON.stringify(item.to)} already exists`);
    }
  }
  await ensureWritable(root);
  for (const item of plan) {
    if (item.op === 'write') {
      written.set(item.path, await writeOne(root, item.path, item.bytes));
    } else if (item.op === 'delete') {
      await removeOne(root, item.path);
      removed.push(item.path);
    } else {
      const source = await readBytes(root, item.from);
      if (source === null) {
        throw new ProjectIoError('not-accepted', `${JSON.stringify(item.from)} no longer exists`);
      }
      written.set(item.to, await writeOne(root, item.to, source.bytes));
      await removeOne(root, item.from);
      removed.push(item.from);
    }
  }
  return { conflicts, written, removed };
}
