// SPDX-License-Identifier: MIT

// A photo viewer (issue #1861): the photo sits in a `zoomable` Scroll, so pinch and double tap zoom
// about the fingers and a drag pans, with no code here. Swiping the caption strip, or the two
// buttons (a gesture needs a keyboard equivalent), changes the photo. The swipe sits on the strip,
// not on the photo, because a swipe over a zoomed photo is a pan. The "photos" are coloured blocks
// so the sample needs no asset pipeline.

import { useState } from "tessera";
import "./photo-viewer.css";

export function PhotoViewer() {
  const [index, setIndex] = useState<int>(0);

  return (
    <View className="viewer">
      <Scroll className="stage" zoomable={true} maxZoom={4}>
        <View className={index === 0 ? "photo aurora" : index === 1 ? "photo sunset" : "photo harbor"} />
      </Scroll>
      <View
        className="strip"
        onSwipe={(e) => {
          if (e.phase === "ended" && e.velocityX < 0 && index < 2) {
            setIndex(index + 1);
          }
          if (e.phase === "ended" && e.velocityX > 0 && index > 0) {
            setIndex(index - 1);
          }
        }}
      >
        <Button
          className="step"
          onClick={() => {
            if (index > 0) {
              setIndex(index - 1);
            }
          }}
        >
          Previous
        </Button>
        <Text className="caption">
          {index === 0 ? "Aurora" : index === 1 ? "Sunset" : "Harbor"}
        </Text>
        <Button
          className="step"
          onClick={() => {
            if (index < 2) {
              setIndex(index + 1);
            }
          }}
        >
          Next
        </Button>
      </View>
    </View>
  );
}
