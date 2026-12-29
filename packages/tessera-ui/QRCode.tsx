// SPDX-License-Identifier: MIT

// `QRCode`, a QR symbol of a string (docs/specs/components/QRCode.md). `qrPath` is a built-in pure
// function: it encodes `value` at correction `level` (L, M, Q or H) and returns the dark modules as
// path data with the four-module quiet zone, which one `Path` draws.
// The symbol is dark on white in every theme, because scanners need that; `--tqr-ink` and
// `--tqr-paper` override the two colours. A value that no symbol holds shows `tooLongLabel`; an empty
// value shows an empty box. Parts: `tqr`, `tqr-code`, `tqr-message`, `tqr-<size>`, from `qrcode.css`.
//
// Accessibility: an `img` named by the required `label`. The label should say where the code leads
// ("Link to the release notes"); the encoded value is not exposed, it may be a secret.

export type QRCodeProps = {
  value: string;
  label: string;
  level?: string;
  size?: string;
  tooLongLabel?: string;
};

export function QRCode({
  value,
  label,
  level = "M",
  size = "md",
  tooLongLabel = "Too long for a QR code",
}: QRCodeProps) {
  const data = qrPath(value, level);
  const failed: bool = data === "" && value !== "";
  return (
    <View role="img" aria-label={label} className={`tqr tqr-${size}`}>
      <Path
        className="tqr-code"
        d={data}
        viewBox="0 0 1000 1000"
        fill="#000000"
        style={{ display: failed ? "none" : "flex" }}
      />
      <Text className="tqr-message" style={{ display: failed ? "flex" : "none" }}>
        {tooLongLabel}
      </Text>
    </View>
  );
}
