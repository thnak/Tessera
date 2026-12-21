// SPDX-License-Identifier: MIT

// A two-screen app whose route changes slide: `<Navigator>` (ADR-152) sets the transition policy
// of the window, `<Routes>` shows the screen of the active route, and a button calls `navigate`.

import { Routes, Route, useNavigate } from "react-router-dom";

export function App() {
  const navigate = useNavigate();

  return (
    <View className="shell">
      <Navigator effect="slide" duration="slow" easing="ease-in-out">
        <Routes>
          <Route
            path="/"
            element={
              <View className="screen home">
                <Text className="title">Home</Text>
                <Button className="go" onClick={() => navigate("/about")}>Go to About</Button>
              </View>
            }
          />
          <Route
            path="/about"
            element={
              <View className="screen about">
                <Text className="title">About</Text>
                <Button className="go" onClick={() => navigate("/")}>Back to Home</Button>
              </View>
            }
          />
        </Routes>
      </Navigator>
    </View>
  );
}
