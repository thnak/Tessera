// SPDX-License-Identifier: MIT

// `Thumbnail`, the small framed image of the Instrument library (docs/specs/components/Thumbnail.md). The
// picture is `src` (an asset path or an `https://` URL, also a runtime value; #1300), drawn with
// `fit="cover"` and `loading="lazy"` so a grid of thumbnails fetches only what comes near the
// viewport; `onLoad`/`onError` report the outcome. The Children slot still takes an owner's
// `<Image />` (or anything else) for a picture `src` cannot express. States: `loading`
// shows a `Skeleton` instead of the image, `empty` shows the placeholder (the `placeholder` text, default a
// picture icon), `uploading` dims the frame under an overlay with `progress` (0 to 100), and
// `removable` adds a remove button that calls `onRemove`. `size` is `sm` (48 px), `md` (default,
// 72 px) or `lg` (120 px). Parts: `tth`, `tth-<size>`, `tth-image`, `tth-placeholder`, `tth-skeleton`,
// `tth-upload`, `tth-upload-text` and `tth-remove`, from `thumbnail.css`.
//
// Accessibility: a `group` named by `label` (what the picture is); the Image child carries its own
// `alt`. The remove button is a focusable `button` named `removeLabel` ("Remove photo"); the overlay is a
// polite `status` ("Uploading 40%") present only while uploading. The skeleton and the placeholder
// glyph are decorative.

import { Children } from "tessera";
import { Icon } from "./Icon";
import { Skeleton } from "./Skeleton";

export type ThumbnailProps = {
  label: string;
  children: Children;
  src?: string;
  onLoad?: () => void;
  onError?: () => void;
  size?: string;
  loading?: boolean;
  empty?: boolean;
  uploading?: boolean;
  progress?: int;
  removable?: boolean;
  removeLabel?: string;
  uploadingLabel?: string;
  placeholder?: string;
  onRemove?: () => void;
};

export function Thumbnail({
  label,
  children,
  src = "",
  onLoad,
  onError,
  size = "md",
  loading = false,
  empty = false,
  uploading = false,
  progress = 0,
  removable = false,
  removeLabel = "Remove",
  uploadingLabel = "Uploading",
  placeholder = "",
  onRemove,
}: ThumbnailProps) {
  const pct = clamp(progress, 0, 100);
  return (
    <View
      role="group"
      aria-label={label}
      className={`tth tth-${size} ${uploading ? "tth-uploading" : "tth-idle"}`}
    >
      <View className="tth-image" style={{ display: loading || empty ? "none" : "flex" }}>
        <Image
          src={src}
          alt=""
          className="tth-picture"
          fit="cover"
          loading="lazy"
          onLoad={() => onLoad && onLoad()}
          onError={() => onError && onError()}
        />
        {children}
      </View>
      <View
        aria-hidden={true}
        className="tth-placeholder"
        style={{ display: empty && !loading ? "flex" : "none" }}
      >
        {placeholder === "" && <Icon name="tabler:photo" />}
        {placeholder !== "" && <Text className="tth-placeholder-text">{placeholder}</Text>}
      </View>
      <View
        aria-hidden={true}
        className="tth-skeleton"
        style={{ display: loading ? "flex" : "none" }}
      >
        <Skeleton shape="rect" />
      </View>
      {uploading && (
        <View
          role="status"
          aria-live="polite"
          aria-label={`${uploadingLabel} ${pct}%`}
          className="tth-upload"
        >
          <Text className="tth-upload-text">{`${pct}%`}</Text>
        </View>
      )}
      {removable && (
        <View
          role="button"
          tabIndex={0}
          aria-label={removeLabel}
          className="tth-remove"
          onClick={() => onRemove && onRemove()}
        >
          <Text aria-hidden={true} className="tth-remove-text">×</Text>
        </View>
      )}
    </View>
  );
}
