#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
clang_format="${CLANG_FORMAT:-clang-format}"

if ! command -v "$clang_format" >/dev/null 2>&1; then
    echo "clang-format not found (set CLANG_FORMAT)" >&2
    exit 1
fi

# Warn (but do not fail) when the formatter differs from the pinned version; the format-version gate
# in scripts/gates.py is the enforcement point.
version_gate="$root/scripts/check_format_version.py"
if command -v python3 >/dev/null 2>&1 && [[ -f "$version_gate" ]]; then
    if ! CLANG_FORMAT="$clang_format" python3 -B "$version_gate" >/dev/null 2>&1; then
        echo "warning: clang-format does not match tools/format-version.txt;" >&2
        echo "         run: python3 -B scripts/check_format_version.py" >&2
    fi
fi

check=0
if [[ "${1:-}" == "--check" ]]; then
    check=1
fi

files=()
while IFS= read -r -d '' file; do
    files+=("$file")
# Dot-directories below the root (.git, .claude with its agent worktrees, .codegraph) are pruned
# while walking: they hold full copies of the tree or tool state, never source. The test is on the
# path below "$root", so running this from inside a worktree still works.
done < <(find "$root" \( -path "$root/*" -type d -name '.*' \) -prune -o -type f \
    \( -name '*.cpp' -o -name '*.hpp' -o -name '*.h' -o -name '*.cc' -o -name '*.cxx' \) \
    ! -path '*/build/*' ! -path '*/tests/golden/*' ! -path '*/packages/*/icons/*' \
    ! -path '*/third_party/stb/*' ! -path '*/third_party/cgltf/*' \
    ! -path '*/third_party/volk/*' ! -path '*/third_party/vma/*' \
    ! -path '*/third_party/yoga/*' -print0)

# One clang-format process per batch of files, several batches at once: a sequential loop spawned the
# formatter once per file and dominated pre-push time. Override with FORMAT_JOBS.
jobs="${FORMAT_JOBS:-$(nproc 2>/dev/null || echo "${NUMBER_OF_PROCESSORS:-4}")}"
count=${#files[@]}
if (( check )); then
    args=(--dry-run --Werror --style=file)
else
    args=(-i --style=file)
fi
status=0
printf '%s\0' "${files[@]}" | xargs -0 -n 24 -P "$jobs" "$clang_format" "${args[@]}" || status=$?

if (( status != 0 )); then
    echo "formatting failed for at least one of $count file(s)" >&2
    exit 1
fi

echo "Formatted/checked $count file(s)."
