#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# #1298 slice 0: checks that the --flat variant renders pixel-identical to the nested one. Captures the
# Overview and the Messages page of both builds headless and compares the PNGs byte for byte (the
# lavapipe rasterizer is deterministic). Each binary runs from its own project root, because the sheets,
# the theme and the fonts load from there.
#
#   samples/guibench/flat-compare.sh <nested-project-root> <flat-project-root>
#
# Each root holds build/release/guibench built with GUIBENCH_VARIANT=nested and =flat.

set -eu
nested="${1:?nested project root}"
flat="${2:?flat project root}"
out="${OUT:-$(mktemp -d)}"
fail=0
# The tall window shows every row of the 30-row case, not only the first viewport: a row parked by
# content-visibility is never painted, so the default size would leave most rows unchecked.
for rows in 30 300; do
  for page in 0 1; do
    for height in 800 2400; do
      for tag in nested flat; do
        root="$nested"; [ "$tag" = flat ] && root="$flat"
        (cd "$root" && ./build/release/guibench --rows "$rows" --nav "$page" --height "$height" \
            --capture "$out/$tag-$rows-$page-$height.png" >/dev/null)
      done
      if cmp -s "$out/nested-$rows-$page-$height.png" "$out/flat-$rows-$page-$height.png"; then
        echo "identical  rows=$rows nav=$page height=$height"
      else
        echo "DIFFERENT  rows=$rows nav=$page height=$height  ($out/nested-$rows-$page-$height.png vs flat)"
        fail=1
      fi
    done
  done
done
exit $fail
