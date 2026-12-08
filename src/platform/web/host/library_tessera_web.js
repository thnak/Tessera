// SPDX-License-Identifier: MIT
// Emscripten --js-library: the two imports the C++ web host calls (web_exports.cpp). They forward to
// the frame bridge the page installs on Module.tesseraBridge (tessera_web_host.js).
mergeInto(LibraryManager.library, {
  tessera_js_request_frame: function () {
    Module.tesseraBridge.requestFrame();
  },
  // 1 when the page requested a WebGPU device before instantiating the module (boot in
  // tessera_web_host.js). Node and a browser without WebGPU have none, and the app then draws nothing.
  tessera_js_has_gpu_device: function () {
    return Module.preinitializedWebGPUDevice ? 1 : 0;
  },
  // The Wasm shell back end's OpenUrl (issues #1123, #1483). noopener,noreferrer: the opened page
  // gets no window.opener and no referrer. With noopener the call always returns null, so a popup
  // blocked for lack of a user gesture cannot be told from a success; the hand-off is reported as
  // accepted. The scheme allow list is the same as `check_open_url` (shell_url.hpp): the C++ floor
  // runs first, and this mirrors it so a URL that reached this import some other way still cannot
  // open `javascript:`, `data:` or any unlisted scheme. Kept in lockstep with the shared list.
  tessera_js_open_url: function (urlPtr) {
    var url = UTF8ToString(urlPtr);
    var colon = url.indexOf(':');
    if (colon < 2) {
      return 0;
    }
    var scheme = url.substring(0, colon).toLowerCase();
    var allowed = ['https', 'http', 'mailto', 'tel'];
    if (allowed.indexOf(scheme) < 0) {
      return 0;
    }
    window.open(url, '_blank', 'noopener,noreferrer');
    return 1;
  },
  tessera_js_wake_after: function (milliseconds) {
    Module.tesseraBridge.wakeAfter(milliseconds);
  },
});
