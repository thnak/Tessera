// SPDX-License-Identifier: MIT
//
// Browser check of version history (#583): saving a folder project keeps a version of the file, the Version
// History panel (view.history) lists it, Restore Previous Version applies the newest differing version as ONE
// editor edit (a single Ctrl+Z returns the working text), and the panel's Restore button restores a chosen one.
//
//   node scripts/ci/preview_browser_history.mjs [site-dir]
//
// The folder picker needs a user gesture, so it is stubbed with a real origin-private directory handle (as
// preview_browser_project_io.mjs does). Not a repository test: run it from a directory whose node_modules has
// playwright, after assembling the site.
import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join, normalize } from 'node:path';
import { chromium } from 'playwright';

const MIME = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8', '.wasm': 'application/wasm', '.ttf': 'font/ttf', '.txt': 'text/plain; charset=utf-8' };
const site = process.argv[2] ?? 'build/pages';
const server = createServer(async (request, response) => {
  const url = new URL(request.url, 'http://127.0.0.1');
  let path = normalize(decodeURIComponent(url.pathname));
  if (path === '/' || path === '\\') path = '/index.html';
  try {
    const body = await readFile(join(site, path));
    response.writeHead(200, { 'content-type': MIME[extname(path).toLowerCase()] ?? 'application/octet-stream', 'cache-control': 'no-store' });
    response.end(body);
  } catch {
    response.writeHead(404);
    response.end();
  }
});
await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
const browser = await chromium.launch({ args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan', '--use-angle=swiftshader'] });
const page = await (await browser.newContext()).newPage();
const errors = [];
page.on('pageerror', (error) => errors.push(String(error)));
await page.goto(`http://127.0.0.1:${server.address().port}`, { waitUntil: 'load' });

let failures = 0;
const check = (name, ok, detail) => {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${detail ? '  -- ' + detail : ''}`);
  if (!ok) failures += 1;
};
const command = (id) => page.evaluate((name) => window.__tesseraWorkbench.run(name), id);
const text = () => page.evaluate(() => window.__tesseraEditor.text());
const edit = (next) => page.evaluate((value) => window.__tesseraEditor.edit(value), next);

const PROJECT = {
  'tessera.json': '{ "schemaVersion": 2, "app": { "name": "history-probe", "entry": "ui/Home.tsx", "namespace": "history_probe" } }\n',
  'ui/Home.tsx': 'export function Home() {\n  return <View><Text>v0</Text></View>;\n}\n',
};
await page.evaluate(async (files) => {
  const root = await navigator.storage.getDirectory();
  try { await root.removeEntry('histproj', { recursive: true }); } catch { /* absent */ }
  const dir = await root.getDirectoryHandle('histproj', { create: true });
  for (const [path, body] of Object.entries(files)) {
    let at = dir;
    const parts = path.split('/');
    for (const part of parts.slice(0, -1)) at = await at.getDirectoryHandle(part, { create: true });
    const writable = await (await at.getFileHandle(parts.at(-1), { create: true })).createWritable();
    await writable.write(body);
    await writable.close();
  }
  window.showDirectoryPicker = async () => dir;
}, PROJECT);

await command('file.openFolder');
await page.waitForFunction(() => /Folder: histproj/.test(document.getElementById('project-name')?.textContent ?? ''));
await page.locator('.tree-row[data-path="ui/Home.tsx"]').click();
await page.waitForFunction(() => window.__tesseraEditor?.text().includes('v0'));

const save = async () => {
  await page.locator('#source').press('Control+s');
  await page.waitForFunction(() => /saved/.test(document.getElementById('project-note')?.textContent ?? ''));
};
await edit((await text()).replace('v0', 'v1'));
await save();
await edit((await text()).replace('v1', 'v2'));
await save();
const v2 = await text();
await edit(v2.replace('v2', 'v3 unsaved'));
const working = await text();

await command('view.history');
await page.waitForSelector('#history-panel .history-row');
const rows = () => page.locator('#history-panel .history-row').allInnerTexts();
check('each save kept a version, newest first', (await rows()).length === 2 && /Saved/.test((await rows())[0]), JSON.stringify(await rows()));

await command('history.restorePrevious');
await page.waitForFunction((expected) => window.__tesseraEditor.text() === expected, v2);
check('Restore Previous Version applies the newest differing version', (await text()) === v2);
await page.waitForFunction(() => document.querySelectorAll('#history-panel .history-row').length === 3);
check('the replaced working text is kept as a Before restore version', /Before restore/.test((await rows())[0]), JSON.stringify(await rows()));

await page.locator('#source').press('Control+z');
await page.waitForFunction((expected) => window.__tesseraEditor.text() === expected, working);
check('one Undo returns the working text', (await text()) === working);

await page.locator('#history-panel .history-row').nth(2).click();
await page.locator('#history-panel .history-restore').click();
await page.waitForFunction(() => window.__tesseraEditor.text().includes('v1'));
check('the panel restores a chosen older version', (await text()).includes('v1') && !(await text()).includes('v2'));
await page.locator('#source').press('Control+z');
await page.waitForFunction((expected) => window.__tesseraEditor.text() === expected, working);
check('and that restore is one Undo too', (await text()) === working);

check('no page errors', errors.length === 0, errors.join(' | '));
console.log(`\n${failures === 0 ? 'all version history checks passed' : `${failures} check(s) failed`}`);
await browser.close();
server.close();
process.exit(failures === 0 ? 0 : 1);
