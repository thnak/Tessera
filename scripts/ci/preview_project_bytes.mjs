// SPDX-License-Identifier: MIT
//
// The studio's byte plane for project assets, tested without a browser (issue #1144, follow-up of #581).
//
//   node scripts/ci/preview_project_bytes.mjs
//
// `designer/web/project-io-bytes.js` reads, replaces, renames and deletes assets (fonts, images) through a
// directory handle's public methods, so an in-memory fake stands in for the real handle. Asserted: an asset's
// bytes are read only on demand (folder and zip), a replace round-trips exact bytes, a rename moves the bytes
// and never overwrites, a file changed on disk is a conflict with nothing written, and only the asset kind
// can be written (text and locked files are refused).

import assert from 'node:assert/strict';

import { ProjectIoError, loadDirectory, loadZip, MAX_ASSET_BYTES } from '../../designer/web/project-io.js';
import { applyBinaryChanges, readBytes } from '../../designer/web/project-io-bytes.js';
import { PathError } from '../../designer/web/project-paths.js';
import { writeZip } from '../../designer/web/studio-zip.js';

let failures = 0;
async function test(name, body) {
  try {
    await body();
    process.stdout.write(`ok   ${name}\n`);
  } catch (error) {
    failures += 1;
    process.stdout.write(`FAIL ${name}\n     ${error && error.message ? error.message : error}\n`);
  }
}

const encoder = new TextEncoder();
let clock = 1000;
const notFound = () => Object.assign(new Error('missing'), { name: 'NotFoundError' });

class FakeFile {
  constructor(bytes, lastModified) {
    this.bytes = bytes;
    this.lastModified = lastModified;
    this.reads = 0;
  }
  get size() {
    return this.bytes.length;
  }
  async arrayBuffer() {
    this.reads += 1;
    return this.bytes.buffer.slice(this.bytes.byteOffset, this.bytes.byteOffset + this.bytes.length);
  }
}
class FakeFileHandle {
  constructor(file) {
    this.kind = 'file';
    this.file = file;
  }
  async getFile() {
    return this.file;
  }
  async createWritable() {
    const handle = this;
    const parts = [];
    return {
      async write(part) {
        parts.push(typeof part === 'string' ? encoder.encode(part) : part);
      },
      async close() {
        clock += 1;
        const all = new Uint8Array(parts.reduce((sum, part) => sum + part.length, 0));
        let at = 0;
        for (const part of parts) {
          all.set(part, at);
          at += part.length;
        }
        handle.file = new FakeFile(all, clock);
      },
    };
  }
}
class FakeDir {
  constructor() {
    this.kind = 'directory';
    this.children = new Map();
  }
  async *entries() {
    yield* this.children.entries();
  }
  async getDirectoryHandle(name, { create } = {}) {
    if (!this.children.has(name)) {
      if (!create) throw notFound();
      this.children.set(name, new FakeDir());
    }
    return this.children.get(name);
  }
  async getFileHandle(name, { create } = {}) {
    if (!this.children.has(name)) {
      if (!create) throw notFound();
      this.children.set(name, new FakeFileHandle(new FakeFile(new Uint8Array(), (clock += 1))));
    }
    return this.children.get(name);
  }
  async removeEntry(name) {
    if (!this.children.delete(name)) throw notFound();
  }
}
function folder(files) {
  const root = new FakeDir();
  for (const [path, content] of Object.entries(files)) {
    const segments = path.split('/');
    let dir = root;
    for (const segment of segments.slice(0, -1)) {
      if (!dir.children.has(segment)) dir.children.set(segment, new FakeDir());
      dir = dir.children.get(segment);
    }
    const bytes = typeof content === 'string' ? encoder.encode(content) : content;
    dir.children.set(segments.at(-1), new FakeFileHandle(new FakeFile(bytes, (clock += 1))));
  }
  return root;
}
const fileAt = (root, path) => path.split('/').reduce((node, segment) => node?.children.get(segment), root);

const FONT = new Uint8Array([0, 1, 2, 3, 255, 254]);
const PROJECT = {
  'tessera.json': '{"app":{"entry":"ui/App.tsx"},"assets":{"fonts":["fonts/Inter.ttf"],"images":["img"]}}',
  'ui/App.tsx': 'export function App() { return <View/>; }',
  'fonts/Inter.ttf': FONT,
  'img/logo.png': new Uint8Array([137, 80, 78, 71]),
  'src/native.cpp': '// locked',
};

async function open(files = PROJECT) {
  const root = folder(files);
  const project = await loadDirectory(root);
  return { root, ...project };
}

await test('an asset entry reads its bytes on demand and only then', async () => {
  const { root, entries } = await open();
  const font = entries.find((entry) => entry.path === 'fonts/Inter.ttf');
  assert.equal(fileAt(root, 'fonts/Inter.ttf').file.reads, 0);
  assert.deepEqual([...(await font.readBytes())], [...FONT]);
  assert.equal(fileAt(root, 'fonts/Inter.ttf').file.reads, 1);
  assert.equal(entries.find((entry) => entry.path === 'ui/App.tsx').readBytes, undefined);
  assert.equal(entries.find((entry) => entry.path === 'src/native.cpp').readBytes, undefined);
});

await test('a zip project exposes the same asset bytes', async () => {
  const archive = writeZip(
    Object.entries(PROJECT).map(([path, content]) => ({
      path,
      bytes: typeof content === 'string' ? encoder.encode(content) : content,
    })),
  );
  const { entries } = await loadZip(archive);
  assert.deepEqual([...(await entries.find((entry) => entry.path === 'img/logo.png').readBytes())], [137, 80, 78, 71]);
});

