// SPDX-License-Identifier: MIT

// `TimelineItem`, one event of `Timeline` (V1 widget set). `title` is the headline, `time` an
// optional timestamp text the caller formats (shown above the title), `body` an optional detail
// paragraph, `tone` colours the marker (`neutral` default, `accent`, `success`, `warning`,
// `danger`) and `last` hides the line below the final event. Parts: `ttl-item`, `ttl-rail`,
// `ttl-marker`, `ttl-line`, `ttl-content`, `ttl-time`, `ttl-title`, `ttl-body`, from `timeline.css`.
//
// Accessibility: a `listitem` with no role of its own on the parts; the tone is colour only, so the
// title or body must state any meaning (as for Badge). Marker and line are `aria-hidden`.

export type TimelineItemProps = {
  title: string;
  time?: string;
  body?: string;
  tone?: string;
  last?: boolean;
};

export function TimelineItem({
  title,
  time = "",
  body = "",
  tone = "neutral",
  last = false,
}: TimelineItemProps) {
  return (
    <View role="listitem" className={`ttl-item ${last ? "ttl-last" : "ttl-more"}`}>
      <View role="presentation" aria-hidden={true} className="ttl-rail">
        <View className={`ttl-marker ttl-marker-${tone}`}></View>
        <View className="ttl-line"></View>
      </View>
      <View className="ttl-content">
        {time !== "" && <Text className="ttl-time">{time}</Text>}
        <Text className="ttl-title">{title}</Text>
        {body !== "" && <Text className="ttl-body">{body}</Text>}
      </View>
    </View>
  );
}
