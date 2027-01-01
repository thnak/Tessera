// SPDX-License-Identifier: MIT

import { Map } from "./Map";

export function MapPage() {
  return (
    <View>
      <Map label="World map" id="world-map" attribution="Made with Natural Earth" />
    </View>
  );
}
