// SPDX-License-Identifier: MIT

// The Markdown gallery page (docs/specs/components/Markdown.md): one document through the `Markdown`
// intrinsic, covering its block and inline kinds, so the runtime binding and markdown.css have a
// picture. The source is a literal: the page is static.

export function MarkdownPage() {
  return (
    <View className="g-page">
      <Text className="g-title">Markdown</Text>
      <Markdown
        label="Release notes"
        source={"# Release notes\n\nText with **bold**, *emphasis*, `code` and a [link](https://example.com).\n\n## Changes\n\n- Faster layout\n- Smaller binaries\n  - on Linux\n\n1. Build\n2. Test\n\n- [x] Specs\n- [ ] Release\n\n> Quoted text keeps its own block.\n\n```cpp\nint main() { return 0; }\n```\n\n| Part | State |\n| --- | --- |\n| Parser | done |\n| Binding | done |\n\n---\n\nThe end."}
      />
    </View>
  );
}
