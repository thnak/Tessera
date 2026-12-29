// SPDX-License-Identifier: MIT

// The tactile material page (#1152): one tile per recipe of material.css, painted with the
// material theme asset, so a golden per theme shows the whole tactile layer. The host switches the
// theme (`--theme`); the page holds no appearance logic.

export function MaterialPage() {
  return (
    <View className="sw-page">
      <Text className="sw-title">Instrument tactile</Text>
      <View className="sw-grid">
        <View className="sw-tile m-raised">
          <Text className="sw-name">raised</Text>
        </View>
        <View className="sw-tile m-plate">
          <Text className="sw-name">plate</Text>
        </View>
        <View className="sw-tile m-recess">
          <Text className="sw-name">recess</Text>
        </View>
        <View className="sw-tile m-well">
          <Text className="sw-name m-glow">48.2 kHz</Text>
          <Text className="sw-name m-glow-warn">clip +1.5 dB</Text>
          <Text className="sw-name m-micro">well</Text>
        </View>
        <View className="sw-tile m-inverse">
          <Text className="sw-name">inverse</Text>
          <Text className="sw-name m-micro">micro label</Text>
        </View>
        <View className="sw-tile m-hatch sw-on-dark">
          <Text className="sw-name">hatch</Text>
        </View>
        <View className="sw-tile m-raised m-chamfer">
          <Text className="sw-name">chamfer</Text>
        </View>
        <View className="sw-tile">
          <View className="sw-strip m-grille"></View>
          <Text className="sw-name">grille</Text>
        </View>
        <View className="sw-tile m-plate sw-screwed">
          <View className="m-screw m-screw-tl"></View>
          <View className="m-screw m-screw-br"></View>
          <Text className="sw-name">screws</Text>
        </View>
      </View>
      <View className="sw-row">
        <Text className="m-index">01</Text>
        <Text className="m-display sw-heading">Display heading</Text>
        <View className="m-engrave"></View>
      </View>
      <View className="sw-row">
        <View className="m-led"></View>
        <Text className="sw-name">off</Text>
        <View className="m-led m-led-on"></View>
        <Text className="sw-name">on</Text>
        <View className="m-led m-led-ok"></View>
        <Text className="sw-name">ok</Text>
        <View className="m-led m-led-warn"></View>
        <Text className="sw-name">warn</Text>
      </View>
      <View className="sw-row">
        <Text className="sw-name">left of the seam</Text>
        <View className="sw-seam m-seam">
          <Text className="sw-name">right of the seam</Text>
        </View>
      </View>
    </View>
  );
}
