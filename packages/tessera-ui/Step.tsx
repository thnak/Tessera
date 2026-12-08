// SPDX-License-Identifier: MIT

// `Step`, one step of `Stepper` (V1 widget set). `label` is the title, `description` an optional
// second line, `state` is `upcoming` (default), `current`, `done` or `error`, and `marker` is the
// text inside the circle for an `upcoming` or `current` step (usually its number); a `done` step
// shows a check and an `error` step an exclamation mark instead. `last` hides the connecting line
// after the final step. Parts: `tstep`, `tstep-rail`, `tstep-marker`, `tstep-line`, `tstep-text`,
// `tstep-title`, `tstep-desc`, from `stepper.css`; `tstep-<state>` carries the state.
//
// Accessibility: a `listitem` named "<label>, <state>" (so "Payment, current"), with
// `aria-current="step"` on the current step and "false" otherwise. The marker glyph and the line are
// decorative (`aria-hidden`). A Step is not interactive.

export type StepProps = {
  label: string;
  description?: string;
  state?: string;
  marker?: string;
  last?: boolean;
};

export function Step({
  label,
  description = "",
  state = "upcoming",
  marker = "",
  last = false,
}: StepProps) {
  return (
    <View
      role="listitem"
      aria-label={`${label}, ${state}`}
      aria-current={state === "current" ? "step" : "false"}
      className={`tstep tstep-${state} ${last ? "tstep-last" : "tstep-more"}`}
    >
      <View role="presentation" aria-hidden={true} className="tstep-rail">
        <View className="tstep-marker">
          <Text>{state === "done" ? "✓" : state === "error" ? "!" : marker}</Text>
        </View>
        <View className="tstep-line"></View>
      </View>
      <View className="tstep-text">
        <Text className="tstep-title">{label}</Text>
        {description !== "" && <Text className="tstep-desc">{description}</Text>}
      </View>
    </View>
  );
}
