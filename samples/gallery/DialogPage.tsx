// SPDX-License-Identifier: MIT

// The dialog tag gallery page (issue #1052, ADR-059 group E, ADR-081): the lowercase `<dialog>`
// written as a controlled modal, lowered onto the library `Dialog`
// (docs/specs/jsx-intrinsics-v1/html-aliases.md section 3.8). The trigger is a plain View with
// `role="button"` and `onClick`, so the capture driver can activate it without the library Button
// behavior binding. `aria-label` becomes the Dialog title and `onClose` clears the open state; the
// page holds only that state, no appearance logic.

import { useState } from "tessera";
import { Dialog } from "./Dialog";

export function DialogPage() {
  const [dialogOpen, setDialogOpen] = useState<boolean>(false);
  return (
    <View className="g-page">
      <Text className="g-title">dialog</Text>
      <View
        role="button"
        tabIndex={0}
        aria-label="Delete project"
        className="tbtn tbtn-primary tbtn-md dialog-open"
        onClick={() => setDialogOpen(true)}
      >
        <Text>Delete project</Text>
      </View>
      <dialog
        open={dialogOpen}
        aria-label="Delete project?"
        onClose={() => setDialogOpen(false)}
      >
        <Text>All files in the project are removed.</Text>
        <Text className="g-note">This cannot be undone.</Text>
      </dialog>
    </View>
  );
}
