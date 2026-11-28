## tessera new --template settings; library Heading, Divider, Spacer, Stack

### What changed
- `tessera new --template settings` (tools/codegen/new_project_settings.cpp + template plumbing): Settings starter built from `tessera-ui` library components. `tessera.json` carries a `packages` entry (PackageRoots, #70); the generated CMake stages `packages/tessera-ui` from `-DTESSERA_SOURCE_DIR` or `-DTESSERA_PACKAGES_DIR` (package roots are project-relative); `main.cpp` loads the library sheets and Instrument theme; `packages/` is gitignored.
- Library: `Heading`, `Divider`, `Spacer`, `Stack` + `layout.css` (theme tokens only), covered by library_controls_style; public-api baseline +11 additive lines.
- Tests: `new_project` (settings determinism, package root, imports, no relative copies) and new `new_project_compile` (scaffold, stage library, run codegen CLI, check generated outputs).
- Docs: project-generator.md, v1-widget-set.md status.
- Fixed a latent double-`template_names()` iterator pair in `project_files`.

### Verification
Windows vs2026 release: new_project, new_project_compile, library_controls_style pass; gates.py 15/15; clang-format 22.1.3. Not run on Linux/lavapipe.

### Left
- Native build and capture of the scaffolded app, plus golden (follow-up issue filed).
- #1063: Card, ProgressBar width, class replacement. Note samples/settings does not exist in this tree.

Refs #1062
Refs #1063

🤖 Generated with [Claude Code](https://claude.com/claude-code)
