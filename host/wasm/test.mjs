// SPDX-License-Identifier: GPL-3.0-or-later
// Each patch on stdin played by $WASM (build/engine.wasm; test.sh: its 64-bit twin): a line for native.c. --time: the render's share of real time too
import fs from "node:fs";
const mod = new WebAssembly.Module(fs.readFileSync(process.env.WASM || "build/engine.wasm"));
const e = new WebAssembly.Instance(mod, {}).exports, chord = [57, 61, 64, 69], mem = () => e.memory.buffer;
const L = Number(e.e_left()), R = Number(e.e_right());
const fresh = new Uint8Array(mem()).slice();              // each patch starts from the engine's first state
let ms = 0, secs = 0;
for (const p of fs.readFileSync(0, "utf8").split("\n").filter(Boolean)) {
  const d = fs.readFileSync(p);
  new Uint8Array(mem()).set(fresh);
  e.e_init();
  e.e_begin();
  for (let i = 0; i < d.length; i += 65536) {
    const c = d.subarray(i, i + 65536);
    new Uint8Array(mem(), Number(e.e_chunk()), c.length).set(c);
    e.e_feed(c.length);
  }
  const r = e.e_end();
  let h = 2166136261, pk = 0;
  for (let k = 0; !r && k < 172; k++) {
    if (k === 0 || k === 120) for (const n of chord) e.e_midi(k ? 0x80 : 0x90, n, 100);
    const t = performance.now();
    e.e_render(128);
    ms += performance.now() - t; secs += 128 / 44100;
    for (const at of [L, R]) {
      for (const v of new Uint32Array(mem(), at, 128)) h = Math.imul(h ^ v, 16777619);
      for (const v of new Float32Array(mem(), at, 128)) pk = Math.max(pk, Math.abs(v));
    }
  }
  console.log(`${r} ${(h >>> 0).toString(16).padStart(8, "0")} ${pk.toFixed(5)} ${p}`);
}
if (process.argv.includes("--time")) console.error(`render ${(ms / secs / 10).toFixed(2)} % of real time`);
