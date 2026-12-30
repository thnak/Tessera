// SPDX-License-Identifier: MIT

// The files gallery page (`--page files`): Dropzone and FileInput with the drop and the file dialog
// they bring with them (docs/specs/components/Dropzone.md, FileInput.md). The page keeps only the
// names; `gallery_files_runtime` drives it with injected drops and scripted dialogs.

import { useState } from "tessera";
import { Dropzone } from "./Dropzone";
import { FileInput } from "./FileInput";

export function FilesPage() {
  const [added, setAdded] = useState<string>("none");
  const [refused, setRefused] = useState<int>(0);
  const [resume, setResume] = useState<string>("");

  return (
    <View className="g-page">
      <Text className="g-title">Dropzone</Text>
      <Dropzone
        label="Add photos"
        description="PNG or JPEG"
        accept="png,jpg,jpeg"
        onFile={(path: string, name: string, index: int, count: int) => {
          if (index === 0) {
            setRefused(0);
          }
          setAdded((all) => (index === 0 ? name : all + ", " + name));
        }}
        onFilesRejected={(count: int) => setRefused(count)}
      />
      <Text className="g-note">{"Added: " + added}</Text>
      <Text className="g-note">Refused {refused}</Text>
      <Dropzone label="Too large" error="Each file must be under 2 MB" />
      <Dropzone label="Locked" disabled={true} />
      <Text className="g-title">FileInput</Text>
      <FileInput
        label="Resume"
        description="PDF only"
        accept="pdf"
        fileName={resume}
        onFile={(path: string, name: string, index: int, count: int) => setResume(name)}
        onClear={() => setResume("")}
      />
    </View>
  );
}
