// SPDX-License-Identifier: MIT

// `Skeleton`, the loading placeholder of the Instrument library (issue #240, stage 1 feedback). It
// is decorative, so it is hidden from the accessibility tree; the region it stands in for carries
// the busy state. The default box is a text row; `block` makes it a media box and `circle` an
// avatar. The pulse is the `tskl-pulse` animation in `progress.css` and stops under
// `prefers-reduced-motion`. Parts: `tskl-line`, `tskl-block`, `tskl-circle`.

export type SkeletonProps = { block?: boolean; circle?: boolean };

export function Skeleton({ block = false, circle = false }: SkeletonProps) {
  return (
    <View
      aria-hidden={true}
      className={`tskl ${circle ? "tskl-circle" : block ? "tskl-block" : "tskl-line"}`}
    ></View>
  );
}
