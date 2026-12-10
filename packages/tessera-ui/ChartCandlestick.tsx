// SPDX-License-Identifier: MIT

// `ChartCandlestick`, one open-high-low-close candle, the stock-chart mark of the Instrument chart
// parts (docs/specs/components/ChartCandlestick.md; the full options-driven stock chart is the C++
// `StockChartRaster`, see docs/design/chart-companion-types.md section 2). The candle is boxes only,
// like `Bar`: a column of flex-grow shares of one price range, a gap above `high`, the upper wick,
// the body between `open` and `close`, the lower wick, and a gap below `low`. **`min` and `max` must
// equal the host's range.** A candle that closes at or above its open is `tcandle-up`, otherwise
// `tcandle-down`; the body of a doji keeps a minimum height from the stylesheet. Values are integers
// and are clamped into the range, with `high` and `low` widened to contain the body. Parts:
// `tcandle`, `tcandle-column`, `tcandle-gap`, `tcandle-wick`, `tcandle-body`, `tcandle-label` from
// `chart-marks.css`.
//
// Accessibility: an `img` named "<label>: open O, high H, low L, close C, up|down". Direction is in the
// name, never color only.

export type ChartCandlestickProps = {
  label: string;
  open?: int;
  high?: int;
  low?: int;
  close?: int;
  min?: int;
  max?: int;
};

export function ChartCandlestick({
  label,
  open = 50,
  high = 60,
  low = 40,
  close = 55,
  min = 0,
  max = 100,
}: ChartCandlestickProps) {
  const o = clamp(open, min, max);
  const c = clamp(close, min, max);
  const top = o > c ? o : c;
  const bottom = o > c ? c : o;
  const h = clamp(high < top ? top : high, min, max);
  const l = clamp(low > bottom ? bottom : low, min, max);
  const dir = c >= o ? "up" : "down";
  return (
    <View
      role="img"
      aria-label={`${label}: open ${o}, high ${h}, low ${l}, close ${c}, ${dir}`}
      className={`tcandle tcandle-${dir}`}
    >
      <View className="tcandle-column">
        <View className="tcandle-gap" style={{ flexGrow: max - h }}></View>
        <View className="tcandle-wick" style={{ flexGrow: h - top }}></View>
        <View className="tcandle-body" style={{ flexGrow: top - bottom }}></View>
        <View className="tcandle-wick" style={{ flexGrow: bottom - l }}></View>
        <View className="tcandle-gap" style={{ flexGrow: l - min }}></View>
      </View>
      <Text className="tcandle-label">{label}</Text>
    </View>
  );
}
