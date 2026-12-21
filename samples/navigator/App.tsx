// SPDX-License-Identifier: MIT

// A small photo gallery that shows what a view transition can do (ADR-152, ADR-139):
//
//   * list -> detail: the thumbnail grows into the banner and the title into the headline
//     (shared elements, `viewTransitionName`), under a crossfade of the screens;
//   * detail -> detail: the "Next" thumbnail at the bottom becomes the next screen's banner
//     (image to image) while its caption becomes the headline (text to text);
//   * back: the same elements shrink to where they came from.
//
// "Next" replaces the detail screen and "Back" pops, so browsing any number of photos keeps the
// history at two entries. Pushing on every click filled the navigation stack (64 entries) and every
// later navigation was refused with CapacityExceeded: the page stopped answering clicks.
//
// `<Navigator>` sets the policy of the window; the names are pairs the transition matches by itself.
// The "images" are colored blocks so the sample needs no asset pipeline.

import { Routes, Route, useNavigate } from "react-router-dom";

export function App() {
  const navigate = useNavigate();

  return (
    <View className="shell">
      <Navigator effect="crossfade" duration="slow" easing="ease-in-out">
        <Routes>
          <Route
            path="/"
            element={
              <View className="screen gallery">
                <Text className="heading">Photos</Text>
              <View className="card" onClick={() => navigate("/a")}>
                <View className="thumb thumb-a" viewTransitionName="photo-a" />
                <View className="meta">
                  <Text className="name" viewTransitionName="title-a">Aurora</Text>
                  <Text className="sub">green and teal</Text>
                </View>
              </View>
              <View className="card" onClick={() => navigate("/b")}>
                <View className="thumb thumb-b" viewTransitionName="photo-b" />
                <View className="meta">
                  <Text className="name" viewTransitionName="title-b">Sunset</Text>
                  <Text className="sub">orange and rose</Text>
                </View>
              </View>
              <View className="card" onClick={() => navigate("/c")}>
                <View className="thumb thumb-c" viewTransitionName="photo-c" />
                <View className="meta">
                  <Text className="name" viewTransitionName="title-c">Harbor</Text>
                  <Text className="sub">blue and slate</Text>
                </View>
              </View>
              </View>
            }
          />
          <Route
            path="/a"
            element={
              <View className="screen detail">
                <View className="banner thumb-a" viewTransitionName="photo-a" />
                <Text className="headline" viewTransitionName="title-a">Aurora</Text>
                <Text className="body">Shared elements: the banner is the thumbnail from the list, the headline is its title.</Text>
                <View className="actions">
                  <Button className="back" onClick={() => navigate(-1)}>Back</Button>
                  <View className="next" onClick={() => navigate("/b", { replace: true })}>
                    <View className="chip thumb-b" viewTransitionName="photo-b" />
                    <Text className="nexttext">Next: Sunset</Text>
                  </View>
                </View>
              </View>
            }
          />
          <Route
            path="/b"
            element={
              <View className="screen detail">
                <View className="banner thumb-b" viewTransitionName="photo-b" />
                <Text className="headline" viewTransitionName="title-b">Sunset</Text>
                <Text className="body">Shared elements: the banner is the thumbnail from the list, the headline is its title.</Text>
                <View className="actions">
                  <Button className="back" onClick={() => navigate(-1)}>Back</Button>
                  <View className="next" onClick={() => navigate("/c", { replace: true })}>
                    <View className="chip thumb-c" viewTransitionName="photo-c" />
                    <Text className="nexttext">Next: Harbor</Text>
                  </View>
                </View>
              </View>
            }
          />
          <Route
            path="/c"
            element={
              <View className="screen detail">
                <View className="banner thumb-c" viewTransitionName="photo-c" />
                <Text className="headline" viewTransitionName="title-c">Harbor</Text>
                <Text className="body">Shared elements: the banner is the thumbnail from the list, the headline is its title.</Text>
                <View className="actions">
                  <Button className="back" onClick={() => navigate(-1)}>Back</Button>
                  <View className="next" onClick={() => navigate("/a", { replace: true })}>
                    <View className="chip thumb-a" viewTransitionName="photo-a" />
                    <Text className="nexttext">Next: Aurora</Text>
                  </View>
                </View>
              </View>
            }
          />
        </Routes>
      </Navigator>
    </View>
  );
}
