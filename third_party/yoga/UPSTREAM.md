# Yoga: where this copy comes from

This directory is a **maintained fork** of Yoga, not a pristine vendored copy. The identity of the original
project, what was taken from it and what is ours are recorded here and in [PATCHES.md](PATCHES.md). The
decision is [ADR-096](../../decisions/ADR-096-yoga-maintained-fork.md).

| | |
|---|---|
| Project | Yoga, an embeddable flexbox layout engine |
| Upstream repository | <https://github.com/facebook/yoga> (GitHub redirects it to `react/yoga` as of 2026-12-07) |
| Base release | tag `v3.2.2` ("Yoga 3.2.2 (#2066)", 2026-11-05) |
| Base commit | `8e31207cf5d5e6bd9ec06b55a5a5b2d492dde2d9` |
| Imported into this repository | 2026-11-08, commit `f786a25e5` ("feat(layout): add Yoga flexbox adapter") |
| License | MIT, [`LICENSE`](LICENSE), **byte-identical** to the upstream `LICENSE` at the base commit |
| Copyright holder named in `LICENSE` | "Facebook, Inc. and its affiliates" |
| Copyright line in the source file headers | "Meta Platforms, Inc. and affiliates" (the same holder; both lines are kept as upstream wrote them) |
| Our changes | licensed under this repository's MIT license; see [PATCHES.md](PATCHES.md) |

## What was imported

Only the engine: upstream's `yoga/` directory (78 files) plus `LICENSE` and `README.md`. Everything else in
the upstream repository was left out: the tests and their generator (`tests/`, `gentest/`), the language
bindings (`java/`, `javascript/`, `csharp/`, `cocoa/`), the website and the build scripts. The import was
unmodified; the first local change came on 2026-11-25. Our own tests for the engine live in
`tests/unit/` (`layout_*_tests.cpp`, `yoga_node_arena_tests.cpp`), not here.

## State against the base commit

`diff -r` of `yoga/` against upstream `v3.2.2` (2026-12-07): **15 files differ, 13 modified and 2 added, about
+563 and -46 lines.** Every other file, including `README.md` and `LICENSE`, is identical to upstream.
[PATCHES.md](PATCHES.md) lists each change, the files it touches and the commit that made it.

## Rules while this directory carries patches

1. **Keep the identity.** Never edit `LICENSE` or an upstream copyright header. A file we added (`node/NodeArena.*`) says in
   its header comment that it is a Tessera patch, and does not carry Meta's header.
2. **Mark every change.** A change to an upstream file gets a comment that starts with `Tessera patch` (or
   `Local patch`), and a row in [PATCHES.md](PATCHES.md), in the same commit.
3. **Do not reformat.** `scripts/format.sh` excludes the directory so that a diff against upstream stays readable
   and `git blame` stays useful, and the `tessera_yoga` target builds with warnings off (`-w`, `/W0`,
   `third_party/CMakeLists.txt`). Keep both while the code is Meta's formatting.
4. **Upstream fixes are taken by choice.** There is no scheduled rebase. When a fix or release is merged in, add
   a row to the sync log in [PATCHES.md](PATCHES.md) with the upstream commit and what was resolved by hand.
5. **Notices follow the code.** [`THIRD_PARTY_NOTICES.md`](../../THIRD_PARTY_NOTICES.md) and the Yoga row of
   [`docs/specs/dependencies.md`](../../docs/specs/dependencies.md) point here; they do not repeat the list.
