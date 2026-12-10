// each build is its own pair of files, named by content, so a cached page never meets a newer module
(() => {
  // threads need shared memory, which browsers only give a page served with the two isolation headers
  const threads = self.crossOriginIsolated && typeof SharedArrayBuffer !== "undefined";
  const base = new URL(threads ? "assets/prowalk-mt-MT_HASH" : "assets/prowalk-ST_HASH", document.baseURI).href;
  // emcc wrote "index.wasm" into the script, and the audio worklet asks for the script by name
  Module.locateFile = f => base + (f.endsWith(".wasm") ? ".wasm" : ".js");
  const s = document.createElement("script");
  s.src = Module.mainScriptUrlOrBlob = base + ".js"; // workers load it too
  s.onerror = () => { document.getElementById("status").textContent = "could not load the game"; };
  document.body.appendChild(s);
})();
