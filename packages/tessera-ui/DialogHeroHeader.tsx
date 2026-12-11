// SPDX-License-Identifier: MIT

// `DialogHeroHeader`, the lab hero header of a Dialog (docs/specs/components/DialogHeroHeader.md):
// a media band (the Children slot: an `Image`, an illustration) above a title and an optional
// description, for the top of a Dialog body or a Drawer. It is plain content, not an overlay: place
// it as the first child of `<Dialog>` and pass the Dialog a title of its own (the Dialog's title
// names the region; this one is the visible hero heading, level `headingLevel`, default 3). Give
// the Dialog `flush` so this band bleeds to the box edges; its own padding still insets the media.
// `tone` is `plain` or `accent` (the band's background). The title and description are not drawn for an empty `title`.
// Parts: `tdhh`, `tdhh-<tone>`, `tdhh-media`, `tdhh-text`, `tdhh-title` and `tdhh-description`, from
// `dialogheroheader.css`.

import { Children } from "tessera";

export type DialogHeroHeaderProps = {
  title: string;
  description?: string;
  tone?: string;
  headingLevel?: int;
  children: Children;
};

export function DialogHeroHeader({
  title,
  description = "",
  tone = "plain",
  headingLevel = 3,
  children,
}: DialogHeroHeaderProps) {
  return (
    <View className={`tdhh tdhh-${tone}`}>
      <View className="tdhh-media">{children}</View>
      {title !== "" && (
        <View className="tdhh-text">
          <View role="heading" aria-level={headingLevel} className="tdhh-title">
            <Text>{title}</Text>
          </View>
          {description !== "" && <Text className="tdhh-description">{description}</Text>}
        </View>
      )}
    </View>
  );
}
