// SPDX-License-Identifier: MIT
// Tokens and the page base load before any component sheet.
import "./generated/tokens.css";
import "./styles/base.css";
import "./styles/material.css";
import { App } from "./App";

// Port entry: the browser-only createRoot bootstrap was dropped for the Tessera port; tsconfig still
// includes this file, so it exposes the root component as a plain function.
export function Main() {
  return <App />;
}
