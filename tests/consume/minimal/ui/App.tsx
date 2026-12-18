// SPDX-License-Identifier: MIT
//
// The minimal consumer UI: no hooks, no custom C++, just enough TSX for tessera_add_app to run
// tessera_codegen over the import graph and compile the generated base.
import "./app.css";

export function App() {
  return <View className="app"><Text className="app-title">Consume Minimal</Text></View>;
}
