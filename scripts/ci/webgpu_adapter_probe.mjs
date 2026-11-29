#!/usr/bin/env node
// SPDX-License-Identifier: MIT
//
// Prints the WebGPU adapter a headless Chromium gets on this host, and exits 1 when there is none. The first
// thing to run on a box before trusting a browser gate's skip (#1020, #1080).
//
//   node scripts/ci/webgpu_adapter_probe.mjs
//
// **Serve it, do not open about:blank.** `navigator.gpu` exists only in a secure context, and `about:blank`
// (and a `data:` URL) is not one: the same Chromium that reports an adapter for `http://127.0.0.1` reports
// `navigator.gpu === undefined` there, which reads as "no adapter on this box" and was the recorded negative
// result for #1020 until a localhost page was used. The probe therefore serves a one-line page itself.

import { createServer } from 'node:http';

import { launchGpuBrowser } from './browser_gpu.mjs';

const server = createServer((_request, response) => {
  response.writeHead(200, { 'content-type': 'text/html' });
  response.end('<!doctype html><title>probe</title>');
});
await new Promise((done) => server.listen(0, '127.0.0.1', done));

const browser = await launchGpuBrowser();
const page = await browser.newPage();
await page.goto(`http://127.0.0.1:${server.address().port}/`);
const answer = await page.evaluate(async () => {
  if (!navigator.gpu) return { ok: false, why: 'navigator.gpu is undefined (insecure context or WebGPU disabled)' };
  const adapter = await navigator.gpu.requestAdapter();
  if (!adapter) return { ok: false, why: 'requestAdapter() returned null' };
  const info = adapter.info ?? {};
  try {
    await adapter.requestDevice();
  } catch (error) {
    return { ok: false, why: `adapter found (${info.vendor}/${info.architecture}) but requestDevice failed: ${error}` };
  }
  return { ok: true, why: `${info.vendor}/${info.architecture}/${info.description || info.device || ''} with a device` };
});
await browser.close();
server.close();
console.log(answer.ok ? `WebGPU adapter: ${answer.why}` : `NO WebGPU adapter: ${answer.why}`);
process.exit(answer.ok ? 0 : 1);
