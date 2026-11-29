// SPDX-License-Identifier: MIT
//
// Browser acceptance for the style override layer wired into the page (issue #585; ported to the workbench in
// #1163): edit a colour in the inspector, see the frame repaint, commit it, see the file text change, and see the
// app keep its state (no full re-init). Also the Undo/Redo routing (rule D3) in a real focus model and a
// stale-buffer commit being rejected. Optional screenshots of the inspector in light and dark.
//
//   node scripts/ci/preview_browser_override_commit.mjs [site-dir] [--shots dir]
//
// The project is opened through the page's own Open Zip route (`ensureProject`), the Button is found with the
// engine's picker (`uiIdAt`) and its colour is read as the engine resolved it (`computedStyle`): headless
// Chromium does not composite a presented WebGPU frame, so a screenshot strip of the canvas is flat and cannot
// tell red from green. Run by `run_webgpu_browser_gates.sh` on a host with a WebGPU adapter.

import { createServer } from 'node:http';
import { mkdir, readFile } from 'node:fs/promises';
import { extname, join, normalize } from 'node:path';
import { launchGpuBrowser } from './browser_gpu.mjs';
import { computedStyle, editEntry, editSheet, rgbOf, selectFile, tab, uiIdAt, ENTRY } from './studio_project.mjs';

const args = process.argv.slice(2);
const shotsAt = args.indexOf('--shots');
const shots = shotsAt >= 0 ? args[shotsAt + 1] : null;
const site = args.find((a, i) => !a.startsWith('--') && (shotsAt < 0 || i !== shotsAt + 1)) ?? 'build/pages';
if (shots) await mkdir(shots, { recursive: true });

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.json': 'application/json', '.wasm': 'application/wasm', '.ttf': 'font/ttf', '.txt': 'text/plain' };
const server = createServer(async (request, response) => {
  let path = normalize(decodeURIComponent(new URL(request.url, 'http://x').pathname));
  if (path === '/' || path === '\\') path = '/index.html';
  try {
    const bytes = await readFile(join(site, path));
    response.writeHead(200, { 'content-type': MIME[extname(path)] ?? 'application/octet-stream', 'cache-control': 'no-store' });
    response.end(bytes);
  } catch {
    response.writeHead(404, { 'content-type': 'text/plain' });
    response.end('not found');
  }
});
await new Promise((done) => server.listen(0, '127.0.0.1', done));
const base = `http://127.0.0.1:${server.address().port}`;

const browser = await launchGpuBrowser();
const page = await (await browser.newContext({ viewport: { width: 1440, height: 900 } })).newPage();
const errors = [];
page.on('pageerror', (error) => errors.push(String(error)));
page.on('console', (message) => message.type() === 'error' && !/404|Failed to load resource/.test(message.text()) && errors.push(message.text()));

