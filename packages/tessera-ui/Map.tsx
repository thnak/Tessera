// SPDX-License-Identifier: MIT

// `Map`, the raster map frame of the Instrument library (ADR-098, docs/design/map-component.md,
// docs/specs/components/Map.md). Like `Chart`, the subset cannot draw tiles, so the component is the
// frame plus ONE empty surface box (`id`) that a C++ `MapView` (include/tessera/ui/map/) fills at
// run time: the developer-owned class (ADR-040) builds the `MapView` with its own `TileSource` and
// fetcher (Tessera bundles no tiles and makes no network call), composes it to a texture and
// registers that with the surface box by `id`. Markers, the view and the tile source are C++ state;
// no array or record prop can carry them (scalar props only), so they are not props.
//
// What the frame owns: the surface box (360 by 240 px, `tmap-surface`), the attribution credit
// line (the `attribution` prop is REQUIRED and must be the source's `TileSource::attribution`; a
// map without its credit line is a licence violation for most providers) and two zoom buttons that
// call `onZoomIn` / `onZoomOut` (the developer forwards them to `MapView::key(MapKey::ZoomIn)` and
// `ZoomOut`). Pan, wheel, pinch and the other keys reach the `MapView` through its input methods.
//
// Accessibility: the frame is a `group` named `label`. The surface box is focusable (one Tab stop)
// and named `label`; the host sets its value text (zoom, centre, marker count, loading) and its
// live text (key announcements) from `MapView::accessibility()`. The engine reports role
// "application"; the TSX role token list is closed (no `application`), so the box uses `group`
// until that token is added. The zoom buttons are named "Zoom in" and "Zoom out". The attribution
// is plain text, readable by assistive technology.
//
// `id` must be unique in the scene and non-empty to be attachable. Parts: `tmap`,
// `tmap-surface`, `tmap-controls`, `tmap-zoom`, `tmap-attribution` from `map.css`.

export type MapProps = {
  label: string;
  id: string;
  attribution: string;
  zoomInLabel?: string;
  zoomOutLabel?: string;
  onZoomIn?: () => void;
  onZoomOut?: () => void;
};

export function Map({
  label,
  id,
  attribution,
  zoomInLabel = "Zoom in",
  zoomOutLabel = "Zoom out",
  onZoomIn,
  onZoomOut,
}: MapProps) {
  return (
    <View role="group" aria-label={label} className="tmap">
      <View id={id} role="group" aria-label={label} tabIndex={0} className="tmap-surface"></View>
      <View className="tmap-controls">
        <View
          role="button"
          tabIndex={0}
          aria-label={zoomInLabel}
          className="tmap-zoom"
          onClick={() => onZoomIn()}
        >
          <Text aria-hidden={true}>+</Text>
        </View>
        <View
          role="button"
          tabIndex={0}
          aria-label={zoomOutLabel}
          className="tmap-zoom"
          onClick={() => onZoomOut()}
        >
          <Text aria-hidden={true}>−</Text>
        </View>
      </View>
      <Text className="tmap-attribution">{attribution}</Text>
    </View>
  );
}
