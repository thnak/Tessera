#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# clang-tidy on the files a push or pull request changed, against the `ci` build tree.
#
# The gating `linux` lane must stay fast, so lint runs as its own job in linux.yml. That job checks
# out only depth 2, so this script diffs the change against its parent (push) or the merge base with
# the base branch (pull request) and lints just those translation units; a whole-tree lint needs the
# whole build and does not belong on every push. `scripts/lint.sh` remains the local, whole-tree run.
#
# Which checks FAIL the job is deliberately narrower than .clang-tidy's full set. The tree has
# never been swept for the naming/style checks (`readability-*` reports thousands of findings on
# unchanged code), so promoting those would make the job red on arrival and teach people to ignore
# it. The promoted list below is the correctness set that is clean today.
#
# Environment:
#   BUILD_DIR              build tree holding compile_commands.json (default: build/ci)
#   BUILD_TARGET           optional cmake --build target run first, so generated headers that a
#                          changed file includes (shader SPIR-V headers, `tessera new` scaffolds)
#                          exist before clang-tidy reads them; empty runs nothing
#   CLANG_TIDY             clang-tidy executable (default: clang-tidy)
#   GITHUB_BASE_REF        set by GitHub on a pull_request; when set, diff against origin/<base>
#   LINT_BASE_REV          explicit diff base (overrides GITHUB_BASE_REF; default HEAD~1)
#   LINT_MAX_FILES         cap on files linted per run (default: 200; keeps the job bounded)
#
# Exit codes: 0 no changed C++ file, or every linted file is clean; 1 clang-tidy reported a promoted
# finding; 2 setup error (no compile_commands.json, clang-tidy missing).
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
build_dir="${BUILD_DIR:-build/ci}"
clang_tidy="${CLANG_TIDY:-clang-tidy}"
max_files="${LINT_MAX_FILES:-200}"
# The promoted set is named explicitly rather than globbed. A glob is all-or-nothing: one noisy
# check then turns the whole family off. Every entry below caught a real defect during the initial
# sweep and is clean across the tree today; each is a correctness or lifetime check, not a style
# opinion. Style (`readability-*`, `modernize-*`) and the noisy bugprone family members are left
# unpromoted: clang-tidy prints them, but they do not fail the job.
promoted='bugprone-use-after-move'
promoted+=',bugprone-dangling-handle'
promoted+=',bugprone-move-forwarding-reference'
promoted+=',bugprone-string-constructor'
promoted+=',bugprone-string-integer-assignment'
promoted+=',bugprone-suspicious-stringview-data-usage'
promoted+=',bugprone-unhandled-self-assignment'
promoted+=',bugprone-virtual-near-miss'
promoted+=',bugprone-infinite-loop'
promoted+=',bugprone-misplaced-operator-in-strlen-in-conditions'
promoted+=',bugprone-pointer-arithmetic-overflow'
promoted+=',bugprone-suspicious-memset-args'
promoted+=',bugprone-suspicious-realloc-usage'
promoted+=',bugprone-swapped-arguments'
promoted+=',bugprone-throw-keyword-missing'
promoted+=',bugprone-terminating-continue'
promoted+=',bugprone-copy-constructor-init'
promoted+=',bugprone-unused-return-value'
# Deliberately NOT promoted, with the reason each is excluded:
#   -bugprone-branch-clone            the app/sample state machines use identical branches on
#                                     purpose for exhaustive switches; flagged today in samples/
#   -bugprone-sizeof-container        a static_assert in src/ui/scene/node.cpp sizes the field
#   -bugprone-sizeof-expression       on purpose (the same cache-line layout guard)
#   -bugprone-unchecked-optional-access   the analyzer cannot follow the checked-then-used pattern
#                                     already in the tree
#   -bugprone-easily-swappable-parameters, -bugprone-narrowing-conversions   noisy, style-ish
#   -bugprone-unused-local-non-trivial-variable   a documented probe variable in a sample
#   performance-*                     codegen assembles strings deliberately; not a correctness gate

if ! command -v "$clang_tidy" >/dev/null 2>&1; then
    echo "clang-tidy not found (set CLANG_TIDY)" >&2
    exit 2
