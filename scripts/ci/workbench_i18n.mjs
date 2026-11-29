// SPDX-License-Identifier: MIT
//
// The studio page end to end for the message catalog (#1202, from #1197/#1194): a project that ships
// `locales/en-US.json` and a second catalog is opened in the page and
//   * Run (the Scene view, which needs no GPU) shows the catalog's pattern text for a t("key");
//   * Run > Preview Locale lists the project's catalogs and switches the shown text, and an edit of the
//     non-default catalog in the editor is applied to the preview (it is a catalog file, not a locked one);
//   * a catalog key no source reads is a warning row on the catalog file, and clicking it opens the catalog
//     at the key;
//   * an unknown key is an error row, and clicking it jumps to the t() call in the source.
//
// Developer-run like the other browser gates (Playwright and Chromium are not repository dependencies):
//
//   node scripts/ci/workbench_i18n.mjs --site <built site dir> [--chromium path]
//
// The site is `designer/web/dist` with `tessera_diagnostics.{js,wasm}` and
// `tessera_scene_preview.{js,wasm}` copied next to it from a build of the current tree
// (the module needs the _tessera_project_set_catalog_path and _tessera_project_set_preview_catalog exports).
// Without the modules the script reports itself skipped and exits 0.

import { createServer } from 'node:http';
import { existsSync } from 'node:fs';
import { readFile } from 'node:fs/promises';
import { extname, join, normalize } from 'node:path';

import { writeZip } from '../../designer/web/studio-zip.js';

const MIME = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8', '.json': 'application/json; charset=utf-8', '.wasm': 'application/wasm', '.ttf': 'font/ttf', '.txt': 'text/plain; charset=utf-8' };
const argument = (name, fallback) => {
  const index = process.argv.indexOf(name);
  return index >= 0 && process.argv[index + 1] ? process.argv[index + 1] : fallback;
};
const site = argument('--site', 'designer/web/dist');
const executablePath = argument('--chromium', undefined);
if (!['tessera_diagnostics', 'tessera_scene_preview'].every((name) => existsSync(join(site, name + '.wasm')))) {
  console.log('skip  i18n page e2e  -- needs tessera_diagnostics and tessera_scene_preview next to the site');
  process.exit(0);
}

let chromium;
try {
  ({ chromium } = await import('playwright'));
} catch {
  console.error('playwright is not installed. This script is developer-run on purpose (no repository dependency):\n  npm install playwright && npx playwright install chromium');
  process.exit(2);
}

const server = createServer(async (request, response) => {
  let path = normalize(decodeURIComponent(new URL(request.url, 'http://127.0.0.1').pathname));
  if (path === '/' || path === '\\') path = '/index.html';
  try {
    const body = await readFile(join(site, path));
    response.writeHead(200, { 'content-type': MIME[extname(path).toLowerCase()] ?? 'application/octet-stream', 'cache-control': 'no-store' });
    response.end(body);
  } catch {
    response.writeHead(404, { 'content-type': 'text/plain' });
    response.end('not found');
  }
});
await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
const base = 'http://127.0.0.1:' + server.address().port;
const browser = await chromium.launch({ executablePath });

let failures = 0;
const check = (name, ok, detail = '') => {
  console.log((ok ? 'ok   ' : 'FAIL ') + name + (detail ? '  -- ' + detail : ''));
  if (!ok) failures += 1;
};

const encoder = new TextEncoder();
const zipOf = (files) => Buffer.from(writeZip(Object.entries(files).map(([path, text]) => ({ path, bytes: encoder.encode(text) }))));
const APP = [
  'import { useTranslation } from "react-i18next";',
  '',
  'export function App(): Node {',
  '  const { t } = useTranslation();',
  '  return (',
  '    <View>',
  '      <Text>{t("greeting", { name: "Ada" })}</Text>',
  '    </View>',
  '  );',
  '}',
  '',
].join('\n');
const PROJECT = {
  'tessera.json': '{"schemaVersion":1,"app":{"name":"i","entry":"ui/App.tsx","namespace":"i"}}',
  'ui/App.tsx': APP,
  'locales/en-US.json': '{\n  "greeting": "Hello, {name}!",\n  "orphan": "Never read"\n}\n',
  'locales/vi.json': '{\n  "greeting": "Xin chao, {name}!"\n}\n',
};

const page = await (await browser.newContext({ viewport: { width: 1440, height: 900 } })).newPage();
const errors = [];
page.on('pageerror', (error) => errors.push(String(error)));
await page.goto(base, { waitUntil: 'load' });
await page.waitForSelector('.flexlayout__layout');
await page.waitForFunction(() => window.__tesseraWorkbench?.layout && window.__tesseraProblems);

const command = (id, args) => page.evaluate(([name, given]) => window.__tesseraWorkbench.run(name, given), [id, args]);
const sceneTexts = () => page.$$eval('#scene-boxes .scene-text', (nodes) => nodes.map((node) => node.textContent));
const waitScene = async (text) => {
  try {
    await page.waitForFunction((want) => [...document.querySelectorAll('#scene-boxes .scene-text')].some((node) => node.textContent === want), text, { timeout: 15000 });
    return true;
  } catch {
    return false;
  }
};
const activeTab = () => page.evaluate(() => document.querySelector('.editor-tab-select[aria-selected="true"]')?.title ?? '');
const caret = () => page.locator('#status-caret').innerText();
const problemRows = () => page.$$eval('#problems-list [data-problem]', (nodes) => nodes.map((node) => ({
  severity: node.dataset.severity,
  code: node.querySelector('.problems-code').textContent,
  where: node.querySelector('.problems-where').textContent,
  message: node.querySelector('.problems-message').textContent,
})));
const quickOpen = async (text) => {
  await page.keyboard.press('Control+p');
  await page.waitForSelector('#palette-input');
  await page.keyboard.type(text);
  await page.keyboard.press('Enter');
  await page.waitForTimeout(400);
};
const waitCompiled = (predicate) => page.waitForFunction(predicate, null, { timeout: 20000 });

