// SPDX-License-Identifier: MIT

// The content gallery page: inline text parts (Code, Kbd, Label, Citation, LineClamp), quoted and listed
// text (Blockquote, CodeBlock, MetadataList), time (Timestamp, Timer), pictures (Thumbnail, AspectRatio,
// AvatarGroup) and the two theme scopes (MediaTheme, SyntaxTheme). Timers are paused and dates absolute, so
// the page is static; the pictures are the sample banners (assets/images.manifest).

import { useState } from "tessera";
import { AspectRatio } from "./AspectRatio";
import { Avatar } from "./Avatar";
import { AvatarGroup } from "./AvatarGroup";
import { Badge } from "./Badge";
import { Blockquote } from "./Blockquote";
import { Citation } from "./Citation";
import { Code } from "./Code";
import { CodeBlock } from "./CodeBlock";
import { Kbd } from "./Kbd";
import { Label } from "./Label";
import { LineClamp } from "./LineClamp";
import { MediaTheme } from "./MediaTheme";
import { MetadataItem } from "./MetadataItem";
import { MetadataList } from "./MetadataList";
import { SyntaxTheme } from "./SyntaxTheme";
import { Thumbnail } from "./Thumbnail";
import { Timer } from "./Timer";
import { Timestamp } from "./Timestamp";

export function ContentPage() {
  const [copied, setCopied] = useState<bool>(false);
  const [follows, setFollows] = useState<int>(0);
  const [photo, setPhoto] = useState<bool>(true);
  return (
    <View className="g-page">
      <Text className="g-title">Code, Kbd, Label, Citation, LineClamp</Text>
      <View className="g-row">
        <Text>Call</Text>
        <Code label="build()" />
        <Text>or press</Text>
        <Kbd label="Ctrl" />
        <Kbd label="B" />
        <Label label="Project name" required={true} />
      </View>
      <View className="g-row">
        <Citation label="RFC 9110" number={1} onFollow={() => setFollows(follows + 1)} />
        <Citation label="Release notes" onFollow={() => setFollows(follows + 1)} />
        <Citation label="Withdrawn" disabled={true} onFollow={() => setFollows(follows + 1)} />
        <Text className="g-note">Followed {follows}</Text>
      </View>
      <LineClamp
        lines={2}
        text="A clamped paragraph keeps its full text for assistive technology and draws only the first lines: the rest of this sentence is long enough that two lines of a narrow page cannot hold it, so the second line ends with an ellipsis."
      />
      <Text className="g-title">Blockquote, MetadataList</Text>
      <Blockquote attribution="Ada Lovelace">
        <Text>That brain of mine is something more than merely mortal.</Text>
      </Blockquote>
      <View className="g-columns">
        <MetadataList title="Release">
          <MetadataItem label="Version"><Text>1.4.0</Text></MetadataItem>
          <MetadataItem label="Channel"><Badge label="Stable" tone="success" /></MetadataItem>
        </MetadataList>
        <MetadataList title="Build" collapsible={true} defaultOpen={false}>
          <MetadataItem label="Commit"><Text>23f0dfb</Text></MetadataItem>
        </MetadataList>
      </View>
      <Text className="g-title">CodeBlock, SyntaxTheme</Text>
      <CodeBlock
        label="Example"
        title="main.cpp"
        language="C++"
        lines={["int main() {", "    return run();", "}"]}
        highlightFrom={2}
        highlightTo={2}
        copied={copied}
        onCopy={() => setCopied(true)}
      />
      <View className="g-columns">
        <SyntaxTheme scheme="light">
          <View className="g-syntax">
            <Text className="g-syntax-keyword">return</Text>
            <Text className="g-syntax-string">"light"</Text>
          </View>
        </SyntaxTheme>
        <SyntaxTheme scheme="dark">
          <View className="g-syntax">
            <Text className="g-syntax-keyword">return</Text>
            <Text className="g-syntax-string">"dark"</Text>
          </View>
        </SyntaxTheme>
      </View>
      <Text className="g-title">Timestamp, Timer</Text>
      <View className="g-row">
        <Timestamp label="Created" date={20261208} time={1030} showTime={true} />
        <Timestamp label="Due" date={20261224} format="short" />
        <Timestamp
          label="Synced"
          date={20261208}
          format="iso"
          copyable={true}
          copied={copied}
          onCopy={() => setCopied(true)}
        />
        <Timestamp label="Archived" date={0} emptyLabel="Never" />
        <Timer label="Elapsed" elapsed={3725} showHours={true} />
        <Timer label="Lap" elapsed={75} />
      </View>
      <Text className="g-title">Thumbnail, AspectRatio, AvatarGroup, MediaTheme</Text>
      <View className="g-row">
        {photo && (
          <Thumbnail
            label="January"
            src="assets/banners/banner-01.png"
            removable={true}
            removeLabel="Remove January"
            onRemove={() => setPhoto(false)}
          />
        )}
        <Thumbnail label="June" src="assets/banners/banner-06.png" uploading={true} progress={40} />
        <Thumbnail label="Loading picture" loading={true} />
        <Thumbnail label="No picture" size="sm" empty={true} />
        <AvatarGroup label="Reviewers" overflow={3}>
          <Avatar label="Ada" initials="AL" />
          <Avatar label="Grace" initials="GH" />
        </AvatarGroup>
      </View>
      <View className="g-columns">
        <View>
          <AspectRatio ratio={3}>
            <Image
              src="assets/banners/banner-04.png"
              alt="April"
              fit="cover"
              className="g-media-image"
            />
          </AspectRatio>
          <MediaTheme scheme="dark"><Text className="g-media-caption">Dark scrim</Text></MediaTheme>
        </View>
        <View>
          <AspectRatio ratio={3}>
            <Image
              src="assets/banners/banner-09.png"
              alt="September"
              fit="cover"
              className="g-media-image"
            />
          </AspectRatio>
          <MediaTheme scheme="light">
            <Text className="g-media-caption">Light scrim</Text>
          </MediaTheme>
        </View>
      </View>
    </View>
  );
}
