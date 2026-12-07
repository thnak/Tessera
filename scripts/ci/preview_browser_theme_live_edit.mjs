// SPDX-License-Identifier: MIT
//
// Browser acceptance for #1182: the project's theme asset is applied by the canvas module and an edit of it is
// a live apply, not a restart.
//
//   node scripts/ci/preview_browser_theme_live_edit.mjs [site-dir]
//
// What it proves, in a real browser with the page's own Open Zip route:
//
//   1. A rule that reads `var(--accent)` resolves from the theme asset `tessera.json` `assets.theme` names
//      (before #1182 the canvas module ignored the asset and the token resolved to nothing).
//   2. Typing in the asset's editor tab changes the canvas colour and keeps the app's state: it is a live apply
//      (a restart would have re-initialised the counter and reset the frame counter).
//   3. A Theme panel token edit does the same.
//   4. Half-typed asset text keeps the last good theme (the canvas does not blank), is listed as one error row
//      on the asset file in Problems, and the row is gone once the asset parses again (#1192).
//
// The colour is the resolved style (`computedStyle`), not a pixel: headless Chromium does not composite a
// presented WebGPU frame (see `studio_project.mjs`). Run by `run_webgpu_browser_gates.sh` on a host with an adapter.

import { createServer } from 'node:http';
import { readFile } from 'node:fs/promises';
import { extname, join, normalize } from 'node:path';
import { launchGpuBrowser } from './browser_gpu.mjs';
import { computedStyle, editFile, ensureProject, rgbOf, selectFile, tab, uiIdAt, ENTRY, SHEET } from './studio_project.mjs';

const site = process.argv[2] ?? 'build/pages';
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

const THEME_PATH = 'theme/app.theme.json';
const asset = (light, dark) =>
  JSON.stringify({ schemaVersion: 1, start: 'light', themes: { light: { '--accent': light }, dark: { '--accent': dark } } }, null, 2) + '\n';
const MANIFEST =
  '{\n  "schemaVersion": 2,\n  "app": { "name": "probe-project", "entry": "ui/App.tsx", "namespace": "probe_project" },\n' +
  `  "assets": { "theme": "${THEME_PATH}" }\n}\n`;
const SOURCE = `import "../styles/theme.css";

export function Screen(): Node {
  const [count, setCount] = useState<int>(0);
  return (
    <View className="page">
      <Button onClick={() => setCount(count + 1)}>Add {count}</Button>
    </View>
  );
}
`;
// The page background is the token: nothing in the sheet names a colour, so a colour on this node can only
// have come from the theme asset.
const CSS = `.page { display: flex; flex-direction: column; background-color: var(--accent); width: 320px; height: 240px; }
Button { width: 300px; height: 200px; background-color: rgb(30, 30, 40); }
`;

const stateText = async () => ((await page.locator('#stat-state').textContent().catch(() => '')) ?? '').trim();
const settle = (ms = 900) => page.waitForTimeout(ms);

await page.goto(base, { waitUntil: 'load' });
await tab(page, 'canvas');
await page.waitForTimeout(600);
check('a project with a theme asset opens', await ensureProject(page, { force: true, extraFiles: [[THEME_PATH, asset('#dc1e1e', '#1e3cdc')]] }));
await editFile(page, SHEET, CSS);
await editFile(page, ENTRY, SOURCE);
await editFile(page, 'tessera.json', MANIFEST);
await selectFile(page, ENTRY);
await page.locator('#restart-app').click();
await settle(2500);

const geometry = await page.evaluate(() => {
  const canvas = document.getElementById('canvas');
  const box = canvas.getBoundingClientRect();
  return { left: box.left + canvas.clientLeft, top: box.top + canvas.clientTop, width: canvas.clientWidth, height: canvas.clientHeight, lw: canvas.width / devicePixelRatio, lh: canvas.height / devicePixelRatio };
});
const onButton = { x: geometry.left + (100 * geometry.width) / geometry.lw, y: geometry.top + (100 * geometry.height) / geometry.lh };

