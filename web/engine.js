// SPDX-License-Identifier: GPL-3.0-or-later
/* SurgeFM's own engine in the browser (engine_wasm.js, built by host/wasm/build.sh from app/dsp): a patch's preview
 * without an FM-1, and MIDI played through it. Loaded at the first sound, from a click (browsers want one).
 *   const s = new SurgeSynth(); await s.start();
 *   await s.load(bytes)                 a .fxp's bytes; an Error says why not
 *   s.preview([69], 1.5)                notes held so long, from now (or from when the patch is in)
 *   s.edits([[id, bits, flags, dt]])    the web editor's edits, to the patch loaded (app/edit.h ed_set)
 *   s.midi([0x90, 60, 100]); s.off(); s.volume(0.7)
 * It runs in an AudioWorklet; where there is none (a page not on https or localhost), in a ScriptProcessor. */
"use strict";

/* the engine around its WebAssembly instance: used here and, as text, in the worklet */
class SurgeCore {
  constructor(instance) {
    this.e = instance.exports;
    this.keys = [];                                       /* a preview's notes sounding, and the frames left to them */
    this.left = 0;
    this.e.e_init();
  }
  load(b) {                                               /* 0 loading, 1 not a Surge patch, 2 it needs an audio input */
    const e = this.e, max = 65536;
    this.keys = [];
    e.e_begin();
    for (let i = 0; i < b.length; i += max) {
      const c = b.subarray(i, i + max);
      new Uint8Array(e.memory.buffer, e.e_chunk(), c.length).set(c);
      e.e_feed(c.length);
    }
    return e.e_end();
  }
  release() {
    for (const k of this.keys) this.e.e_midi(0x80, k, 0);
    this.keys = [];
  }
  preview(keys, secs) {
    this.release();
    this.keys = keys.slice();
    this.left = Math.round(secs * 44100);
    for (const k of keys) this.e.e_midi(0x90, k, 100);
  }
  midi(m) { this.e.e_midi(m[0], m[1] || 0, m[2] || 0); }
  off() { this.keys = []; this.e.e_off(); }
  render(L, R) {
    const e = this.e, n = L.length;
    e.e_render(n);
    L.set(new Float32Array(e.memory.buffer, e.e_left(), n));
    R.set(new Float32Array(e.memory.buffer, e.e_right(), n));
    if (this.keys.length && (this.left -= n) <= 0) this.release();
  }
  message(d) {                                            /* what the page posts; a load's answer */
    if (d.load) return { id: d.id, status: this.load(d.load) };
    if (d.preview) this.preview(d.preview, d.secs);
    if (d.midi) this.midi(d.midi);
    if (d.off) this.off();
    if (d.edits) for (const x of d.edits) this.e.e_edit(x[0], x[1], x[2], x[3]);
    return null;
  }
}

const WORKLET = `${SurgeCore.toString()}
registerProcessor("surgefm", class extends AudioWorkletProcessor {
  constructor(o) {
    super();
    this.core = new SurgeCore(new WebAssembly.Instance(new WebAssembly.Module(o.processorOptions.wasm), {}));
    this.port.onmessage = (ev) => { const a = this.core.message(ev.data); if (a) this.port.postMessage(a); };
  }
  process(_, out) {
    const o = out[0];
    this.core.render(o[0], o[1] || new Float32Array(o[0].length));
    return true;
  }
});`;

class SurgeSynth {
  constructor() {
    this.ctx = null;
    this.ready = null;
    this.waiting = new Map();
    this.id = 0;
    this.vol = 0.7;
  }
  /* call it from a click: the browser lets the sound start only then */
  start() {
    if (!this.ctx) {
      const AC = window.AudioContext || window.webkitAudioContext;
      if (!AC) return Promise.reject(new Error("this browser has no Web Audio"));
      if (navigator.audioSession) try { navigator.audioSession.type = "playback"; } catch (e) { /* (iOS: heard with the mute switch on) */ }
      try { this.ctx = new AC({ sampleRate: 44100, latencyHint: "interactive" }); } catch (e) {
        return Promise.reject(new Error("this browser cannot play at 44.1 kHz"));
      }
      this.gain = this.ctx.createGain();
      this.gain.gain.value = this.vol;
      this.gain.connect(this.ctx.destination);
      this.ready = this.build().catch((e) => { this.ctx.close(); this.ctx = null; throw e; });
    }
    if (this.ctx.state !== "running") this.ctx.resume();
    return this.ready;
  }
  async build() {
    if (typeof ENGINE_WASM === "undefined")
      await new Promise((ok, fail) => {
        const s = document.createElement("script");
        s.src = "engine_wasm.js";
        s.onload = ok;
        s.onerror = () => { s.remove(); fail(new Error("the engine did not download")); };
        document.head.append(s);
      });
    const t = atob(ENGINE_WASM), wasm = new Uint8Array(t.length);
    for (let i = 0; i < t.length; i++) wasm[i] = t.charCodeAt(i);
    if (this.ctx.audioWorklet)
      try {
        const url = URL.createObjectURL(new Blob([WORKLET], { type: "text/javascript" }));
        await this.ctx.audioWorklet.addModule(url);
        URL.revokeObjectURL(url);
        const n = new AudioWorkletNode(this.ctx, "surgefm",
          { numberOfInputs: 0, outputChannelCount: [2], processorOptions: { wasm } });
        n.port.onmessage = (ev) => this.answer(ev.data);
        n.onprocessorerror = () => this.broken();
        this.post = (d) => n.port.postMessage(d);
        n.connect(this.gain);
        this.node = n;
        this.kind = "worklet";
        return;
      } catch (e) { /* (a page opened as a file may not load one) */ }
    const core = new SurgeCore((await WebAssembly.instantiate(wasm, {})).instance);
    const n = this.ctx.createScriptProcessor(1024, 0, 2);
    n.onaudioprocess = (ev) => core.render(ev.outputBuffer.getChannelData(0), ev.outputBuffer.getChannelData(1));
    this.post = (d) => { const a = core.message(d); if (a) this.answer(a); };
    n.connect(this.gain);
    this.node = n;
    this.kind = "script";
  }
  answer(a) {
    const w = this.waiting.get(a.id);
    this.waiting.delete(a.id);
    if (w) w(a.status);
  }
  broken() {                                              /* the engine stopped: the next start builds it again */
    for (const w of this.waiting.values()) w(-1);
    this.waiting.clear();
    if (this.ctx) this.ctx.close();
    this.ctx = null;
  }
  async load(bytes) {
    await this.ready;
    const id = ++this.id;
    const st = await new Promise((ok) => {
      this.waiting.set(id, ok);
      this.post({ load: bytes, id });
    });
    if (st) throw new Error(st === 2 ? "it needs an audio input" : st === 1 ? "not a Surge patch" : "the engine stopped: try again");
  }
  preview(keys, secs) { if (this.ctx) this.post({ preview: keys, secs }); }
  midi(m) { if (this.running()) this.post({ midi: Array.from(m) }); }
  off() { if (this.ctx && this.post) this.post({ off: 1 }); }
  edits(list) { if (this.ctx && this.post) this.post({ edits: list }); }   /* the editor's: [number, bits, flags, deform type] */
  volume(v) { this.vol = v; if (this.ctx) this.gain.gain.setTargetAtTime(v, this.ctx.currentTime, 0.02); }
  running() { return !!(this.ctx && this.node && this.ctx.state === "running"); }
}
