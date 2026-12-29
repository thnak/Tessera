// SPDX-License-Identifier: MIT

// The feedback gallery page: InfiniteScroll, PullToRefresh and QRCode. The page owns the items and
// the loading flags; the "Deliver page" and "Finish refresh" buttons stand in for the network, so
// the goldens and the runtime test see every state without a timer.

import { useState } from "tessera";
import { AnimatedIcon } from "./AnimatedIcon";
import { InfiniteScroll } from "./InfiniteScroll";
import { PullToRefresh } from "./PullToRefresh";
import { QRCode } from "./QRCode";

export function FeedbackPage() {
  const [rows, setRows] = useState<string[]>(["Entry 1", "Entry 2", "Entry 3"]);
  const [loading, setLoading] = useState<bool>(false);
  const [asked, setAsked] = useState<int>(0);
  const [refreshing, setRefreshing] = useState<bool>(false);
  const [refreshed, setRefreshed] = useState<int>(0);
  const [link, setLink] = useState<string>("https://example.com/notes");
  return (
    <View className="g-page">
      <Text className="g-title">InfiniteScroll</Text>
      <InfiniteScroll
        label="Activity"
        hasMore={length(rows) < 12}
        loading={loading}
        onLoadMore={() => {
          setLoading(true);
          setAsked(asked + 1);
        }}
        threshold={80.0}
        endLabel="No more entries"
      >
        {rows.map((row) => <Text key={row} className="g-feed-row">{row}</Text>)}
      </InfiniteScroll>
      <View className="g-row">
        <View
          role="button"
          tabIndex={0}
          aria-label="Deliver page"
          className="g-action"
          onClick={() => {
            const next: int = length(rows);
            setRows([...rows, `Entry ${next + 1}`, `Entry ${next + 2}`, `Entry ${next + 3}`]);
            setLoading(false);
          }}
        >
          <Text aria-hidden={true}>Deliver page</Text>
        </View>
        <Text className="g-note">Requests {asked}</Text>
      </View>
      <Text className="g-title">PullToRefresh</Text>
      <PullToRefresh
        label="Inbox"
        refreshing={refreshing}
        onRefresh={() => {
          setRefreshing(true);
          setRefreshed(refreshed + 1);
        }}
      >
        <Text className="g-feed-row">Message one</Text>
        <Text className="g-feed-row">Message two</Text>
        <Text className="g-feed-row">Message three</Text>
      </PullToRefresh>
      <View className="g-row">
        <View
          role="button"
          tabIndex={0}
          aria-label="Finish refresh"
          className="g-action"
          onClick={() => setRefreshing(false)}
        >
          <Text aria-hidden={true}>Finish refresh</Text>
        </View>
        <Text className="g-note">Refreshes {refreshed}</Text>
      </View>
      <Text className="g-title">AnimatedIcon</Text>
      <View className="g-row">
        <AnimatedIcon name="line-md:home" label="Home" />
        <AnimatedIcon name="line-md:confirm" label="Saved" />
        <AnimatedIcon name="line-md:menu" />
        <AnimatedIcon name="line-md:close" />
        <AnimatedIcon name="line-md:arrow-up" />
        <AnimatedIcon name="line-md:menu-to-close-transition" />
        <AnimatedIcon name="line-md:loading-loop" label="Loading" />
        <AnimatedIcon name="line-md:loading-twotone-loop" />
        <AnimatedIcon name="line-md:bell-loop" />
      </View>
      <Text className="g-title">QRCode</Text>
      <View className="g-row">
        <QRCode value={link} label="Link to the release notes" />
        <QRCode value="TESSERA 2026" label="Build tag" level="H" size="sm" />
      </View>
      <View
        role="button"
        tabIndex={0}
        aria-label="Change link"
        className="g-action"
        onClick={() => setLink("https://example.com/downloads/latest")}
      >
        <Text aria-hidden={true}>Change link</Text>
      </View>
    </View>
  );
}
