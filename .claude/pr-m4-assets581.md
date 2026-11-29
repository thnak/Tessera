Studio asset editor, workbench-side slice (#581).

- `assets` service worker (`services/asset-service.js`) wrapping `asset-info.js`: references, rename plan, inspect, replace plan, budget hint; spec section 17 in studio-services-v1.
- Page client `lib/asset-client.ts`, `page-assets.ts`, Assets panel (`view.assets`, side bar group): asset list, references with click-to-open, rename dry run, file check (format, size, dimensions, family, license).
- Gates `preview_asset_service.mjs` and `preview_asset_client.mjs` (node, in pages.yml); layout gate updated for the new panel.

Not built (needs a byte plane in project IO; workspace holds text only): preview of the project's copy, replace, moving the file with reference rewrite, Playwright case; tracked in #1144. Refs #581.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
