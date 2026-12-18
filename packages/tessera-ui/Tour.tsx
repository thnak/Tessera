// SPDX-License-Identifier: MIT

// `Tour`, the guided spotlight walkthrough of the Instrument library (ADR-064 tier 6, issue #1616,
// docs/specs/components/Tour.md): a modal `<Overlay>` whose callout anchors to the current step's
// target by stable element id (`anchorId`), with an anchor ring around the target and a modal scrim
// cut out around it. The steps are a record list (`TourStepRec`: `target`, `title`, `body`), read by
// the clamped 1-based `step` position (ADR-134); an out-of-range read is the zero record. The host
// owns focus trapping, inert background and Escape dismissal; the caller owns `open` and `step` and
// sets them from `onClose` and `onStep`. A target that is gone centres the callout (`anchorFallback`
// "center") rather than closing the tour. Controls are named Buttons: Previous on steps after the
// first, Next before the last, Finish on the last and Skip always (FR3/FR4).
//
// Accessibility: the callout is a `dialog` named by `label` with the step title as a heading; the
// step count is text and announced politely through `useAnnounce` on each step change.
// Parts: `ttour-root`, `ttour`, `ttour-title`, `ttour-body`, `ttour-count`, `ttour-controls` and the
// host's `tessera-overlay-ring` / `tessera-overlay-scrim` decorations, from `tour.css`.

import { length, useAnnounce } from "tessera";
import { Button } from "./Button";

export type TourStepRec = { target: string; title: string; body: string };

export type TourProps = {
  label: string;
  open: boolean;
  steps: TourStepRec[];
  step?: int;
  onStep?: (step: int) => void;
  onClose?: () => void;
  previousLabel?: string;
  nextLabel?: string;
  skipLabel?: string;
  finishLabel?: string;
};

export function Tour({
  label,
  open,
  steps,
  step = 1,
  onStep,
  onClose,
  previousLabel = "Previous",
  nextLabel = "Next",
  skipLabel = "Skip",
  finishLabel = "Finish",
}: TourProps) {
  const count = length(steps);
  const current = step < 1 ? 1 : step > count ? count : step;
  const index = current > 1 ? current - 1 : 0;
  const stepText = `${current} of ${count}`;
  useAnnounce({ message: open && count > 0 ? stepText : "", channel: "polite" });
  return (
    <View className="ttour-root">
      <Overlay
        open={open && count > 0}
        anchorId={steps[index].target}
        anchorFallback="center"
        layer="modal"
        side="bottom"
        align="center"
        gap={12}
        focus="content"
        ring
        cutout
        spotlightPadding={4}
        ringWidth={2}
        dismissOnEscape={true}
        dismissOnOutside={false}
        id="tour"
        onDismiss={() => {
          onClose && onClose();
        }}
      >
        <View role="dialog" aria-label={label} className="ttour">
          <View role="heading" aria-level={2} className="ttour-title">
            <Text>{steps[index].title}</Text>
          </View>
          <Text className="ttour-body">{steps[index].body}</Text>
          <Text className="ttour-count" aria-live="polite">{stepText}</Text>
          <View className="ttour-controls">
            {current > 1 && (
              <Button
                label={previousLabel}
                variant="secondary"
                onPress={() => {
                  onStep && onStep(current > 1 ? current - 1 : 1);
                }}
              >
                <Text>{previousLabel}</Text>
              </Button>
            )}
            {current < count && (
              <Button
                label={nextLabel}
                onPress={() => {
                  onStep && onStep(current < count ? current + 1 : count);
                }}
              >
                <Text>{nextLabel}</Text>
              </Button>
            )}
            {current >= count && (
              <Button
                label={finishLabel}
                onPress={() => {
                  onClose && onClose();
                }}
              >
                <Text>{finishLabel}</Text>
              </Button>
            )}
            <Button
              label={skipLabel}
              variant="secondary"
              onPress={() => {
                onClose && onClose();
              }}
            >
              <Text>{skipLabel}</Text>
            </Button>
          </View>
        </View>
      </Overlay>
    </View>
  );
}
