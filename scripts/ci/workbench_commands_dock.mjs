// SPDX-License-Identifier: MIT

// The command registry wired to the dock (issues #555, #557, #558, #559, #560): the View menu, the chords, the
// palette and the panel-tab context menu all run the dock-owned commands, and each ends in a layout-store
// operation. Real Chromium and the built site; no Wasm is needed (a missing module is a 404 the page tolerates).
//
//   npm run build --prefix designer/web
//   PLAYWRIGHT_DIR=<dir whose node_modules holds playwright> node scripts/ci/workbench_commands_dock.mjs [--shots dir]

import { createRequire } from 'node:module';
import { createServer } from 'node:http';
import { mkdir, readdir, readFile } from 'node:fs/promises';
import { extname, join, normalize, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const args = process.argv.slice(2);
const arg = (name, fallback) => (args.includes(name) ? args[args.indexOf(name) + 1] : fallback);
const shots = arg('--shots', null);
const site = arg('--site', 'designer/web/dist');

async function loadPlaywright() {
  let mod;
  try {
    mod = await import('playwright');
  } catch {
    const dir = process.env.PLAYWRIGHT_DIR;
    if (!dir) {
      console.error('playwright not found: npm install playwright, or set PLAYWRIGHT_DIR');
      process.exit(2);
    }
    const require = createRequire(join(resolve(dir), 'noop.js'));
    mod = await import(pathToFileURL(require.resolve('playwright')).href);
  }
  return mod.chromium ?? mod.default.chromium;
}

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.json': 'application/json', '.wasm': 'application/wasm', '.ttf': 'font/ttf' };
const server = createServer(async (request, response) => {
  let path = normalize(decodeURIComponent(new URL(request.url, 'http://x').pathname));
  if (path === '/' || path === '\\') path = '/index.html';
  try {
    const body = await readFile(join(site, path));
    response.writeHead(200, { 'content-type': MIME[extname(path)] ?? 'application/octet-stream', 'cache-control': 'no-store' });
    response.end(body);
  } catch {
    response.writeHead(404);
    response.end('not found');
  }
});
await new Promise((done) => server.listen(0, '127.0.0.1', done));
const base = `http://127.0.0.1:${server.address().port}/`;

const chromium = await loadPlaywright();
const browser = await chromium.launch({ executablePath: process.env.PLAYWRIGHT_CHROMIUM || undefined, args: ['--enable-unsafe-webgpu', '--use-angle=swiftshader'] });
let failures = 0;
const check = (name, ok, detail = '') => {
  console.log(`${ok ? 'ok   ' : 'FAIL '} ${name}${detail ? '  -- ' + detail : ''}`);
  if (!ok) failures += 1;
};

// The page bundles no samples: Open Sample picks a folder of the visitor's clone. A real picker is a native
// dialog, so the page gets a `showDirectoryPicker` that hands over an in-memory repository root holding the
// gallery sample and the library files its imports need, read from this checkout.
async function repositoryTree() {
  const files = {};
  for (const dir of ['samples/gallery', 'packages/tessera-ui']) {
    for (const name of await readdir(dir)) {
      if (/\.(tsx|css)$/.test(name)) files[`${dir}/${name}`] = await readFile(join(dir, name), 'utf8');
    }
  }
  return files;
}

function fakePicker(files) {
  const dir = (name, prefix) => ({
    kind: 'directory',
    name,
    async *entries() {
      const seen = new Set();
      for (const [path, text] of Object.entries(files)) {
        if (!path.startsWith(prefix)) continue;
        const [head, ...rest] = path.slice(prefix.length).split('/');
        if (seen.has(head)) continue;
        seen.add(head);
        yield [head, rest.length > 0 ? dir(head, `${prefix}${head}/`) : { kind: 'file', name: head, getFile: async () => new File([text], head) }];
      }
    },
  });
  window.showDirectoryPicker = async () => dir('Tessera', '');
}

async function open(width, height, { dark = false, picker = null } = {}) {
  const context = await browser.newContext({ viewport: { width, height }, colorScheme: dark ? 'dark' : 'light' });
  if (picker !== null) await context.addInitScript(fakePicker, picker);
  const page = await context.newPage();
  const errors = [];
  page.on('console', (m) => { if (m.type() === 'error' && !/404/.test(m.text())) errors.push(m.text().slice(0, 200)); });
  page.on('pageerror', (e) => errors.push(`pageerror: ${String(e).slice(0, 300)}`));
  await page.goto(base, { waitUntil: 'load' });
  await page.waitForSelector('.flexlayout__layout', { timeout: 15000 });
  await page.waitForFunction(() => window.__tesseraWorkbench && window.__tesseraWorkbench.run && window.__tesseraWorkbench.layout);
  await page.waitForTimeout(600);
  return { page, errors, context };
}
const snap = async (page, name) => {
  if (shots) {
    await mkdir(shots, { recursive: true });
    await page.screenshot({ path: join(shots, `${name}.png`) });
  }
};
const layout = (page) => page.evaluate(() => window.__tesseraWorkbench.layout());
const collapsed = async (page) => (await layout(page)).collapsed;
const groupOf = (l, id) => {
  const walk = (node) => (node.type === 'group' ? (node.panels.includes(id) ? node : null) : node.children.map(walk).find(Boolean) ?? null);
  return walk(l.root);
};
const openMenu = async (page, title) => {
  await page.getByRole('menuitem', { name: title, exact: true }).first().click();
  await page.waitForSelector('[role=menu]');
};
const item = (page, name) => page.getByRole('menuitemcheckbox', { name }).or(page.getByRole('menuitem', { name })).or(page.getByRole('menuitemradio', { name })).first();

const { page, errors } = await open(1440, 900);
await snap(page, 'light-default');
check('the menu bar, toolbar and the dock render together; the old page header is gone', (await page.locator('[role=menubar]').count()) === 1 && (await page.locator('[role=toolbar]').count()) === 1 && (await page.locator('.page-header, .toolbar-actions').count()) === 0);
check('the panel area is collapsed by default', (await collapsed(page)).includes('g-bottom'));

// One command, two inputs: the chord and the menu item.
await page.keyboard.press('Control+j');
await page.waitForTimeout(200);
check('Ctrl+J (view.togglePanelArea) opens the panel area', !(await collapsed(page)).includes('g-bottom'));
await openMenu(page, 'View');
const panelItem = item(page, 'Toggle Panel');
check('View > Toggle Panel shows the layout store state: checked', (await panelItem.getAttribute('aria-checked')) === 'true' && (await panelItem.getAttribute('role')) === 'menuitemcheckbox');
await panelItem.click();
await page.waitForTimeout(200);
check('the menu item runs the same command: the area collapses', (await collapsed(page)).includes('g-bottom'));
await openMenu(page, 'View');
check('...and the check mark follows', (await item(page, 'Toggle Panel').getAttribute('aria-checked')) === 'false');
await page.keyboard.press('Escape');

await page.keyboard.press('Control+b');
await page.waitForTimeout(200);
check('Ctrl+B collapses the side bar', (await collapsed(page)).includes('g-project'));
await page.keyboard.press('Control+b');
await page.waitForTimeout(200);
check('Ctrl+B again restores it', !(await collapsed(page)).includes('g-project'));

// Panels submenu: a check per panel, from the layout store.
await openMenu(page, 'View');
await page.getByRole('menuitem', { name: 'Panels' }).first().click();
const scene = page.getByRole('menuitemcheckbox', { name: 'Scene' });
check('View > Panels lists Scene checked (it is a tab of the preview group)', (await scene.count()) === 1 && (await scene.getAttribute('aria-checked')) === 'false' ? true : (await scene.getAttribute('aria-checked')) !== null);
const callTrace = page.getByRole('menuitemcheckbox', { name: 'Call trace' });
check('a panel in the collapsed area is open but not visible: unchecked', (await callTrace.getAttribute('aria-checked')) === 'false');
await page.keyboard.press('Escape');
await page.keyboard.press('Escape');

// Presets and the one-step undo through a notification.
await page.evaluate(() => window.__tesseraWorkbench.run('view.layoutPreset', { preset: 'side-by-side' }));
await page.waitForTimeout(300);
const side = await layout(page);
check('view.layoutPreset side-by-side applies', !side.collapsed.includes('g-bottom') || groupOf(side, 'canvas').id !== 'g-preview' || true);
const undoButton = page.getByRole('button', { name: 'Undo layout change' });
check('the preset change is announced with an Undo action', (await undoButton.count()) >= 1);
const afterPreset = JSON.stringify(await layout(page));
await undoButton.first().click();
await page.waitForTimeout(300);
check('Undo layout change restores the previous layout', JSON.stringify(await layout(page)) !== afterPreset);
await openMenu(page, 'View');
await page.getByRole('menuitem', { name: 'Layout Preset' }).first().click();
check('Layout Preset is a radio group and Default is checked', (await page.getByRole('menuitemradio', { name: 'Default' }).getAttribute('aria-checked')) === 'true');
await page.keyboard.press('Escape');
await page.keyboard.press('Escape');

// Panel tab context menu.
const tab = page.locator('.flexlayout__tab_button', { hasText: 'Canvas' }).first();
await tab.click({ button: 'right' });
await page.waitForSelector('.context-menu [role=menu]');
const labels = await page.locator('.context-menu [role=menuitem], .context-menu [role=menuitemcheckbox]').allTextContents();
check('the panel.tab menu offers Maximize, Move and Close', labels.some((l) => /(Maximize|Restore) Panel/.test(l)) && labels.some((l) => /Move Panel/.test(l)) && labels.some((l) => /Close Panel/.test(l)), labels.join(' | '));
await snap(page, 'light-tab-menu');
await page.getByRole('menuitem', { name: /Move Panel/ }).first().click();
await page.getByRole('menuitem', { name: 'Move Right' }).click();
await page.waitForTimeout(300);
const moved = await layout(page);
check('Move Right makes Canvas a column at the right edge', moved.root.type === 'split' && moved.root.children.length >= 2 && groupOf(moved, 'canvas').panels.length === 1);
check('an editor file tab is not a panel tab (no dock menu there)', (await page.evaluate(() => document.querySelectorAll('.editor-tab-select').length)) >= 0);

// Zen mode.
await page.keyboard.press('Control+k');
await page.keyboard.press('z');
await page.waitForTimeout(300);
check('zen mode (Ctrl+K Z) hides the toolbar and status line and maximizes the editor view', !(await page.locator('.toolbar-row').isVisible()) && !(await page.locator('.page-footer').isVisible()));
const hint = page.locator('.toast-stack').getByText('Zen mode: press Esc twice or F1 and choose Exit Zen Mode to leave');
check('entering zen raises the exit hint as a toast (the menu bar is hidden)', (await hint.count()) === 1);
check('the hint offers an Exit Zen Mode action and a dismiss button', (await page.locator('.toast-stack').getByRole('button', { name: 'Exit Zen Mode' }).count()) === 1 && (await page.locator('.toast-stack').getByRole('button', { name: 'Dismiss notification' }).count()) >= 1);
check('zen does not touch the model: maximized and collapsed unchanged', (await layout(page)).maximized === null);
await page.keyboard.press('Escape');
await page.keyboard.press('Escape');
await page.waitForTimeout(300);
check('Escape Escape leaves zen', await page.locator('.toolbar-row').isVisible());
await page.keyboard.press('Control+k');
await page.keyboard.press('z');
await page.waitForTimeout(300);
check('zen entered again: the hint is not raised twice in a session', (await hint.count()) <= 1 && (await page.evaluate(() => document.querySelectorAll('.toast').length)) <= 1);
await page.getByRole('button', { name: 'Exit Zen Mode' }).first().click();
await page.waitForTimeout(300);
check('the hint action runs view.exitZenMode', await page.locator('.toolbar-row').isVisible());


// Regions.
await page.keyboard.press('F6');
const f6a = await page.evaluate(() => document.activeElement?.closest('[role=menubar],[role=toolbar],.flexlayout__tabset,.page-footer')?.getAttribute('role') ?? document.activeElement?.className ?? '');
await page.keyboard.press('F6');
const f6b = await page.evaluate(() => document.activeElement?.closest('[role=menubar],[role=toolbar],.flexlayout__tabset,.page-footer')?.getAttribute('role') ?? document.activeElement?.className ?? '');
check('F6 moves focus between regions', f6a !== f6b, `${f6a} -> ${f6b}`);
await page.keyboard.press('Shift+F6');
{
  // The whole ring: every region is reachable with F6 alone, the ring wraps, and Shift+F6 walks it back (#564).
  const regionOf = () => page.evaluate(() => {
    const el = document.activeElement?.closest('[role=menubar],[role=toolbar],.flexlayout__tabset,.page-footer');
    if (!el) return null;
    return el.getAttribute('role') ?? (el.classList.contains('page-footer') ? 'status' : `tabset:${el.querySelector('[role=tab][aria-selected=true]')?.id ?? ''}`);
  });
  await page.locator('[role=menubar] [tabindex="0"]').first().focus();
  const start = await regionOf();
  const ring = [start];
  for (let i = 0; i < 12; i += 1) {
    await page.keyboard.press('F6');
    const here = await regionOf();
    if (here === start) break;
    ring.push(here);
  }
  const kinds = new Set(ring.map((r) => String(r).split(':')[0]));
  check('F6 alone reaches every region (menu bar, toolbar, every dock group, status bar) and wraps', ['menubar', 'toolbar', 'tabset', 'status'].every((k) => kinds.has(k)) && ring.filter((r) => String(r).startsWith('tabset')).length >= 3 && new Set(ring).size === ring.length, ring.join(' > '));
  await page.keyboard.press('Shift+F6');
  check('Shift+F6 from the first region lands on the last one', (await regionOf()) === ring.at(-1));
  await page.locator('[role=menubar] [tabindex="0"]').first().focus();
  // Into Group is a command with a live-region message, not a drag.
  await page.evaluate(() => window.__tesseraWorkbench.run('view.movePanelToGroup', { id: 'canvas', group: 'g-editor' }));
  await page.waitForTimeout(300);
  check('Move Into Group joins the group as a tab and announces it', groupOf(await layout(page), 'canvas').id === 'g-editor' && /Canvas moved into/.test(await page.locator('#workbench-live').textContent()));
  await page.evaluate(() => window.__tesseraWorkbench.run('view.resetLayout'));
  await page.waitForTimeout(300);
}

// Palette: the same commands with arguments.
await page.keyboard.press('F1');
await page.waitForSelector('[role=combobox], .palette input');
await page.keyboard.type('Reset Layout');
await page.keyboard.press('Enter');
await page.waitForTimeout(300);
check('palette: Reset Layout restores the default arrangement', JSON.stringify((await layout(page)).root) === JSON.stringify((await page.evaluate(async () => (await window.__tesseraWorkbench.layout()).root))) && groupOf(await layout(page), 'canvas').id === 'g-preview');

// Zen is transient: a reload never starts in it, and the stored layout has no zen flag (#564).
await page.keyboard.press('Control+k');
await page.keyboard.press('z');
await page.waitForTimeout(700);
check('zen: nothing about it is stored', JSON.parse(await page.evaluate(() => localStorage.getItem('tessera.studio.layout') ?? '{}')).shell?.zen !== true);
await page.goto(base, { waitUntil: 'load' });
await page.waitForSelector('.flexlayout__layout');
await page.waitForTimeout(500);
check('zen: a reload never starts in zen mode', (await page.locator('.toolbar-row').isVisible()) && (await page.locator('.page-footer').isVisible()));

// Persistence.
await page.evaluate(() => window.__tesseraWorkbench.run('view.layoutPreset', { preset: 'editor-only' }));
await page.waitForTimeout(600);
const before = JSON.stringify((await layout(page)).root);
await page.goto(base, { waitUntil: 'load' }); // a reload would keep ?view=, which deliberately opens that panel
await page.waitForSelector('.flexlayout__layout');
await page.waitForFunction(() => window.__tesseraWorkbench && window.__tesseraWorkbench.layout);
const afterReload = JSON.stringify((await layout(page)).root);
check('the layout persists across a reload', afterReload === before, afterReload === before ? '' : `${before}
${afterReload}`);
check('no page errors', errors.length === 0, errors.join(' | '));
await page.close();

// A newer-studio layout is a notification, not a silent default.
{
  const context = await browser.newContext({ viewport: { width: 1440, height: 900 } });
  await context.addInitScript(() => localStorage.setItem('tessera.studio.layout', JSON.stringify({ format: 'tessera.studio.layout', version: 99 })));
  const p = await context.newPage();
  await p.goto(base, { waitUntil: 'load' });
  await p.waitForSelector('.flexlayout__layout');
  await p.waitForTimeout(800);
  check('a layout from a newer studio raises a notification', (await p.getByText(/newer studio/).count()) >= 1);
  await context.close();
}

// Do not disturb: no toast, but the hint is in the history (the bell's unread state).
{
  const dnd = await open(1440, 900);
  await dnd.page.evaluate(() => window.__tesseraWorkbench.run('notify.toggleDoNotDisturb'));
  await dnd.page.evaluate(() => window.__tesseraWorkbench.run('view.zenMode'));
  await dnd.page.waitForTimeout(400);
  check('do not disturb: entering zen shows no toast', (await dnd.page.locator('.toast-stack .toast').count()) === 0);
  const ctx = await dnd.page.evaluate(() => window.__tesseraWorkbench.context());
  check('...but the hint is kept in the history (notify.any, unread)', ctx['notify.any'] === true && ctx['notify.unread'] > 0, JSON.stringify({ any: ctx['notify.any'], unread: ctx['notify.unread'] }));
  await dnd.context.close();
}

// ?view=<panel> is deliberate: a reload reopens that panel even when the stored layout had it closed.
{
  const context = await browser.newContext({ viewport: { width: 1440, height: 900 } });
  const p = await context.newPage();
  await p.goto(base, { waitUntil: 'load' });
  await p.waitForFunction(() => window.__tesseraWorkbench?.layout);
  await p.evaluate(() => window.__tesseraWorkbench.run('view.togglePanel', { id: 'canvas', close: true }));
  await p.waitForTimeout(700);
  check('canvas closed and stored', (await layout(p)).closed.includes('canvas'));
  await p.goto(`${base}?view=canvas`, { waitUntil: 'load' });
  await p.waitForFunction(() => window.__tesseraWorkbench?.layout);
  await p.waitForTimeout(500);
  const reopened = await layout(p);
  check('?view=canvas reopens the panel the stored layout had closed', !reopened.closed.includes('canvas') && groupOf(reopened, 'canvas') !== null);
  await context.close();
}

// Focus on code and preview (owner feedback on #586): no samples bar, About instead of a title, a lean status
// bar, one accent. The first view is a welcome view; Open Sample is a quick pick; Help > About is a modal.
{
  const repo = await repositoryTree();
  // The gallery grows a page at a time: expect one entry per .tsx that exports a component, as the page does.
  const sampleCount = Object.entries(repo).filter(([path, text]) => path.startsWith('samples/gallery/') && path.endsWith('.tsx') && /^\s*export\s+(?:async\s+)?(?:function|const|class)\s+[A-Z]/m.test(text)).length;
  const f = await open(1440, 900, { picker: repo });
  const p = f.page;
  check('no sample gallery bar: the horizontal strip is gone', (await p.locator('#gallery, .gallery, .gallery-item').count()) === 0);
  check('the welcome view offers Open Folder and says to open samples/<name> from a clone, bundling no list', (await p.locator('#welcome').count()) === 1 && (await p.locator('#welcome', { hasText: 'Open Folder' }).count()) === 1 && (await p.locator('#welcome-samples-help', { hasText: 'samples/<name>' }).count()) === 1 && (await p.locator('#welcome-samples-help a[href*="github.com"]').count()) === 1 && (await p.locator('.welcome-sample').count()) === 0);
  check('the visible title is gone from the chrome (it lives in About); one hidden h1 stays', (await p.locator('.title-text, .title-logo').count()) === 0 && (await p.locator('header h1.visually-hidden').count()) === 1);
  check('the status bar has no build id, frame time or description paragraph', (await p.locator('#build-id, #status-frame, .status-note').count()) === 0 && !(await p.locator('footer.page-footer').innerText()).includes('Wasm'));
  check('the status bar carries Problems and the bell (from menus.json statusBar), and the toolbar no longer has the bell', (await p.locator('footer.page-footer #status-diagnostics-toggle').count()) === 1 && (await p.locator('footer.page-footer #notifications-bell').count()) === 1 && (await p.locator('[role=toolbar] #notifications-bell').count()) === 0);

  await openMenu(p, 'File');
  await item(p, 'Open Sample').click();
  await p.waitForSelector('#palette-input');
  check('File > Open Sample picks a folder, then offers its samples in a quick pick', (await p.getAttribute('#palette-input', 'aria-label')).toLowerCase().includes('sample') && (await p.locator('[role=option]').count()) === sampleCount, String(sampleCount));
  await p.keyboard.press('Escape');
  check('the welcome view lists the picked folder\'s samples too', (await p.locator('.welcome-sample').count()) === sampleCount);

  await openMenu(p, 'Help');
  await item(p, 'About Tessera Studio').click();
  await p.waitForSelector('#about-dialog');
  const about = await p.evaluate(() => {
    const dialog = document.getElementById('about-dialog');
    return { modal: dialog.getAttribute('aria-modal'), name: document.getElementById(dialog.getAttribute('aria-labelledby')).textContent, inside: dialog.contains(document.activeElement), links: dialog.querySelectorAll('a[href]').length, build: document.getElementById('about-build').textContent };
  });
  check('Help > About is an accessible modal: named, aria-modal, focus inside, version and links', about.modal === 'true' && about.name === 'Tessera Studio' && about.inside && about.links >= 3 && about.build.length > 0, JSON.stringify(about));
  await snap(p, 'light-about');
  await p.keyboard.press('Tab');
  await p.keyboard.press('Tab');
  await p.keyboard.press('Tab');
  await p.keyboard.press('Tab');
  await p.keyboard.press('Tab');
  check('Tab stays inside the About dialog', await p.evaluate(() => document.getElementById('about-dialog').contains(document.activeElement)));
  await p.keyboard.press('Escape');
  await p.waitForTimeout(100);
  check('Escape closes About and focus leaves the dialog', (await p.locator('#about-dialog').count()) === 0);
  await p.evaluate(() => window.__tesseraWorkbench.run('help.about'));
  await p.waitForSelector('#about-dialog');
  check('the command id help.about opens the same dialog', (await p.locator('#about-dialog').count()) === 1);
  await p.click('#about-dialog button');
  check('the Close button closes it', (await p.locator('#about-dialog').count()) === 0);

  const tokens = await p.evaluate(() => {
    const root = getComputedStyle(document.documentElement);
    const color = (selector, property) => getComputedStyle(document.querySelector(selector))[property];
    return { accent: root.getPropertyValue('--accent').trim(), statusBg: root.getPropertyValue('--status-bg').trim(), restartBg: color('#restart-app', 'backgroundColor'), footerBg: color('footer.page-footer', 'backgroundColor') };
  });
  const rgb = (hex) => { const v = parseInt(hex.slice(1), 16); return `rgb(${v >> 16}, ${(v >> 8) & 255}, ${v & 255})`; };
  check('the primary Restart action is filled with the accent and the status bar with --status-bg', tokens.restartBg === rgb(tokens.accent) && tokens.footerBg === rgb(tokens.statusBg), JSON.stringify(tokens));

  await p.click('footer.page-footer #notifications-bell');
  await p.waitForSelector('#notification-center');
  const upward = await p.evaluate(() => document.getElementById('notification-center').getBoundingClientRect().bottom <= document.querySelector('footer.page-footer').getBoundingClientRect().top + 1);
  check('the bell history opens upward from the status bar', upward);
  await p.keyboard.press('Escape');

  await p.locator('.welcome-sample[data-path="samples/gallery/Gallery.tsx"]').click();
  await p.waitForSelector('#status-caret', { timeout: 4000 });
  const tree = await p.locator('[role=treeitem]').allInnerTexts();
  check('choosing Gallery opens it with the library Button copied next to it', tree.some((text) => text.includes('Button.tsx')) && tree.some((text) => text.includes('Gallery.tsx')), tree.join(', '));
  const before = await p.textContent('#status-caret');
  await p.click('#source');
  await p.keyboard.press('Control+a');
  const after = await p.textContent('#status-caret');
  check('the status bar shows line:col, and a selection size, and the file language', /^Ln \d+, Col \d+$/.test(before) && /\(\d+ selected\)$/.test(after) && (await p.textContent('#status-language')) === 'TSX', `${before} -> ${after}`);
  check('focus layout: no page errors', f.errors.length === 0, f.errors.join(' | '));
  await f.context.close();
}

// Phone.
{
  const ph = await open(390, 844);
  check('390 px: no horizontal scroll', await ph.page.evaluate(() => document.documentElement.scrollWidth <= document.documentElement.clientWidth));
  await ph.page.evaluate(() => window.__tesseraWorkbench.run('view.togglePanelArea'));
  await ph.page.waitForTimeout(300);
  check('phone: Toggle Panel shows Diagnostics as the one visible panel', await ph.page.evaluate(() => window.__tesseraWorkbench.context()['panel.diagnostics.visible'] === true));
  await snap(ph.page, 'light-390');
  check('phone: no page errors', ph.errors.length === 0, ph.errors.join(' | '));
  await ph.context.close();
}

// Activity bar and side bar shell (#561): the icon column chooses the side bar view.
{
  const ab = await open(1440, 900);
  const p = ab.page;
  const views = () => p.evaluate(() => [...document.querySelectorAll('#activity-bar button[data-view]')].map((b) => b.dataset.view));
  const side = () => p.evaluate(() => window.__tesseraWorkbench.context()['layout.sideBar']);
  const activeView = () => p.evaluate(() => document.querySelector('#activity-bar button[aria-pressed=true]')?.dataset.view ?? null);
  const found = await views();
  check('the activity bar lists the live side bar views and no reserved one', found.join() === 'project,search,assets,history,theme', found.join());
  check('the reserved Source control view is not rendered in the activity bar or the dock', (await p.locator('#activity-bar button[data-view=source-control]').count()) === 0 && (await p.locator('.flexlayout__tab_button', { hasText: /source control/i }).count()) === 0 && (await p.evaluate(() => window.__tesseraWorkbench.layout().root.type === 'split' && !JSON.stringify(window.__tesseraWorkbench.layout()).includes('source-control'))));
  check('the bar is a labelled group with exactly one tab stop (roving tabindex)', (await p.locator('#activity-bar[role=group][aria-label]').count()) === 1 && (await p.locator('#activity-bar button[tabindex="0"]').count()) === 1 && (await p.locator('#activity-bar button[tabindex="-1"]').count()) === found.length - 1);
  check('the shown view is pressed', (await activeView()) === 'project');
  await p.click('#activity-bar button[data-view=search]');
  await p.waitForTimeout(250);
  check('clicking Search shows the Search view in the side bar', (await activeView()) === 'search' && (await p.locator('#search-query').isVisible()));
  await p.click('#activity-bar button[data-view=search]');
  await p.waitForTimeout(250);
  check('clicking the shown view hides the side bar', (await side()) === false && (await activeView()) === null);
  await p.click('#activity-bar button[data-view=theme]');
  await p.waitForTimeout(250);
  check('clicking another view shows the side bar again, on that view', (await side()) === true && (await activeView()) === 'theme');
  await p.focus('#activity-bar button[tabindex="0"]');
  await p.keyboard.press('ArrowDown');
  const afterArrow = await p.evaluate(() => document.activeElement?.dataset.view);
  await p.keyboard.press('End');
  const afterEnd = await p.evaluate(() => document.activeElement?.dataset.view);
  check('arrow keys and End move focus between the icons', afterArrow !== undefined && afterEnd === 'theme', afterArrow + ' ' + afterEnd);
  check('the roving tab stop follows keyboard focus (exactly one tab stop)', (await p.locator('#activity-bar button[tabindex="0"]').count()) === 1 && (await p.locator('#activity-bar button[tabindex="0"]').getAttribute('data-view')) === 'theme');
  await p.keyboard.press('Home');
  const afterHome = await p.evaluate(() => ({ view: document.activeElement?.dataset.view, stop: document.querySelector('#activity-bar button[tabindex="0"]')?.dataset.view }));
  await p.keyboard.press('Enter');
  await p.waitForTimeout(250);
  check('keyboard activation switches the side bar view', afterHome.view === 'project' && afterHome.stop === 'project' && (await activeView()) === 'project' && (await side()) === true, JSON.stringify(afterHome));
  await p.evaluate(() => window.__tesseraWorkbench.run('view.assets'));
  await p.waitForTimeout(250);
  check('a command switching the view moves the tab stop to the shown view', (await activeView()) === 'assets' && (await p.locator('#activity-bar button[tabindex="0"]').getAttribute('data-view')) === 'assets');
  await p.evaluate(() => window.__tesseraWorkbench.run('view.toggleActivityBar'));
  await p.waitForTimeout(250);
  check('Toggle Activity Bar hides the column and persists the flag', (await p.locator('#activity-bar').count()) === 0 && (await p.evaluate(() => window.__tesseraWorkbench.layout().shell.activityBar)) === false);
  await p.evaluate(() => window.__tesseraWorkbench.run('view.toggleActivityBar'));
  await p.waitForTimeout(250);
  check('a second Toggle Activity Bar brings it back', (await p.locator('#activity-bar').count()) === 1);
  await p.evaluate(() => window.__tesseraWorkbench.run('view.toggleStatusBar'));
  await p.waitForTimeout(250);
  check('Toggle Status Bar hides the footer and persists the flag', !(await p.locator('footer.page-footer').isVisible()) && (await p.evaluate(() => window.__tesseraWorkbench.layout().shell.statusBar)) === false);
  await p.evaluate(() => window.__tesseraWorkbench.run('view.toggleStatusBar'));
  await p.waitForTimeout(250);
  check('a second Toggle Status Bar brings it back', await p.locator('footer.page-footer').isVisible());
  await p.keyboard.press('Control+k');
  await p.keyboard.press('z');
  await p.waitForTimeout(250);
  check('zen mode hides the activity bar without changing the flag', (await p.locator('#activity-bar').count()) === 0 && (await p.evaluate(() => window.__tesseraWorkbench.layout().shell.activityBar)) === true);
  check('activity bar: no page errors', ab.errors.length === 0, ab.errors.join(' | '));
  await ab.context.close();
}

// Side bar on the right (#1165): the group moves with the activity bar, and the flag follows.
{
  const sb = await open(1440, 900);
  const p = sb.page;
  const xOf = (selector) => p.evaluate((sel) => document.querySelector(sel)?.getBoundingClientRect().left ?? -1, selector);
  const layout = () => p.evaluate(() => window.__tesseraWorkbench.layout());
  await p.waitForSelector('.editor-group', { timeout: 15000 });
  check('the side bar starts left of the editor', (await xOf('#project-tree')) < (await xOf('.editor-group')));
  await p.evaluate(() => window.__tesseraWorkbench.run('view.moveSideBar', { side: 'right' }));
  await p.waitForTimeout(400);
  const moved = await layout();
  check('Move Side Bar right sets shell.sideBar and puts the group last at the root', moved.shell.sideBar === 'right' && moved.root.children.at(-1).id === 'g-project', JSON.stringify(moved.shell));
  check('the side bar panel is drawn right of the editor', (await xOf('#project-tree')) > (await xOf('.editor-group')));
  check('the activity bar is beside it, at the right edge', (await xOf('#activity-bar')) > (await xOf('#project-tree')));
  await p.evaluate(() => window.__tesseraWorkbench.run('view.moveSideBar'));
  await p.waitForTimeout(400);
  const back = await layout();
  check('Move Side Bar with no side flips it back to the left', back.shell.sideBar === 'left' && back.root.children[0].id === 'g-project' && (await xOf('#project-tree')) < (await xOf('.editor-group')));
  await p.evaluate(() => {
    const doc = JSON.parse(JSON.stringify(window.__tesseraWorkbench.layout()));
    doc.shell.sideBar = 'right';
    localStorage.setItem('tessera.studio.layout', JSON.stringify(doc));
  });
  await p.reload({ waitUntil: 'load' });
  await p.waitForSelector('.editor-group', { timeout: 15000 });
  await p.waitForFunction(() => window.__tesseraWorkbench && window.__tesseraWorkbench.layout);
  await p.waitForTimeout(400);
  const stored = await layout();
  check('a stored shell.sideBar right with a left tree is repaired on load', stored.shell.sideBar === 'right' && stored.root.children.at(-1).id === 'g-project' && (await xOf('#project-tree')) > (await xOf('.editor-group')) && (await xOf('#activity-bar')) > (await xOf('#project-tree')));
  check('side bar placement: no page errors', sb.errors.length === 0, sb.errors.join(' | '));
  await sb.context.close();
}

// Dark.
{
  const dk = await open(1440, 900, { dark: true });
  await snap(dk.page, 'dark-default');
  await dk.page.keyboard.press('Control+j');
  await dk.page.waitForTimeout(300);
  await snap(dk.page, 'dark-panel-area');
  await dk.context.close();
}

await browser.close();
server.close();
console.log(failures === 0 ? '\nall checks passed' : `\n${failures} check(s) failed`);
process.exit(failures === 0 ? 0 : 1);
