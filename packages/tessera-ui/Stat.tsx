// SPDX-License-Identifier: MIT

// `Stat`, the KPI tile of the Instrument library (ADR-064 Data display). A bordered tile with a
// muted `label`, a large `value`, an optional change line and an optional trend slot. `value` and
// `delta` are caller-formatted strings ("12,480", "+12.4%"), so the tile never formats numbers.
// `trend` is the direction (`up`, `down` or `flat`) and `tone` the judgement (`neutral`, `success`,
// `danger`): a rising churn is `up` and `danger`, so direction and judgement stay independent.
// Parts: `tstat`, `tstat-label`, `tstat-value`, `tstat-delta`, `tstat-delta-<tone>`,
// `tstat-glyph`, `tstat-delta-text`, `tstat-trend`, from `stat.css`.
//
// Accessibility: a `group` named by `label`; its text is read in order (label, value). The change
// line is an `img` named "<Up|Down|Unchanged> <delta>", so direction is spoken and drawn as a glyph
// (triangle up, triangle down, dash) and never rests on colour alone (WCAG 1.4.1). The tile is not
// focusable. The trend slot takes a decorative or already-named child such as `Sparkline`.

import { Children } from "tessera";
import { Icon } from "./Icon";

export type StatProps = {
  label: string;
  value: string;
  delta?: string;
  trend?: string;
  tone?: string;
  children: Children;
};

export function Stat({
  label,
  value,
  delta = "",
  trend = "flat",
  tone = "neutral",
  children,
}: StatProps) {
  return (
    <View role="group" aria-label={label} className="tstat">
      <Text className="tstat-label">{label}</Text>
      <Text className="tstat-value">{value}</Text>
      {delta !== "" && (
        <View
          role="img"
          aria-label={`${trend === "up" ? "Up" : trend === "down" ? "Down" : "Unchanged"} ${delta}`}
          className={`tstat-delta tstat-delta-${tone}`}
        >
          <View className="tstat-glyph">
            {trend === "up" && <Icon name="tabler:caret-up-filled" size="sm" />}
            {trend === "down" && <Icon name="tabler:caret-down-filled" size="sm" />}
            {trend !== "up" && trend !== "down" && <Icon name="tabler:minus" size="sm" />}
          </View>
          <Text className="tstat-delta-text">{delta}</Text>
        </View>
      )}
      <View className="tstat-trend">{children}</View>
    </View>
  );
}