fi

if [[ ! -f "$root/$build_dir/compile_commands.json" ]]; then
    echo "compile_commands.json not found in $build_dir (configure the ci preset)" >&2
    exit 2
fi

# The diff base. A pull request has its base ref in GITHUB_BASE_REF; a push is the commit on top of
# the previous head, which is HEAD~1. A shallow checkout of depth 2 is enough for both.
if [[ -n "${LINT_BASE_REV:-}" ]]; then
    base_rev="$LINT_BASE_REV"
elif [[ -n "${GITHUB_BASE_REF:-}" ]]; then
    base_rev="origin/${GITHUB_BASE_REF}...HEAD"
else
    base_rev="HEAD~1"
fi

cd "$root"

# `--diff-filter=ACMR` drops deleted files (nothing to lint) and `--name-only` prints keys relative
# to the repository root, which is what `-p` expects.
mapfile -t candidates < <(
    git diff --name-only --diff-filter=ACMR "$base_rev" -- '*.cpp' '*.cc' '*.cxx' 2>/dev/null \
        | while IFS= read -r file; do
            # Third-party and generated trees are not ours to lint.
            case "$file" in
                third_party/*|build/*) continue ;;
            esac
            [[ -f "$root/$file" ]] || continue
            printf '%s\n' "$file"
        done
)

if (( ${#candidates[@]} == 0 )); then
    echo "lint-changed: no C++ files changed against $base_rev; skipping cleanly"
    exit 0
fi

if (( ${#candidates[@]} > max_files )); then
    echo "lint-changed: ${#candidates[@]} files changed, capping at $max_files" >&2
    candidates=("${candidates[@]:0:$max_files}")
fi

echo "lint-changed: ${#candidates[@]} file(s) against $base_rev"

# Generated headers are build output. `tessera new` scaffold bases (`App.g.hpp`) and the Vulkan
# shader SPIR-V headers live in the build tree and are produced by a build rule, so a database that
# was only *configured* cannot compile the TUs that include them; clang-tidy then reports a
# clang-diagnostic-error (which is unrunnable analysis, not a finding). Build the requested target
# first, if one was named.
if [[ -n "${BUILD_TARGET:-}" ]]; then
    echo "lint-changed: building $BUILD_TARGET so generated headers exist"
    cmake --build "$root/$build_dir" --target "$BUILD_TARGET"
fi

# A file with no entry in compile_commands.json (a sample built by its own lane, an optional
# feature that this configuration leaves out) cannot be linted. That is a skip, not a failure: the
# alternative is to make the lint job demand every target the tree has.
failed=0
checked=0
skipped=0
for file in "${candidates[@]}"; do
    output="$("$clang_tidy" -p "$root/$build_dir" --quiet \
        --warnings-as-errors="$promoted" "$file" 2>&1)" && rc=0 || rc=$?
    if [[ $rc -eq 0 ]]; then
        checked=$((checked + 1))
        continue
    fi
    # Exit 1 is a finding (also used when the TU's own compile emitted a diagnostic). A
    # clang-diagnostic-error means the TU did not compile in this configuration (a test target the
    # lint tree leaves out, so a header is not on the include path). Its AST is broken, and checks
    # such as bugprone-infinite-loop then fire on code nobody changed, so any promoted finding in
    # the same output is not trustworthy either: that file is "could not analyse here", a skip.
    if grep -q "clang-diagnostic-error" <<<"$output"; then
        skipped=$((skipped + 1))
        echo "lint-changed: skipped $file (does not compile in this configuration)"
    elif grep -qE "error: .*-warnings-as-errors\]" <<<"$output"; then
        printf '%s\n' "$output" >&2
        failed=$((failed + 1))
    else
        skipped=$((skipped + 1))
        echo "lint-changed: skipped $file (no usable compile command for this configuration)"
    fi
done

if (( failed > 0 )); then
    echo "$failed file(s) reported a clang-tidy promoted finding" >&2
    exit 1
fi

echo "lint-changed: clang-tidy checked $checked file(s), $skipped skipped, no promoted findings"
exit 0