await page.locator('input[type=file]').setInputFiles({ name: 'i.zip', mimeType: 'application/zip', buffer: zipOf(PROJECT) });
await page.waitForSelector('#project-name');
await waitCompiled(() => window.__tesseraProblems.get().ran);

// --- 1. Run shows the pattern text -------------------------------------------------------------------------
await page.locator('#flexlayout-tabbutton-scene').click();
check('Run shows the default catalog pattern', await waitScene('Hello, Ada!'), (await sceneTexts()).join(' | '));

// --- 2. an unused key is a warning row on the catalog file ---------------------------------------------------
const counts = await page.evaluate(() => ({ errors: window.__tesseraProblems.get().errors, warnings: window.__tesseraProblems.get().warnings }));
check('one warning and no error for the project', counts.errors === 0 && counts.warnings === 1, JSON.stringify(counts));
await page.click('#status-diagnostics-toggle');
await page.waitForSelector('#problems-panel:visible');
await page.waitForTimeout(250);
let rows = await problemRows();
check('the warning is TESSERA_I18N_UNUSED_KEY on locales/en-US.json', rows.length === 1 && rows[0].code === 'TESSERA_I18N_UNUSED_KEY' && rows[0].severity === 'warning' && rows[0].where.startsWith('locales/en-US.json:') && rows[0].message.includes('orphan'), JSON.stringify(rows));
await page.locator('#problems-list [data-problem]').first().click();
await page.waitForTimeout(500);
check('clicking it opens the catalog and selects the key', (await activeTab()) === 'locales/en-US.json' && /Ln 3, Col 3\b/.test(await caret()), (await activeTab()) + ' ' + (await caret()));

// --- 3. Run > Preview Locale --------------------------------------------------------------------------------
const described = await page.evaluate(() => window.__tesseraWorkbench.describe('run.locale'));
check('the Preview Locale command is live and runnable with two catalogs', described?.runnable === true, JSON.stringify(described));
await page.getByRole('menuitem', { name: 'Run', exact: true }).first().click();
await page.waitForSelector('[role=menu]');
await page.getByRole('menuitem', { name: /Preview Locale/ }).first().hover();
await page.waitForTimeout(300);
const offered = await page.$$eval('[role=menu] [role^=menuitem]', (nodes) => nodes.map((node) => node.textContent.trim()));
const names = offered.map((label) => label.replace(/^[^A-Za-z]+/, ''));
check('the menu offers the default locale first, then the other catalog', names.includes('en-US') && names.includes('vi') && names.indexOf('en-US') < names.indexOf('vi'), offered.join(' | '));
await page.locator('[role^=menuitem]').filter({ hasText: /^\W*vi$/ }).first().click();
check('picking vi shows the Vietnamese pattern', await waitScene('Xin chao, Ada!'), (await sceneTexts()).join(' | '));
await command('run.locale', { locale: 'en-US' });
check('picking the default again shows the default text', await waitScene('Hello, Ada!'), (await sceneTexts()).join(' | '));
await command('run.locale', { locale: 'vi' });
await waitScene('Xin chao, Ada!');

// --- 4. a non-default catalog is a catalog: editable, and its keystrokes re-apply the preview -------------------
await quickOpen('locales/vi.json');
check('locales/vi.json opens as an editable catalog tab', (await activeTab()) === 'locales/vi.json' && (await page.locator('#editor-host .cm-content').first().textContent()).includes('Xin chao'));
await page.evaluate(() => window.__tesseraEditor.edit('{\n  "greeting": "Chao ban, {name}!"\n}\n'));
check('an edit of the picked catalog changes the shown text', await waitScene('Chao ban, Ada!'), (await sceneTexts()).join(' | '));

// --- 5. an unknown key is an error row that jumps to the t() call ---------------------------------------------
await quickOpen('ui/App.tsx');
await page.evaluate((text) => window.__tesseraEditor.edit(text), APP.replace('t("greeting", { name: "Ada" })', 't("missing")'));
await waitCompiled(() => window.__tesseraProblems.get().errors === 1);
await page.evaluate(() => document.querySelector('#flexlayout-tabbutton-problems')?.click());
await page.waitForTimeout(300);
rows = await problemRows();
const key = rows.find((row) => row.severity === 'error');
check('the unknown key is an error row naming it', key !== undefined && key.where.startsWith('ui/App.tsx:') && key.message.includes('missing'), JSON.stringify(rows));
await quickOpen('locales/vi.json');
await page.locator('#problems-list [data-problem][data-severity=error]').first().click();
await page.waitForTimeout(500);
const where = (await caret());
check('clicking it jumps to the t() call in the source', (await activeTab()) === 'ui/App.tsx' && /Ln 7, Col \d+ \(\d+ selected\)/.test(where), (await activeTab()) + ' ' + where);

check('no uncaught page error', errors.length === 0, errors.join(' | '));
await browser.close();
server.close();
console.log(failures === 0 ? '\ni18n page check: all passed' : '\ni18n page check: ' + failures + ' failed');
process.exit(failures === 0 ? 0 : 1);