// The page node is the one whose background the token feeds; the picker may find the Button first, so ask
// the engine for every sampled node and read the one that is not the Button.
async function pageColour() {
  const ids = await page.evaluate(() => {
    const canvas = globalThis.__tesseraCanvas;
    const element = document.getElementById('canvas');
    const found = [];
    for (let fy = 1; fy <= 12; fy += 1) {
      for (let fx = 1; fx <= 12; fx += 1) {
        const picked = canvas.pickAt(Math.round((element.clientWidth * fx) / 13), Math.round((element.clientHeight * fy) / 13));
        if (picked?.found && picked.automationId && picked.automationId !== '0') found.push(picked.automationId);
      }
    }
    return found;
  });
  for (const node of [...new Set(ids)]) {
    const value = rgbOf(await computedStyle(page, node, 'background-color'));
    if (value !== null && !(value.r === 30 && value.g === 30 && value.b === 40)) return value;
  }
  return null;
}
const describe = (c) => (c === null ? 'none' : `rgb(${c.r}, ${c.g}, ${c.b})`);
const isRed = (c) => c !== null && c.r > c.b + 100;
const isBlue = (c) => c !== null && c.b > c.r + 100;

const first = await pageColour();
check('the token resolves from the theme asset (red, light theme)', isRed(first), describe(first));
check('the uiId picker still works', (await uiIdAt(page)) !== null);

await page.mouse.click(onButton.x, onButton.y);
await settle(500);
const stateBefore = await stateText();
check('the app has state before the theme edit', /count=[1-9]/.test(stateBefore), stateBefore);

// 2. Typing in the asset's own editor tab.
await selectFile(page, THEME_PATH);
await page.evaluate((next) => window.__tesseraEditor.edit(next), asset('#1e3cdc', '#dc1e1e'));
await settle();
const edited = await pageColour();
check('an edit of the theme asset repaints the canvas (blue)', isBlue(edited), `${describe(first)} -> ${describe(edited)}`);
const stateAfter = await stateText();
check('and it was a live apply: the count survived (a restart would re-initialise it)', stateAfter === stateBefore, `${stateBefore} -> ${stateAfter}`);

// 4. Half-typed text keeps the last good theme.
await page.evaluate(() => window.__tesseraEditor.edit('{"schemaVersion": 1, "themes": {"light": {"--acc'));
await settle();
check('half-typed asset text keeps the last good theme', isBlue(await pageColour()), describe(await pageColour()));
const refusedRows = await page.evaluate((path) => window.__tesseraProblems.get().problems.filter((row) => row.code === 'TESSERA_THEME_REFUSED' && row.file === path).length, THEME_PATH);
check('the refusal is a Problems row on the asset file (#1192)', refusedRows === 1, String(refusedRows));
await page.evaluate((next) => window.__tesseraEditor.edit(next), asset('#dc1e1e', '#1e3cdc'));
await settle();
check('the repaired asset applies again (red)', isRed(await pageColour()), describe(await pageColour()));
const clearedRows = await page.evaluate(() => window.__tesseraProblems.get().problems.filter((row) => row.code === 'TESSERA_THEME_REFUSED').length);
check('and the Problems row is cleared once it parses (#1192)', clearedRows === 0, String(clearedRows));

// 3. The Theme panel.
await page.evaluate(() => window.__tesseraWorkbench.run('view.theme'));
await page.waitForSelector('#theme-panel .theme-table', { timeout: 5000 }).catch(() => null);
const field = page.getByLabel('--accent in light');
if ((await field.count()) > 0) {
  await field.fill('#1e3cdc');
  await field.press('Enter');
  await settle(1200);
  await tab(page, 'canvas').catch(() => null);
  await settle(1200);
  const panelColour = await pageColour();
  check('a Theme panel token edit repaints the canvas without a restart', isBlue(panelColour), describe(panelColour));
  check('and the count survived the panel edit', (await stateText()) === stateBefore, await stateText());
} else {
  check('the Theme panel lists the asset', false, 'no "--accent in light" field');
}

check('no page errors', errors.length === 0, errors.slice(0, 3).join(' | ') || 'none');
console.log(`\n${failures === 0 ? 'theme live edit: all checks passed' : `theme live edit: ${failures} failed`}`);
await browser.close();
server.close();
process.exit(failures === 0 ? 0 : 1);
