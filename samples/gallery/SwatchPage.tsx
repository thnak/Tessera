// SPDX-License-Identifier: MIT

// The token swatch page (issue #280, ADR-047 item 5; derived roles from #618): every colour token
// of the Instrument theme as a filled chip with its name, so a golden per theme shows the whole
// palette at once. The host switches the theme (`--theme`); the page holds no appearance logic.
// Names are painted with the bundled font pack's Plex Sans.

export function SwatchPage() {
  return (
    <View className="sw-page">
      <Text className="sw-title">Instrument tokens</Text>
      <View className="sw-grid">
        <View className="sw-cell">
          <View className="sw-chip sw-surface"></View>
          <Text className="sw-name">surface</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-surface-raised"></View>
          <Text className="sw-name">surface-raised</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-surface-sunken"></View>
          <Text className="sw-name">surface-sunken</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-on-surface"></View>
          <Text className="sw-name">on-surface</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-on-surface-muted"></View>
          <Text className="sw-name">on-surface-muted</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-border"></View>
          <Text className="sw-name">border</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-border-strong"></View>
          <Text className="sw-name">border-strong</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-accent"></View>
          <Text className="sw-name">accent</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-on-accent"></View>
          <Text className="sw-name">on-accent</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-danger"></View>
          <Text className="sw-name">danger</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-on-danger"></View>
          <Text className="sw-name">on-danger</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-success"></View>
          <Text className="sw-name">success</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-on-success"></View>
          <Text className="sw-name">on-success</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-warning"></View>
          <Text className="sw-name">warning</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-on-warning"></View>
          <Text className="sw-name">on-warning</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-focus-ring"></View>
          <Text className="sw-name">focus-ring</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-surface-hover"></View>
          <Text className="sw-name">surface-hover</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-surface-pressed"></View>
          <Text className="sw-name">surface-pressed</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-surface-selected"></View>
          <Text className="sw-name">surface-selected</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-accent-hover"></View>
          <Text className="sw-name">accent-hover</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-accent-pressed"></View>
          <Text className="sw-name">accent-pressed</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-accent-subtle"></View>
          <Text className="sw-name">accent-subtle</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-on-accent-subtle"></View>
          <Text className="sw-name">on-accent-subtle</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-danger-hover"></View>
          <Text className="sw-name">danger-hover</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-danger-pressed"></View>
          <Text className="sw-name">danger-pressed</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-danger-subtle"></View>
          <Text className="sw-name">danger-subtle</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-on-danger-subtle"></View>
          <Text className="sw-name">on-danger-subtle</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-success-hover"></View>
          <Text className="sw-name">success-hover</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-success-pressed"></View>
          <Text className="sw-name">success-pressed</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-success-subtle"></View>
          <Text className="sw-name">success-subtle</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-on-success-subtle"></View>
          <Text className="sw-name">on-success-subtle</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-warning-hover"></View>
          <Text className="sw-name">warning-hover</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-warning-pressed"></View>
          <Text className="sw-name">warning-pressed</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-warning-subtle"></View>
          <Text className="sw-name">warning-subtle</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-on-warning-subtle"></View>
          <Text className="sw-name">on-warning-subtle</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-data-1"></View>
          <Text className="sw-name">data-1</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-data-2"></View>
          <Text className="sw-name">data-2</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-data-3"></View>
          <Text className="sw-name">data-3</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-data-4"></View>
          <Text className="sw-name">data-4</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-data-5"></View>
          <Text className="sw-name">data-5</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-data-6"></View>
          <Text className="sw-name">data-6</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-data-7"></View>
          <Text className="sw-name">data-7</Text>
        </View>
        <View className="sw-cell">
          <View className="sw-chip sw-data-8"></View>
          <Text className="sw-name">data-8</Text>
        </View>
      </View>
    </View>
  );
}
