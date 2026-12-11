// SPDX-License-Identifier: MIT

// `Layout`, the page-region arrangement of the Instrument library (ADR-064 tier 6,
// docs/specs/components/Layout.md, ADR-131): a header on top, a footer at the bottom, and between
// them an optional side panel beside the growing content area. `header`, `panel` and `footer` are
// named slots (`ReactNode` props the caller fills with JSX); a region the caller leaves out is not
// drawn (FR4). `children` is the content area, which grows and scrolls on its own (FR1).
// `panelEdge` is `start` (default) or `end`; any other value acts as `start`. `panelSize` is the
// panel width in px (FR2). Parts: `tlay`, `tlay-header`, `tlay-body`, `tlay-start`/`tlay-end`,
// `tlay-panel`, `tlay-content` and `tlay-footer` from `page-layout.css`.
//
// Accessibility (AR1): the regions are the `banner`, `complementary`, `main` and `contentinfo`
// landmarks, named by `headerLabel`, `panelLabel`, `contentLabel` and `footerLabel`.

import type { ReactNode } from "react";
import { Children } from "tessera";

export type LayoutProps = {
  header?: ReactNode;
  panel?: ReactNode;
  footer?: ReactNode;
  panelEdge?: string;
  panelSize?: int;
  headerLabel?: string;
  panelLabel?: string;
  contentLabel?: string;
  footerLabel?: string;
  children: Children;
};

export function Layout({
  header,
  panel,
  footer,
  panelEdge = "start",
  panelSize = 240,
  headerLabel = "",
  panelLabel = "",
  contentLabel = "",
  footerLabel = "",
  children,
}: LayoutProps) {
  return (
    <View className="tlay">
      {header && (
        <View role="banner" aria-label={headerLabel} className="tlay-header">
          {header}
        </View>
      )}
      <View className={panelEdge === "end" ? "tlay-body tlay-end" : "tlay-body tlay-start"}>
        {panel && (
          <View
            role="complementary"
            aria-label={panelLabel}
            className="tlay-panel"
            style={{ width: `${panelSize}px` }}
          >
            {panel}
          </View>
        )}
        <View role="main" aria-label={contentLabel} className="tlay-content">
          {children}
        </View>
      </View>
      {footer && (
        <View role="contentinfo" aria-label={footerLabel} className="tlay-footer">
          {footer}
        </View>
      )}
    </View>
  );
}
