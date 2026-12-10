// the host takes only images, so the build ships as one lossless PNG (tools/pngpack.py): [count][lengths][js][wasm]
(async () => {
  try {
    // threads need shared memory, which browsers only give a page served with the two isolation headers
    const threads = self.crossOriginIsolated && typeof SharedArrayBuffer !== "undefined";
    const url = threads ? "assets/prowalk-mt.png?v=PACK_MT_VERSION" : "assets/prowalk.png?v=PACK_VERSION";
    const png = new Uint8Array(await (await fetch(url)).arrayBuffer());
    const dv = new DataView(png.buffer);
    let w = 0, idat = [];
    for (let p = 8; p < png.length;) {
      const n = dv.getUint32(p), kind = String.fromCharCode(...png.subarray(p + 4, p + 8));
      if (kind === "IHDR") w = dv.getUint32(p + 8);
      if (kind === "IDAT") idat.push(png.subarray(p + 8, p + 8 + n));
      p += 12 + n;
    }
    const raw = new Uint8Array(await new Response(new Blob(idat).stream().pipeThrough(new DecompressionStream("deflate"))).arrayBuffer());
    const data = new Uint8Array(raw.length / (w + 1) * w);
    for (let y = 0, o = 0; y * (w + 1) < raw.length; y++, o += w) data.set(raw.subarray(y * (w + 1) + 1, (y + 1) * (w + 1)), o);
    const hd = new DataView(data.buffer), count = hd.getUint32(0, true), parts = [];
    for (let i = 0, at = 4 + 4 * count; i < count; i++) { const n = hd.getUint32(4 + 4 * i, true); parts.push(data.subarray(at, at + n)); at += n; }
    // emcc 7 -O3 keeps only the instantiateWasm hook, not wasmBinary
    Module.instantiateWasm = (imports, done) => { WebAssembly.instantiate(parts[1], imports).then(r => done(r.instance, r.module)); return {}; };
    const s = document.createElement("script");
    s.src = Module.mainScriptUrlOrBlob = URL.createObjectURL(new Blob([parts[0]], { type: "text/javascript" })); // workers load it too
    const locate = Module.locateFile; // the audio worklet asks for the script by name
    Module.locateFile = (f, dir) => f.endsWith(".js") ? s.src : locate ? locate(f, dir) : dir + f;
    document.body.appendChild(s);
  } catch (e) {
    document.getElementById("status").textContent = "could not load the game: " + e;
  }
})();
