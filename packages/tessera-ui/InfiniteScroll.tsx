// SPDX-License-Identifier: MIT

// `InfiniteScroll`, a vertical scroll that asks for the next page as the end comes near
// (docs/specs/components/InfiniteScroll.md). It wraps the `Scroll` intrinsic, so the engine owns
// wheel, drag, keyboard and the scrollbar. The caller owns the items (the children), `hasMore` and
// `loading`; the component only calls `onLoadMore`, when less than `threshold` px of content remain
// below the viewport and nothing is loading. It asks at most once per content height, so a load that
// failed (the height did not change) is not retried in a loop: the "Load more" button, which is also
// the keyboard and screen reader path, asks again. A first page shorter than the viewport loads the
// next one without any scrolling. Parts: `tfeed`, `tfeed-footer`, `tfeed-more`,
// `tfeed-end`, `items`, from `infinite-scroll.css`.
//
// Accessibility: a `group` named by the required `label`, `aria-busy` while loading; the footer holds
// a `progressbar` named `loadingLabel`, a focusable "Load more" `button`, or the `endLabel` text.

import { Children, ScrollEvent, SizeChangeEvent, useState } from "tessera";
import { Spinner } from "./Spinner";

export type InfiniteScrollProps = {
  label: string;
  hasMore: boolean;
  loading?: boolean;
  onLoadMore: () => void;
  threshold?: double;
  loadingLabel?: string;
  loadMoreLabel?: string;
  endLabel?: string;
  children: Children;
};

export function InfiniteScroll({
  label,
  hasMore,
  loading = false,
  onLoadMore,
  threshold = 200.0,
  loadingLabel = "Loading",
  loadMoreLabel = "Load more",
  endLabel = "",
  children,
}: InfiniteScrollProps) {
  const [offset, setOffset] = useState<double>(0.0);
  const [viewportHeight, setViewportHeight] = useState<double>(0.0);
  const [contentHeight, setContentHeight] = useState<double>(0.0);
  const [askedAt, setAskedAt] = useState<double>(-1.0);
  useEffect(() => {
    if (
      hasMore &&
        !loading &&
        viewportHeight > 0.0 &&
        contentHeight > 0.0 &&
        contentHeight - offset - viewportHeight <= threshold &&
        abs(contentHeight - askedAt) > 0.5
    ) {
      setAskedAt(contentHeight);
      onLoadMore();
    }
  }, [offset, viewportHeight, contentHeight, hasMore, loading, threshold, askedAt]);
  return (
    <View
      role="group"
      aria-label={label}
      aria-busy={loading}
      className="tfeed"
      onSizeChange={(e: SizeChangeEvent) => {
        if (abs(e.contentHeight - viewportHeight) > 0.5) {
          setViewportHeight(e.contentHeight);
        }
      }}
    >
      <Scroll
        axis="y"
        className="tfeed-scroll"
        onScroll={(e: ScrollEvent) => {
          // Store the offset only near the end, so scrolling far from it re-renders nothing.
          if (e.contentHeight - e.offsetY - e.viewportHeight <= threshold) {
            setOffset(e.offsetY);
          } else if (offset > 0.0) {
            setOffset(0.0);
          }
        }}
      >
        <View
          part="items"
          className="tfeed-items"
          onSizeChange={(e: SizeChangeEvent) => {
            if (abs(e.height - contentHeight) > 0.5) {
              setContentHeight(e.height);
            }
          }}
        >
          {children}
        </View>
        <View className="tfeed-footer">
          {loading && <Spinner label={loadingLabel} />}
          {!loading && hasMore && (
            <View
              role="button"
              tabIndex={0}
              aria-label={loadMoreLabel}
              className="tfeed-more"
              onClick={() => onLoadMore()}
            >
              <Text aria-hidden={true}>{loadMoreLabel}</Text>
            </View>
          )}
          {!loading && !hasMore && endLabel !== "" && <Text className="tfeed-end">{endLabel}</Text>}
        </View>
      </Scroll>
    </View>
  );
}