await test('an over-cap asset is refused from its size without a read', async () => {
  const { entries } = await open({ ...PROJECT, 'fonts/Inter.ttf': new Uint8Array(MAX_ASSET_BYTES + 1) });
  await assert.rejects(
    entries.find((entry) => entry.path === 'fonts/Inter.ttf').readBytes(),
    (error) => error instanceof ProjectIoError && error.code === 'limit' && error.limit === 'maxAssetBytes',
  );
});

await test('readBytes of the folder returns the exact bytes, or null when absent', async () => {
  const { root } = await open();
  assert.deepEqual([...(await readBytes(root, 'fonts/Inter.ttf')).bytes], [...FONT]);
  assert.equal(await readBytes(root, 'fonts/Missing.ttf'), null);
});

await test('replace writes the exact bytes and reports the new time', async () => {
  const { root, baseline, context } = await open();
  const next = new Uint8Array([9, 0, 9, 0, 200]);
  const result = await applyBinaryChanges(root, [{ op: 'write', path: 'fonts/Inter.ttf', bytes: next }], baseline, context);
  assert.deepEqual(result.conflicts, []);
  assert.ok(result.written.get('fonts/Inter.ttf') > 1000);
  assert.deepEqual([...fileAt(root, 'fonts/Inter.ttf').file.bytes], [...next]);
});

await test('rename moves the bytes, removes the source, and never overwrites', async () => {
  const { root, baseline, context } = await open();
  const result = await applyBinaryChanges(root, [{ op: 'rename', from: 'img/logo.png', to: 'img/brand/logo2.png' }], baseline, context);
  assert.deepEqual(result.removed, ['img/logo.png']);
  assert.deepEqual([...fileAt(root, 'img/brand/logo2.png').file.bytes], [137, 80, 78, 71]);
  assert.equal(fileAt(root, 'img/logo.png'), undefined);

  const second = await open({ ...PROJECT, 'img/other.png': new Uint8Array([1]) });
  await assert.rejects(
    applyBinaryChanges(second.root, [{ op: 'rename', from: 'img/logo.png', to: 'img/other.png' }], second.baseline, second.context),
    (error) => error instanceof ProjectIoError && error.code === 'duplicate',
  );
  assert.deepEqual([...fileAt(second.root, 'img/other.png').file.bytes], [1], 'the target was not touched');
  assert.ok(fileAt(second.root, 'img/logo.png'), 'the source is still there');
});

await test('delete removes the asset, and a missing one is not an error', async () => {
  const { root, baseline, context } = await open();
  await applyBinaryChanges(root, [{ op: 'delete', path: 'img/logo.png' }], baseline, context);
  assert.equal(fileAt(root, 'img/logo.png'), undefined);
  await applyBinaryChanges(root, [{ op: 'delete', path: 'img/logo.png' }], new Map(), context);
});

await test('a file changed on disk is a conflict and nothing is written', async () => {
  const { root, baseline, context } = await open();
  const handle = fileAt(root, 'fonts/Inter.ttf');
  handle.file = new FakeFile(new Uint8Array([7]), (clock += 1));
  const result = await applyBinaryChanges(
    root,
    [
      { op: 'write', path: 'fonts/Inter.ttf', bytes: new Uint8Array([1, 2]) },
      { op: 'delete', path: 'img/logo.png' },
    ],
    baseline,
    context,
  );
  assert.deepEqual(result.conflicts, ['fonts/Inter.ttf']);
  assert.deepEqual([...handle.file.bytes], [7]);
  assert.ok(fileAt(root, 'img/logo.png'), 'the other change did not apply either');
});

await test('only assets are writable: text, locked files and escapes are refused before any write', async () => {
  const { root, baseline, context } = await open();
  const bytes = new Uint8Array([1]);
  for (const path of ['ui/App.tsx', 'src/native.cpp', 'tessera.json']) {
    await assert.rejects(
      applyBinaryChanges(root, [{ op: 'write', path, bytes }], baseline, context),
      (error) => error instanceof ProjectIoError && error.code === 'not-accepted',
      path,
    );
  }
  await assert.rejects(
    applyBinaryChanges(root, [{ op: 'rename', from: 'img/logo.png', to: 'ui/Stolen.tsx' }], baseline, context),
    (error) => error instanceof ProjectIoError && error.code === 'not-accepted',
  );
  await assert.rejects(
    applyBinaryChanges(root, [{ op: 'write', path: '../evil.png', bytes }], baseline, context),
    (error) => error instanceof PathError,
  );
  await assert.rejects(
    applyBinaryChanges(root, [{ op: 'write', path: 'img/a.png', bytes: 'text' }], baseline, context),
    (error) => error instanceof ProjectIoError && error.code === 'not-accepted',
  );
  await assert.rejects(
    applyBinaryChanges(root, [{ op: 'write', path: 'img/a.png', bytes: new Uint8Array(MAX_ASSET_BYTES + 1) }], baseline, context),
    (error) => error instanceof ProjectIoError && error.code === 'limit',
  );
  assert.equal(fileAt(root, 'img/a.png'), undefined);
});

process.stdout.write(failures === 0 ? '\nproject bytes: all cases passed\n' : `\nproject bytes: ${failures} failed\n`);
if (failures > 0) {
  process.exitCode = 1;
}