let failures = 0;
function check(name, ok, detail) {
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${name}${detail ? '  -- ' + detail : ''}`);
  if (!ok) failures += 1;
}

const editorText = () => page.evaluate(() => window.__tesseraEditor.text());
const editKeys = () =>
  page.evaluate(() => {
    const c = window.__tesseraWorkbench.context();
    return { target: c['edit.target'], canUndo: c['edit.canUndo'], canRedo: c['edit.canRedo'], undo: c['edit.undoTitle'] };
  });
const stateText = async () => ((await page.locator('#stat-state').textContent().catch(() => '')) ?? '').trim();

// The Button's resolved background colour: what the engine painted with (see the header for why not a screenshot).
let buttonId = null;
async function colour() {
  const value = await computedStyle(page, buttonId, 'background-color');
  return rgbOf(value) ?? { r: -1, g: -1, b: -1 };
}
const isRed = (c) => c.r > 200 && c.g < 90 && c.b < 90;

const SOURCE = `export function Screen(): Node {
  const [count, setCount] = useState<int>(0);
  return (
    <View className="page">
      <Button onClick={() => setCount(count + 1)}>Add {count}</Button>
    </View>
  );
}
`;
const CSS = `.page { display: flex; flex-direction: column; background-color: rgb(30, 30, 40); width: 320px; height: 240px; }
Button { width: 300px; height: 200px; background-color: rgb(20, 160, 60); }
`;

await page.goto(base, { waitUntil: 'load' });
await tab(page, 'canvas');
await page.waitForTimeout(600);
await editEntry(page, SOURCE);
await editSheet(page, CSS);
// The editor must show the entry before the commit: it is the file the commit patches, and a buffer keeps its undo
// history only while it stays open.
await selectFile(page, ENTRY);
await page.locator('#restart-app').click();
await page.waitForTimeout(2500);

const geometry = await page.evaluate(() => {
  const canvas = document.getElementById('canvas');
  const box = canvas.getBoundingClientRect();
  return { left: box.left + canvas.clientLeft, top: box.top + canvas.clientTop, width: canvas.clientWidth, height: canvas.clientHeight, lw: canvas.width / devicePixelRatio, lh: canvas.height / devicePixelRatio };
});
const onButton = { x: geometry.left + (100 * geometry.width) / geometry.lw, y: geometry.top + (100 * geometry.height) / geometry.lh };
buttonId = await uiIdAt(page);
check('the engine picker finds a node to address', buttonId !== null);

// Give the app some state, so "no full re-init" is observable.
await page.mouse.click(onButton.x, onButton.y);
await page.waitForTimeout(500);
const stateBefore = await stateText();
check('the app has state before any override', /count=[1-9]/.test(stateBefore), stateBefore);

// Select the Button with the inspector.
await page.locator('#inspect-toggle').click();
await page.mouse.click(onButton.x, onButton.y);
await page.waitForSelector('.inspect-heading');
check('the inspector names the node', /^Button #/.test((await page.locator('.inspect-heading').textContent()) ?? ''));
check('authored values are not marked as overrides', (await page.locator('.is-overridden').count()) === 0);
check('the button is not red before the override', !isRed(await colour()), JSON.stringify(await colour()));

// Refused value: the diagnostic code shows inline and nothing changes.
await page.fill('.inspect-override-form [data-field="property"]', 'colour');
await page.fill('.inspect-override-form [data-field="value"]', 'red');
await page.press('.inspect-override-form [data-field="value"]', 'Enter');
await page.waitForSelector('.inspect-diagnostic');
check('a refused value shows its TESSERA_CSS code', /TESSERA_CSS_/.test((await page.locator('.inspect-diagnostic').first().textContent()) ?? ''));
check('a refusal leaves no override', (await page.locator('.inspect-override').count()) === 0);

// Set a colour with the swatch: one override, marked, and the frame repaints.
await page.fill('input[data-field="swatch:background-color"]', '#ff0000');
await page.waitForSelector('.inspect-override[data-property="background-color"]');
await page.waitForTimeout(600);
check('the override is listed and badged', (await page.locator('.inspect-override .inspect-value').first().textContent()) === '#ff0000' && (await page.locator('.inspect-badge').count()) >= 1);
check('the engine resolves the button red', isRed(await colour()), JSON.stringify(await colour()));
check('state survived the override', (await stateText()) === stateBefore, `${stateBefore} -> ${await stateText()}`);

// Undo / redo routing.
await page.locator('.inspect-revert').focus();
let keys = await editKeys();
check('focus in the inspector targets the override stack', keys.target === 'override' && keys.canUndo && /Set background-color on Button/.test(keys.undo), JSON.stringify(keys));
await page.keyboard.press('Control+z');
await page.waitForTimeout(500);
check('Ctrl+Z on the inspector reverts the override and the colour', (await page.locator('.inspect-override').count()) === 0 && !isRed(await colour()));
await page.locator('.inspect-revert').focus().catch(() => {});
await page.keyboard.press('Control+y');
await page.waitForTimeout(500);
check('Ctrl+Y brings it back', (await page.locator('.inspect-override').count()) === 1 && isRed(await colour()));
await page.locator('.inspect-override-form [data-field="property"]').focus();
keys = await editKeys();
check('a text field keeps the browser undo (target native)', keys.target === 'native', JSON.stringify(keys));
await page.keyboard.type('abc');
await page.keyboard.press('Control+z');
check('native undo changed the field, not the override stack', (await page.locator('.inspect-override').count()) === 1);

// Commit inline: the file text changes, the colour stays red, the overrides settle, the app is not re-initialised.
await page.locator('.inspect-commit-button[data-destination="inline"]').click();
await page.waitForSelector('.inspect-commit-answer[data-status]', { timeout: 15000 });
const status = await page.locator('.inspect-commit-answer').getAttribute('data-status');
check('the commit round trip settled', status === 'committed', status + ' ' + (await page.locator('.inspect-commit-answer').textContent()));
const committed = await editorText();
check('the file text changed', /style=/.test(committed) && /#ff0000/i.test(committed));
await page.waitForTimeout(600);
check('no overrides remain after the settle', (await page.locator('.inspect-override').count()) === 0);
check('the button is red from the source now', isRed(await colour()), JSON.stringify(await colour()));
check('state survived the commit (no full re-init)', (await stateText()) === stateBefore, `${stateBefore} -> ${await stateText()}`);

// The text history holds ONE entry for the commit; the override stack holds nothing of that node.
await page.locator('#source').click();
keys = await editKeys();
check('the Edit menu names the commit in the editor', keys.target === 'text' && /Commit style to Button/.test(keys.undo), JSON.stringify(keys));
await page.keyboard.press('Control+z');
await page.waitForTimeout(800);
check('one Ctrl+Z in the editor reverts the commit', !/style=/.test(await editorText()));
check('and the colour follows the source', !isRed(await colour()), JSON.stringify(await colour()));

// A stale buffer is rejected: type, then commit before the preview has evaluated the keystroke.
buttonId = (await uiIdAt(page)) ?? buttonId;
await page.mouse.click(onButton.x, onButton.y);
await page.waitForSelector('.inspect-heading');
await page.fill('input[data-field="swatch:background-color"]', '#00aa00');
await page.waitForSelector('.inspect-override[data-property="background-color"]');
const before = await editorText();
await page.evaluate(() => {
  window.__tesseraEditor.edit(window.__tesseraEditor.text() + '\n');
  document.querySelector('.inspect-commit-button[data-destination="inline"]').click();
});
// The keystroke's evaluation re-draws the tree, which may re-ask and hide the panel, so the answer is read
// from the DOM whether or not it is still visible.
await page.waitForSelector('.inspect-commit-answer[data-status="rejected"]', { state: 'attached', timeout: 15000 });
const rejected = await page.locator('.inspect-commit-answer').getAttribute('data-status');
check('a stale buffer is rejected (version_mismatch)', rejected === 'rejected', await page.locator('.inspect-commit-answer').textContent());
check('a rejected patch left the text as typed', (await editorText()) === before + '\n');

// Screenshots of the inspector with an override, light and dark (developer use, with --shots).
if (shots) {
  await page.waitForTimeout(1500);
  await page.mouse.click(onButton.x, onButton.y);
  await page.waitForSelector('.inspect-heading');
  await page.fill('input[data-field="swatch:background-color"]', '#00aa00');
  await page.waitForSelector('.inspect-override[data-property="background-color"]');
  for (const theme of ['light', 'dark']) {
    await page.evaluate((t) => (document.documentElement.dataset.theme = t), theme);
    await page.locator('#inspect-panel').screenshot({ path: join(shots, `inspector-${theme}.png`) });
  }
}

check('no page errors', errors.length === 0, errors.slice(0, 3).join(' | '));
console.log(failures === 0 ? '\nall checks passed' : `\n${failures} check(s) failed`);
await browser.close();
server.close();
process.exit(failures === 0 ? 0 : 1);
