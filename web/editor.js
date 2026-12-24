// SPDX-License-Identifier: GPL-3.0-or-later
/* SurgeFM's editor (editor.html): the panel, the patch it edits, and the FM-1.
 * The patch lives in an engine of its own here (E, engine_wasm.js: host/wasm/engine.c). An edit is [number, bits, flags,
 * deform type] (app/edit.h ed_set): made here, sent to the FM-1 when the page is linked to it (the FM-1 plays this
 * patch), and to the engine that plays in the browser when that one is on. */
"use strict";
const $ = (id) => document.getElementById(id);
const esc = (s) => s.replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));
function log(t, bad) { $("log").textContent = t; $("log").className = bad ? "err" : ""; }

/* ================================================================ the patch: the engine's */
let E = null;
const K = {};
const KN = ("NP G_N S_N G_FX FX_N G_VOLUME G_SCENE G_SMODE G_SPLIT G_FXDIS G_POLY G_FXBY S_OCT S_PITCH S_PORTA S_OSC O_N " +
  "S_PMODE S_FMSW S_FMD S_DRIFT S_NCOL S_KROOT S_VOL S_PAN S_WIDTH S_SEND S_MIX MX_N S_PFG S_PBU S_PBD S_GAIN S_VEL S_FB S_FBC " +
  "S_BAL S_HP S_WS S_WSD S_FILT F_N S_F2O S_F2L S_ENV E_N S_LFO L_N MS_MAC MS_AEG MS_FEG MS_LFO MS_SLFO MS_N ED_MOD " +
  "ED_SEQ ED_MAC PF_EXT PF_DEACT PF_TS PIC_H O_KEYTRK O_RETRIG").split(" ");
const FM = { LIST: 9, ONOFF: 10, TSR: 16, TST: 17 };       /* par.h's formats the page itself tells apart */
const ED_LOOP = 16, ED_TRIG = 17, ED_DEL = 1, ED_MUTE = 2, ED_WT = 0x1C10;
const OT = { STRING: 9, TWIST: 10 }, LT_STEP = 7, FXT_AIRWIN = 14;

const mem = () => E.memory.buffer;
function str(p) { const m = new Uint8Array(mem()); let s = ""; while (m[p]) s += String.fromCharCode(m[p++]); return s; }
const cv = new DataView(new ArrayBuffer(4));
const f2b = (v) => { cv.setFloat32(0, v); return cv.getInt32(0); };
const b2f = (b) => { cv.setInt32(0, b); return cv.getFloat32(0); };
function info(id) {
  const a = new Float32Array(mem(), E.e_info(id), 9);
  return { lo: a[0], hi: a[1], fmt: a[2], n: a[3], step: a[4] === 1, mod: a[5] === 1, v: a[6], fl: a[7], dt: a[8] };
}
const val = (id) => info(id).v;
/* the FM-1's names and values are in capitals: as Surge writes them */
const KEEP = /^(EG|FX|FM|HP|LP|EQ|LPG|PD|FM2|FM3|AEG|FEG|F1|F2|MS|M1|M2|M3|LFO|SLFO|S-LFO|AT|OB-XD|K35|BP|N|AP|PK|RM|TX|SVF|LF|HF|BW|MEM|M1\/2|LR>MS>LR|LR>MS|MS>LR|CPU|2-OP)$/;
const nice = (s) => s.split(" ").map((w) => KEEP.test(w) ? w : w.replace(/[A-Z][A-Z']*/g, (x) => x[0] + x.slice(1).toLowerCase())).join(" ");
const UNIT = [[/ KHZ$/, " kHz"], [/ HZ$/, " Hz"], [/ DB$/, " dB"], [/ ST$/, " st"], [/ MS$/, " ms"], [/ S$/, " s"], [/ CT$/, " cents"], [/ OCT$/, " oct"], [/ TRIP$/, " triplet"], [/ DOT$/, " dotted"]];
function unit(s) { for (const [a, b] of UNIT) if (a.test(s)) return s.replace(a, b); return s; }
const name = (id) => nice(str(E.e_name(id)));
function text(id, v) { const i = info(id), t = str(E.e_text(id, v)); return i.fmt === FM.LIST || i.fmt === FM.ONOFF ? nice(t) : unit(t); }
function options(id) {                                    /* a list's choices the FM-1 plays: [value, text] */
  const i = info(id), o = [];
  for (let v = i.lo; v <= i.hi; v++) if (!E.e_hidden(id, v) || v === i.v) { const t = text(id, v); if (t && t !== "-" && t !== "?") o.push([v, t]); }
  return o;
}

function mods() {
  const r = [];
  for (let i = 0; i < E.e_nmod(); i++) {
    const a = new Int32Array(mem(), E.e_mod(i), 6);
    if (a[0] >= 0) r.push({ dst: a[0], src: a[1], ix: a[2], sc: a[3], mute: a[4], depth: b2f(a[5]) });
  }
  return r;
}
const modDt = (m) => m.src | m.ix << 6 | m.sc << 10;
function seq(sc, l) {
  const p = E.e_seq(sc, l), d = new DataView(mem(), p, 76);
  return { steps: Array.from(new Float32Array(mem(), p, 16)), a: d.getInt8(64), b: d.getInt8(65), trig: d.getUint32(68, true), hi: d.getUint16(72, true) };
}

function loadBytes(b) {                                   /* a .fxp into the patch: "" or why not */
  const max = 65536;
  E.e_begin();
  for (let i = 0; i < b.length; i += max) {
    const c = b.subarray(i, i + max);
    new Uint8Array(mem(), E.e_chunk(), c.length).set(c);
    E.e_feed(c.length);
  }
  const r = E.e_end();
  if (r) return r === 2 ? "it needs an audio input" : "not a Surge patch";
  E.e_settle();
  return "";
}
function fxp() {                                          /* the patch as a .fxp */
  const n = E.e_fxp(), out = new Uint8Array(n);
  if (!n) throw new Error("the patch is too big");
  for (let at = 0, g; at < n && (g = E.e_fxp_read(65536)); at += g) out.set(new Uint8Array(mem(), E.e_chunk(), g), at);
  return out;
}

/* ================================================================ edits, undo */
let gesture = null, undos = [], redos = [], dirty = false;

function stateOf(e) {                                     /* what edit e would change, as the edit that puts it back */
  const [id, , , dt] = e;
  if (id < K.NP) { const i = info(id); return [id, f2b(i.v), i.fl, i.dt]; }
  if (id >= K.ED_MAC) return [id, f2b(new Float32Array(mem(), E.e_macro(), 8)[id - K.ED_MAC]), E.e_bip() >> (id - K.ED_MAC) & 1, 0];
  if (id >= K.ED_SEQ) {
    const n = id - K.ED_SEQ, q = seq(n / 384 | 0, (n >> 5) % 12), k = n & 31;
    return k === ED_LOOP ? [id, 0, 0, q.a | q.b << 8] : k === ED_TRIG ? [id, q.trig | 0, 0, q.hi] : [id, f2b(q.steps[k]), 0, 0];
  }
  const m = mods().find((x) => x.dst === id - K.ED_MOD && x.src === (dt & 63) && x.ix === (dt >> 6 & 15) && (x.dst >= K.G_N || x.sc === dt >> 10));
  return m ? [id, f2b(m.depth), m.mute ? ED_MUTE : 0, modDt(m)] : [id, 0, ED_DEL, dt];
}
const same = (a, b) => a.every((x, i) => x === b[i]);
const keyOf = (e) => e[0] + (e[0] >= K.ED_MOD && e[0] < K.ED_SEQ ? ":" + e[3] : "");

function apply(e) {                                       /* made here, then there */
  if (e[2] === ED_DEL && e[0] >= K.ED_MOD && e[0] < K.ED_SEQ && stateOf(e)[2] === ED_DEL) return true;
  if (E.e_edit(...e)) return false;
  sendEdit(e);
  if (synthHas) synth.edits([e]);
  return true;
}
function deps(id) {                                       /* the parameters a type sets with it */
  const o = oscPar(id);
  if (o === 0) return [3, 4, 5, 6, 7, 8, 9].map((k) => id + k);
  if (id >= K.G_FX && id < K.G_N) {
    const k = (id - K.G_FX) % K.FX_N;
    if (k === 0) return Array.from({ length: 12 }, (_, j) => id + 1 + j);
    if (k === 1 && val(id - 1) === FXT_AIRWIN) return Array.from({ length: 11 }, (_, j) => id + 1 + j);
  }
  return [];
}
function oscPar(id) { const i = id >= K.G_N ? (id - K.G_N) % K.S_N - K.S_OSC : -1; return i >= 0 && i < 3 * K.O_N ? i % K.O_N : -1; }

function begin() { if (!gesture) gesture = new Map(); }
function end() {
  const g = gesture;
  gesture = null;
  if (!g) return;
  const items = [...g.values()].filter((x) => !same(x.was, x.is));
  if (items.length) { undos.push(items); if (undos.length > 200) undos.shift(); redos = []; }
  redraw();
}
function change(...es) {                                  /* edits, one gesture */
  const own = !gesture;
  begin();
  for (const e of es) {
    const list = [e, ...(e[0] < K.NP ? deps(e[0]) : []).map((id) => [id, 0, 0, 0])];
    const was = list.map(stateOf);
    if (same(was[0], e)) continue;
    if (!apply(e)) { log("The FM-1 cannot play that.", true); continue; }
    list.forEach((x, k) => {
      const key = keyOf(x), now = stateOf(x);
      if (gesture.has(key)) gesture.get(key).is = now; else gesture.set(key, { was: was[k], is: now });
    });
    dirty = true;
  }
  if (own) end();
  redraw();
}
function set(id, v, fl, dt) { const i = info(id); change([id, f2b(v), fl === undefined ? i.fl : fl, dt === undefined ? i.dt : dt]); }
function step(from, to, which) {
  const g = from.pop();
  if (!g) return;
  g.forEach((x) => apply(x[which]));
  to.push(g);
  dirty = true;
  redraw();
}
const undo = () => { end(); step(undos, redos, "was"); }, redo = () => { end(); step(redos, undos, "is"); };

/* a new oscillator type: Surge's own start values (each oscillator's init_default_values); String and Twist set theirs in
 * the firmware. value, or [value, flags, deform type]; HI, LO: the range's end, switched off */
const HI = "hi", LO = "lo";
const OSCDEF = {
  0: [0, .5, .5, 0, 0, .1, 1], 1: [0, 0, 1, LO, HI, .1, 1], 2: [[0, 1, 0], 0, 0, 0, 0, .1, 1], 3: [0, .5, LO, HI, [0, 0, 1], .1, 1],
  5: [0, 1, 0, 1, 0, 0, 0], 6: [0, 1, 0, 1, 0, 0, 0], 7: [0, 0, 0, LO, HI, .1, 1], 8: [.5, 0, 0, .5, 0, .2, 1], 11: [0, 0, 0, .5, 8, .2, 1]
};
function oscDefault(id) {                                 /* parameter id's [value, flags, deform type], null not one here */
  const k = oscPar(id) - 3, d = k >= 0 && k < 7 && OSCDEF[val(id - k - 3)];
  if (!d) return null;
  const x = d[k], i = info(id);
  return x === LO || x === HI ? [i[x], K.PF_DEACT, 0] : Array.isArray(x) ? x : [x, 0, 0];
}
function setType(id, v) {
  if (val(id) === v) return;
  begin();
  set(id, v);
  if (oscPar(id) === 0 && [2, 7].includes(v) && !new Int32Array(mem(), E.e_wt(sc(), view.osc), 3)[0]) table = link.on;
  if (oscPar(id) === 0) for (const p of deps(id)) { const d = oscDefault(p); if (d) set(p, ...d); }
  end();
}
function reset(id) {
  const d = oscDefault(id);
  if (d) set(id, d[0]); else set(id, E.e_def(id));
}

/* ================================================================ the view: which scene, oscillator, LFO, effect */
const view = { osc: 0, lfo: 0, fx: 0, src: 0, arm: false, filt: false };
const sc = () => val(K.G_SCENE) ? 1 : 0;
const S = (i) => K.G_N + sc() * K.S_N + i;
const osc = (k) => S(K.S_OSC + view.osc * K.O_N + k);
const lfo = (k) => S(K.S_LFO + view.lfo * K.L_N + k);
const filt = (f, k) => S(K.S_FILT + f * K.F_N + k);
const env = (e, k) => S(K.S_ENV + e * K.E_N + k);
const fx = (k) => K.G_FX + view.fx * K.FX_N + k;
const FXS = [[0, 1, 8, 9], [2, 3, 10, 11], [4, 5, 12, 13], [6, 7, 14, 15]];   /* Surge's slots, by row A B S G */
const sendPair = () => (view.fx >= 12 && view.fx < 14 ? 2 : 0);

const ctl = [], skin = $("skin");
let curMods = [], tipFor = null;
function el(tag, cls, x, y, w, h, html) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  e.style.left = x + "px"; e.style.top = y + "px";
  if (w) e.style.width = w + "px";
  if (h) e.style.height = h + "px";
  if (html !== undefined) e.innerHTML = html;
  if (tag === "button") e.type = "button";
  skin.append(e);
  return e;
}
const label = (t, x, y, c = "") => el("div", "t " + c, x, y, 0, 0, t);
let pending = 0;
function redraw() { if (!pending) pending = requestAnimationFrame(draw); }
function draw() {
  pending = 0;
  if (!E) return;
  curMods = mods();
  ctl.forEach((c) => c());
  if (tipFor) tipFor();
}

/* ---------------------------------------------------------------- a value dragged, turned, typed */
function clampTo(i, v) {
  v = Math.min(i.hi, Math.max(i.lo, v));
  if (i.step) return Math.round(v);
  if (i.fmt === FM.TSR || i.fmt === FM.TST) { const s = E.e_snap(v + .01); return s < i.lo ? E.e_snap(s + 1) : s; }
  return v;
}
function stepTo(id, v, d) {                               /* a choice the FM-1 plays, going d's way */
  const i = info(id);
  v = clampTo(i, v);
  while (i.step && v !== i.v && E.e_hidden(id, v)) { const w = v + (d < 0 ? -1 : 1); if (w < i.lo || w > i.hi) return i.v; v = w; }
  return v;
}
const isType = (id) => deps(id).length > 0;
function put(id, v) { if (isType(id)) setType(id, v); else set(id, v); }
const canMod = (id) => view.arm && info(id).mod && !(id < K.G_N && voiceSrc(view.src));
const voiceSrc = (s) => [1, 2, 3, K.MS_AEG, K.MS_FEG].includes(s) || (s >= K.MS_LFO && s < K.MS_LFO + 6) || (s >= K.MS_SLFO + 6 && s <= K.MS_SLFO + 11);
const routeTo = (id) => curMods.find((m) => m.dst === id && m.src === view.src && m.ix === 0 && (id >= K.G_N || m.sc === sc()));
const srcDt = () => view.src | sc() << 10;
function setDepth(id, d) {
  const i = info(id), r = i.hi - i.lo, m = routeTo(id);
  d = Math.min(r, Math.max(-r, d));
  change(Math.abs(d) < r * .0008 && !gesture ? [K.ED_MOD + id, 0, ED_DEL, srcDt()] : [K.ED_MOD + id, f2b(d), m && m.mute ? ED_MUTE : 0, srcDt()]);
}
/* el turns parameter id() along len pixels (or its depth from the source armed) */
function turn(e, id, len, vert) {
  let at = 0, from = 0, acc = 0, on = false, press = 0;
  const amount = () => { const m = canMod(id()) && routeTo(id()); return canMod(id()) ? (m ? m.depth : 0) : val(id()); };
  const go = (d, fine) => {                               /* d: of the whole range */
    const i = info(id()), r = i.hi - i.lo;
    acc += d * r * (fine ? .1 : 1);
    if (canMod(id())) setDepth(id(), from + acc);
    else { const v = stepTo(id(), from + acc, acc); if (v !== i.v) put(id(), v); }
  };
  e.addEventListener("pointerdown", (ev) => {
    if (ev.button || !E) return;
    e.setPointerCapture(ev.pointerId);
    on = true; acc = 0; from = amount(); at = vert ? -ev.clientY : ev.clientX;
    begin();
    tip(e, id);
    if (ev.pointerType === "touch") press = setTimeout(() => { on = false; end(); paramMenu(id(), ev.clientX, ev.clientY); }, 600);
  });
  e.addEventListener("pointermove", (ev) => {
    if (!on) return;
    const p = vert ? -ev.clientY : ev.clientX;
    if (Math.abs(p - at) > 3) clearTimeout(press);
    if (p === at) return;
    go((p - at) / (len * scale), ev.shiftKey);
    at = p;
  });
  const up = () => { clearTimeout(press); if (!on) return; on = false; const i = id(), m = canMod(i) && routeTo(i); if (m) { const r = info(i); if (Math.abs(m.depth) < (r.hi - r.lo) * .0008) change([K.ED_MOD + i, 0, ED_DEL, srcDt()]); } end(); untip(e); };
  e.addEventListener("pointerup", up);
  e.addEventListener("pointercancel", up);
  const nudge = (n, fine) => {
    const i = info(id()), d = n > 0 ? 1 : -1;
    if (canMod(id())) setDepth(id(), amount() + n * (i.hi - i.lo) * (fine ? .001 : .01));
    else if (i.step) put(id(), stepTo(id(), i.v + n, n));
    else if (i.fmt === FM.TSR || i.fmt === FM.TST) { let v = i.v; for (let k = 1; k < 60 && Math.abs(v - i.v) < .01; k++) v = clampTo(i, i.v + d * k * .1); set(id(), v); }
    else set(id(), clampTo(i, i.v + n * (i.hi - i.lo) * (fine ? .001 : .01)));
    tip(e, id);
  };
  e.addEventListener("wheel", (ev) => { ev.preventDefault(); if (!ev.deltaY && !ev.deltaX) return; nudge((ev.deltaY || ev.deltaX) > 0 ? -1 : 1, ev.shiftKey); }, { passive: false });
  e.addEventListener("dblclick", () => { if (canMod(id())) change([K.ED_MOD + id(), 0, ED_DEL, srcDt()]); else reset(id()); });
  e.addEventListener("contextmenu", (ev) => { ev.preventDefault(); on = false; end(); paramMenu(id(), ev.clientX, ev.clientY); });
  e.addEventListener("keydown", (ev) => {
    const n = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1, PageUp: 10, PageDown: -10 }[ev.key], i = info(id());
    if (n) nudge(n, ev.shiftKey);
    else if (ev.key === "Home") put(id(), clampTo(i, i.lo));
    else if (ev.key === "End") put(id(), clampTo(i, i.hi));
    else if (ev.key === "Delete" || ev.key === "Backspace") reset(id());
    else if (ev.key === "Enter") { const r = e.getBoundingClientRect(); paramMenu(id(), r.left, r.bottom); }
    else return;
    ev.preventDefault();
  });
  e.addEventListener("pointerenter", () => tip(e, id));
  e.addEventListener("pointerleave", () => { if (!on) untip(e); });
  e.addEventListener("focus", () => { if (e.matches(":focus-visible")) tip(e, id); });
  e.addEventListener("blur", () => untip(e));
  e.tabIndex = 0;
  e.setAttribute("role", "slider");
}
function aria(e, id, i) {
  e.setAttribute("aria-label", name(id));
  e.setAttribute("aria-valuemin", i.lo); e.setAttribute("aria-valuemax", i.hi); e.setAttribute("aria-valuenow", i.v);
  e.setAttribute("aria-valuetext", text(id, i.v));
}

/* the value beside the control */
function tip(e, id) {
  tipFor = () => {
    const p = id(), i = info(p), r = e.getBoundingClientRect(), t = $("tip"), ms = curMods.filter((m) => m.dst === p);
    let h = `${esc(name(p))}: ${esc(text(p, i.v))}` + (i.fl & K.PF_DEACT ? " (off)" : "");
    const m = canMod(p) ? [routeTo(p) || { src: view.src, depth: 0 }] : ms.slice(0, 4);
    for (const x of m) h += `<br><b>${esc(srcName(x.src))}</b> ${esc(unit(str(E.e_depth(p, x.depth))))}`;
    t.innerHTML = h;
    t.hidden = false;
    const w = t.offsetWidth, hh = t.offsetHeight;
    t.style.left = Math.max(4, Math.min(innerWidth - w - 4, r.left + r.width / 2 - w / 2)) + "px";
    t.style.top = (r.bottom + 4 + hh > innerHeight ? r.top - hh - 4 : r.bottom + 4) + "px";
    t._of = e;
  };
  tipFor();
}
function untip(e) { if ($("tip")._of === e) { $("tip").hidden = true; tipFor = null; } }

/* what was typed, in the units shown */
function parse(id, s) {
  const i = info(id), t = s.trim().toLowerCase(), x = parseFloat(t.replace(/^x/, "")), cur = str(E.e_text(id, i.v));
  if (i.fmt === FM.LIST) { const o = options(id).find((q) => q[1].toLowerCase().startsWith(t)); return o ? o[0] : NaN; }
  if (/^[a-g]#?-?\d+$/.test(t)) { const m = /^([a-g])(#?)(-?\d+)$/.exec(t); return "c d ef g a b".indexOf(m[1]) + (m[2] ? 1 : 0) + 12 * (Number(m[3]) + 1); }
  if (i.fmt === 5) return Math.log2(/m/.test(t) || (!/s/.test(t) && / MS$/.test(cur)) ? x / 1000 : x);
  if (i.fmt === 6) return 12 * Math.log2((/k/.test(t) ? x * 1000 : x) / 440);
  if (i.fmt === 11) return Math.log2(x);
  if (i.fmt === 8) return x <= -90 ? 0 : 2 ** (x / 18.0617997);
  if (i.fmt === 0 || i.fmt === 1 || i.fmt === 13) return x / 100;
  if (i.fmt === 15) return x / 10;
  if (i.fmt === FM.TSR || i.fmt === FM.TST) {
    const m = /^(\d+)\/(\d+)\s*([td]?)/.exec(t);
    if (!m) return NaN;
    const v = 1 + Math.log2(m[1] / m[2]) + (m[3] === "d" ? Math.log2(1.5) : m[3] === "t" ? Math.log2(2 / 3) : 0);
    return i.fmt === FM.TSR ? -v : v;
  }
  return x;
}

/* ---------------------------------------------------------------- menus */
function menu(x, y, items) {
  const m = $("menu"), back = document.activeElement;
  m.innerHTML = "";
  const close = (focus) => { if (m.hidden) return; m.hidden = true; document.removeEventListener("pointerdown", away, true); if (focus && back) back.focus(); };
  const away = (ev) => { if (!m.contains(ev.target)) close(); };
  for (const it of items) {
    if (it === "-") { m.append(document.createElement("hr")); continue; }
    if (it.h) { const d = document.createElement("div"); d.className = "h"; d.textContent = it.h; m.append(d); continue; }
    if (it.input !== undefined) {
      const n = document.createElement("input");
      n.type = "text"; n.value = it.input; n.setAttribute("aria-label", "Value");
      n.onkeydown = (ev) => { ev.stopPropagation(); if (ev.key === "Enter") { close(true); it.f(n.value); } else if (ev.key === "Escape") close(true); };
      m.append(n);
      setTimeout(() => n.select(), 0);
      continue;
    }
    const b = document.createElement("button");
    b.type = "button"; b.textContent = it.t; b.setAttribute("role", "menuitem");
    if (it.on) b.className = "on";
    b.onclick = () => { close(true); it.f(); };
    m.append(b);
  }
  m.hidden = false;
  m.scrollTop = 0;
  m.style.left = Math.max(4, Math.min(x, innerWidth - m.offsetWidth - 8)) + "px";
  m.style.top = Math.max(4, Math.min(y, innerHeight - m.offsetHeight - 8)) + "px";
  m.onkeydown = (ev) => {
    const bs = [...m.querySelectorAll("button")], k = bs.indexOf(document.activeElement);
    if (ev.key === "Escape") close(true);
    else if (ev.key === "ArrowDown" || ev.key === "ArrowUp") bs[(k + (ev.key === "ArrowDown" ? 1 : bs.length - 1) + (k < 0 && ev.key === "ArrowUp" ? 1 : 0)) % bs.length].focus();
    else return;
    ev.preventDefault();
    ev.stopPropagation();
  };
  document.addEventListener("pointerdown", away, true);
  if (!m.querySelector("input")) { const f = m.querySelector("button.on") || m.querySelector("button"); if (f) { f.focus({ preventScroll: true }); m.scrollTop = Math.max(0, f.offsetTop - m.clientHeight / 2); } }
}
const under = (e) => { const r = e.getBoundingClientRect(); return [r.left, r.bottom]; };
function listMenu(id, e) { menu(...under(e), options(id).map(([v, t]) => ({ t, on: v === val(id), f: () => put(id, v) }))); }

function paramMenu(id, x, y) {
  $("tip").hidden = true; tipFor = null;
  const i = info(id), it = [{ h: name(id) }];
  if (i.fmt === FM.LIST) options(id).forEach(([v, t]) => it.push({ t, on: v === i.v, f: () => put(id, v) }));
  else if (i.fmt !== FM.ONOFF) it.push({ input: text(id, i.v), f: (s) => { const v = parse(id, s); if (Number.isFinite(v)) put(id, stepTo(id, v, 1)); else log(`"${s}" is not a value for ${name(id)}.`, true); } });
  it.push({ t: "Reset to default", f: () => reset(id) });
  if (i.fmt === 11 || i.fmt === FM.TSR || (i.fmt === 5 && syncable(id)) || i.fmt === FM.TST) {
    const on = i.fl & K.PF_TS;
    it.push({ t: "Tempo sync", on, f: () => set(id, on ? i.v : E.e_snap(i.v), on ? i.fl & ~K.PF_TS : i.fl | K.PF_TS) });
  }
  if (i.fl & K.PF_DEACT) it.push({ t: "Switch on", f: () => set(id, i.v, i.fl & ~K.PF_DEACT) });
  else if (oscDefault(id) && (oscDefault(id)[1] & K.PF_DEACT)) it.push({ t: "Switch off", f: () => set(id, i.v, i.fl | K.PF_DEACT) });
  const ms = curMods.filter((m) => m.dst === id);
  if (ms.length) {
    it.push("-", { h: "Modulation" });
    for (const m of ms) {
      const t = `${srcName(m.src)} ${unit(str(E.e_depth(id, m.depth)))}`, bits = f2b(m.depth);
      it.push({ t: (m.mute ? "Unmute " : "Mute ") + t, f: () => change([K.ED_MOD + id, bits, m.mute ? 0 : ED_MUTE, modDt(m)]) });
      it.push({ t: "Clear " + t, f: () => change([K.ED_MOD + id, 0, ED_DEL, modDt(m)]) });
    }
  }
  menu(x, y, it);
}
const syncable = (id) => id >= K.G_N ? (id - K.G_N) % K.S_N >= K.S_ENV || (id - K.G_N) % K.S_N === K.S_PORTA : true;

/* ---------------------------------------------------------------- the controls */
const LINES = { "": ["#000", "#0000004d"], w: ["#fff", "#ffffff66"] };
/* a slider: h 140 x 26 with its name, v 20 x 72; o.w: on a dark panel, o.name, o.hide(): not there now */
function slider(id, x, y, o = {}) {
  const v = o.v, e = el("div", "sl", x, y, v ? 20 : 140, v ? 74 : o.h || 24), L = v ? 56 : 122;
  e.innerHTML = v
    ? `<svg width="20" height="74"><polygon class="wd"/><path class="ln" d="M10 5V69M6 9H14M6 65H14" fill="none"/><path class="ct" d="M7 37H13"/><rect class="mb" x="8.5" width="3" fill="#2e86fe"/><g class="h"><rect class="hd" x="4" y="-7.5" width="12" height="15" rx="4"/><path class="hl" d="M6 0H14"/></g><rect class="mh" x="5" y="-5" width="10" height="10" rx="4"/></svg>`
    : `<svg width="140" height="24"><polygon class="wd"/><path class="ln" d="M5 17H135M9 13V21M131 13V21" fill="none"/><path class="ct" d="M70 14V20"/><rect class="mb" y="15.5" height="3" fill="#2e86fe"/><text x="134" y="9" text-anchor="end"></text><g class="h"><rect class="hd" x="-8.5" y="11" width="17" height="12" rx="4"/><path class="hl" d="M0 13V21"/></g><rect class="mh" x="-5" y="12" width="10" height="10" rx="4"/></svg>`;
  const q = (s) => e.querySelector(s), wd = q(".wd"), ln = q(".ln"), ct = q(".ct"), mb = q(".mb"), h = q(".h"), mh = q(".mh"), tx = q("text");
  const pos = (t) => v ? 65 - t * L : 9 + t * L;
  turn(e, id, L, v);
  ctl.push(() => {
    const hide = o.hide && o.hide();
    e.hidden = !!hide;
    if (hide) return;
    const p = id(), i = info(p), r = i.hi - i.lo || 1, t = Math.min(1, Math.max(0, (i.v - i.lo) / r)), bi = i.lo === -i.hi;
    const ms = curMods.filter((m) => m.dst === p), mine = view.src && routeTo(p), col = mine ? ["#1237c9", "#2e86ffcc"] : ms.length ? (o.w ? ["#9aa6e8", "#8a96d4cc"] : ["#3c4a9c", "#7686cccc"]) : LINES[o.w ? "w" : ""];
    wd.setAttribute("points", v ? (bi ? "10,9 16,9 10,37 4,65 10,65" : "10,9 16,9 10,65") : (bi ? "9,17 9,22 70,17 131,12 131,17" : "9,17 131,12 131,17"));
    wd.setAttribute("fill", col[1]);
    ln.setAttribute("stroke", col[0]); ct.setAttribute("stroke", bi ? col[0] : "none");
    h.setAttribute("transform", v ? `translate(0 ${pos(t)})` : `translate(${pos(t)} 0)`);
    const d = mine ? mine.depth / r : 0, arm = canMod(p), a = pos(t), b = pos(Math.min(1, Math.max(0, t + d)));
    mb.style.display = mine || arm ? "" : "none";
    mh.style.display = arm ? "" : "none";
    mb.setAttribute(v ? "y" : "x", Math.min(a, b)); mb.setAttribute(v ? "height" : "width", Math.abs(a - b));
    mh.setAttribute("transform", v ? `translate(0 ${b})` : `translate(${b} 0)`);
    e.className = "sl" + (i.fl & K.PF_DEACT ? " off" : "") + (i.fl & K.PF_TS ? " ts" : "");
    if (tx) { tx.textContent = o.name || name(p); tx.setAttribute("fill", o.w ? "#fff" : "#000"); }
    aria(e, p, i);
  });
  return e;
}
/* a slot that is a slider, or for a list a menu with its choice written */
function slot(id, x, y, o = {}) {
  const hide = () => (o.hide && o.hide()) || str(E.e_name(id())) === "-", list = () => info(id()).fmt === FM.LIST || info(id()).fmt === FM.ONOFF;
  slider(id, x, y, { ...o, hide: () => hide() || list() });
  const b = el("button", "mn row", x + 2, y + 4, 134, 16);
  b.onclick = () => { const i = info(id()); if (i.fmt === FM.ONOFF) set(id(), i.v ? 0 : 1); else listMenu(id(), b); };
  b.oncontextmenu = (ev) => { ev.preventDefault(); paramMenu(id(), ev.clientX, ev.clientY); };
  ctl.push(() => {
    b.hidden = hide() || !list();
    if (!b.hidden) b.innerHTML = `<b>${esc(name(id()))}</b>${esc(text(id(), val(id())))}`;
  });
}
/* buttons, one lit: opts [value, text, title] */
function radio(id, x, y, w, h, cols, opts, cls = "", what = "") {
  const g = el("div", "g " + cls, x, y, w, h);
  g.style.gridTemplateColumns = `repeat(${cols}, 1fr)`;
  g.setAttribute("role", "group");
  if (what) g.setAttribute("aria-label", what);
  const bs = opts.map(([v, t, title]) => {
    const b = document.createElement("button");
    b.type = "button"; b.innerHTML = t;
    b.title = title || (what ? what + ": " : "") + t.replace(/<[^>]*>/g, "");
    b.onclick = () => put(id(), v);
    g.append(b);
    return b;
  });
  ctl.push(() => { const v = val(id()); bs.forEach((b, k) => { b.classList.toggle("on", v === opts[k][0]); b.setAttribute("aria-pressed", v === opts[k][0]); }); });
  return g;
}
function toggle(id, x, y, w, h, t, cls = "", title = "") {
  const b = el("button", "tg " + cls, x, y, w, h, t);
  if (title) b.title = title;
  b.onclick = () => set(id(), val(id()) ? 0 : 1);
  ctl.push(() => { const v = val(id()) > .5; b.classList.toggle("on", v); b.setAttribute("aria-pressed", v); b.setAttribute("aria-label", title || t); });
  return b;
}
function field(id, x, y, w, h, off) {
  const e = el("div", "nf", x, y, w, h);
  turn(e, id, 150, true);
  ctl.push(() => { const p = id(), i = info(p); e.textContent = off && off() ? "-" : text(p, i.v); aria(e, p, i); });
}
function canvas(x, y, w, h) {
  const c = el("canvas", "", x, y, w, h);
  c.width = w * 3; c.height = h * 3;
  const g = c.getContext("2d");
  g.scale(3, 3);
  return [c, g];
}
function trace(g, kind, i, w, h, col, y0 = 0, fill = 0) {   /* a picture of the engine's (app/pics.h) */
  const p = new Int16Array(mem(), E.e_pic(kind, sc(), i), 240);
  let on = false;
  g.beginPath();
  for (let x = 0; x < 240; x++) {
    if (p[x] < 0) { on = false; continue; }
    const X = x * w / 239, Y = y0 + p[x] * h / K.PIC_H;
    if (on) g.lineTo(X, Y); else g.moveTo(X, Y);
    on = true;
  }
  g.strokeStyle = col; g.lineWidth = 1.2; g.lineJoin = "round";
  if (fill && on) { g.save(); g.lineTo(w, y0 + h); g.lineTo(0, y0 + h); g.fillStyle = fill; g.fill(); g.restore(); }
  else g.stroke();
  return on;
}

/* ================================================================ the panel, at Surge's places (SkinModel.cpp) */
const row = (n, f) => Array.from({ length: n }, (_, k) => f(k));
const OCT = row(7, (k) => [k - 3, k > 3 ? "+" + (k - 3) : String(k - 3)]);

function build() {
  /* the top */
  label("Scene", 27, 2, "c"); label("Mode", 74, 2, "c"); label("Split", 121, 2, "c"); label("Poly", 121, 30, "c");
  radio(() => K.G_SCENE, 8, 13, 38, 40, 1, [[0, "<span style='font-size:13px'>A</span>"], [1, "<span style='font-size:13px'>B</span>"]], "gr", "Scene");
  radio(() => K.G_SMODE, 54, 13, 40, 40, 1, [[0, "Single"], [1, "Key split"], [2, "Dual"], [3, "Ch split"]], "gr", "Scene mode");
  field(() => K.G_SPLIT, 100, 12, 43, 14, () => ![1, 3].includes(val(K.G_SMODE)));
  field(() => K.G_POLY, 100, 41, 43, 14);
  el("div", "", 149, 5, 1.5, 48).style.background = "#a0a0a4";
  label("Patch", 352, 2, "c");
  const pb = el("div", "", 157, 12, 390, 29);
  pb.id = "pb";
  pb.innerHTML = '<div class="n"></div><div class="c"><span></span><span></span></div>';
  ctl.push(() => {
    pb.children[0].textContent = str(E.e_str(0)) || "Unnamed";
    pb.children[1].children[0].textContent = str(E.e_str(1)) + (where() ? " · " + where() : "") + (dirty ? " · edited" : "");
    pb.children[1].children[1].textContent = str(E.e_str(2)) && "by " + str(E.e_str(2));
  });
  const tb = (t, x, w, title, f, up) => { const b = el("button", "tg", x, 43, w, 12, t); b.title = title; b.onclick = f; if (up) ctl.push(() => { b.disabled = !up(); b.style.opacity = up() ? 1 : .4; }); return b; };
  tb("◀ previous", 157, 58, "The FM-1's previous patch", () => jog(-1), () => link.on);
  tb("next ▶", 218, 42, "The FM-1's next patch", () => jog(1), () => link.on);
  tb("Undo", 400, 32, "Undo (Ctrl or Cmd Z)", undo, () => undos.length);
  tb("Redo", 435, 32, "Redo (Shift Ctrl or Cmd Z)", redo, () => redos.length);
  tb("Save", 510, 37, "Save to a user slot of the FM-1", openSave);
  el("div", "", 555, 5, 1.5, 48).style.background = "#a0a0a4";
  label("Volume", 577, 2, "c");
  const st = el("div", "", 561, 14, 34, 38);
  st.style.cssText += "font-size:8px;line-height:12px;text-align:center";
  ctl.push(() => { st.innerHTML = esc(text(K.G_VOLUME, val(K.G_VOLUME))) + (link.on ? `<br>${link.voices} voices` : ""); });
  el("div", "", 599, 5, 1.5, 48).style.background = "#a0a0a4";
  label("FX Bypass", 674, 2, "c");
  radio(() => K.G_FXBY, 607, 13, 135, 24, 4, [[0, "All FX"], [1, "No send"], [2, "Scene"], [3, "Off"]], "", "FX bypass");
  const lm = el("div", "", 603, 41, 144, 14);
  lm.style.cssText += "font-size:7.5px;text-align:center;line-height:7px;color:#7a3a00";
  const LIM = ["oscillator", "filter", "waveshaper", "effect", "LFO", "unison", "wavetable", "MPE", "voices"];
  ctl.push(() => { const l = E.e_limited(), t = LIM.filter((_, k) => l >> k & 1); lm.textContent = t.length ? "Not quite as Surge: " + t.join(", ") : ""; lm.title = lm.textContent; });
  const cpu = el("div", "nf", 767, 12, 123, 13);
  cpu.style.cursor = "default"; cpu.style.textAlign = "left"; cpu.style.padding = "0 5px";
  ctl.push(() => { cpu.textContent = link.on ? `FM-1 CPU ${link.cpu}%` : "FM-1 not linked"; cpu.style.backgroundImage = link.on ? `linear-gradient(90deg, ${link.cpu > 85 ? "#a02020" : "#6a4000"} ${link.cpu}%, #000 0)` : ""; });
  slider(() => K.G_VOLUME, 760, 30, { name: "Global Volume" });

  /* the frame and the panels */
  const fr = el("div", "", 0, 57, 757, 512); fr.style.cssText += "background:#979797;border-radius:0 10px 0 0";
  const bk = el("div", "", 0, 64, 749, 505); bk.style.cssText += "background:#000;border-radius:0 6px 0 0";
  const sd = (t, y, h, c) => { const e = el("div", "side", 749, y, 8, h, t); e.style.background = c; };
  sd("SCENE", 340, 57, "none"); sd("ROUTE", 399, 76, "#428aff"); sd("MODULATION", 477, 92, "#ff9000");
  el("div", "pn k", 0, 66, 148, 331); el("div", "pn l", 0, 211, 148, 186);
  el("div", "pn", 150, 66, 148, 124); el("div", "pn k", 153, 82, 141, 56);
  el("div", "pn", 300, 66, 298, 124); el("div", "pn k", 304, 82, 290, 56);
  el("div", "pn", 600, 66, 148, 124);
  el("div", "pn k", 150, 193, 148, 67); el("div", "pn l", 150, 211, 148, 49);
  el("div", "pn k", 300, 193, 448, 67); el("div", "pn l", 300, 211, 448, 49);
  el("div", "", 449, 217, 1.5, 38).style.background = "#a0a0a4"; el("div", "", 599, 217, 1.5, 38).style.background = "#a0a0a4";
  for (const x of [150, 300, 450, 600]) el("div", "pn", x, 262, 148, 135);
  el("div", "", 382, 283, 60, 108).style.cssText += "background:#63646d;border-radius:4px";
  el("div", "pn", 0, 399, 748, 76).style.cssText += "background:var(--navy);border-color:var(--blue)";
  el("div", "pn", 0, 477, 748, 91).style.cssText += "background:var(--orange);border-color:#6a4a20";
  el("div", "", 1, 478, 21, 89).style.background = "#d97a00";

  /* the oscillator */
  label("Oscillator", 6, 71, "w");
  { const g = el("div", "g", 66, 69, 75, 13); g.style.gridTemplateColumns = "1fr 1fr 1fr";
    row(3, (k) => { const b = document.createElement("button"); b.type = "button"; b.textContent = k + 1; b.title = "Oscillator " + (k + 1); b.onclick = () => { view.osc = k; redraw(); }; g.append(b); ctl.push(() => { b.classList.toggle("on", view.osc === k); b.setAttribute("aria-pressed", view.osc === k); }); }); }
  const [, og] = canvas(4, 84, 141, 82);
  ctl.push(() => {
    og.clearRect(0, 0, 141, 82);
    og.strokeStyle = "#5a5a5a"; og.lineWidth = .5; og.beginPath(); og.moveTo(0, 41); og.lineTo(141, 41); og.stroke();
    og.strokeStyle = "#464646"; og.strokeRect(.5, 3, 140, 76);
    if (!trace(og, 0, view.osc, 141, 82, "#ff9000")) {
      og.fillStyle = "#ff9000"; og.font = "600 11px Lato, sans-serif"; og.textAlign = "center";
      og.fillText(text(osc(0), val(osc(0))) + (val(osc(0)) === OT.TWIST ? ": " + text(osc(3), val(osc(3))) : ""), 70, 38);
    }
  });
  const wt = el("div", "", 4, 167, 141, 12);
  wt.style.cssText += "display:flex;gap:1px";
  wt.innerHTML = '<button class="tg" style="width:14px" title="Previous wavetable">◀</button><span style="flex:1;background:#ffa010;font-size:8px;line-height:12px;text-align:center;overflow:hidden;white-space:nowrap"></span><button class="tg" style="width:14px" title="Next wavetable">▶</button>';
  wt.children[0].onclick = () => wtStep(-1); wt.children[2].onclick = () => wtStep(1);
  ctl.push(() => {
    wt.hidden = ![2, 7].includes(val(osc(0)));
    const a = new Int32Array(mem(), E.e_wt(sc(), view.osc), 3), k = String(a[0] >>> 0), x = typeof WT_INDEX !== "undefined" && WT_INDEX[k];
    wt.children[1].textContent = !a[0] ? "no wavetable" : x ? x[0].split("/").pop().replace(/\.fxp$/, "") : `${a[2]} × ${a[1]}`;
    wt.children[1].title = !a[0] ? "" : (x ? `The table of ${x[0]}, ` : "") + `${a[2]} frames of ${a[1]} samples`;
  });
  toggle(() => osc(K.O_KEYTRK), 3, 181, 60, 11, "KEYTRACK", "dk"); toggle(() => osc(K.O_RETRIG), 65, 181, 60, 11, "RETRIGGER", "dk");
  radio(() => osc(1), 2, 195, 92, 14, 7, OCT, "", "Oscillator octave");
  const ot = el("button", "mn", 95, 195, 51, 14);
  ot.style.fontSize = "8px";
  ot.onclick = () => listMenu(osc(0), ot);
  ctl.push(() => { ot.textContent = text(osc(0), val(osc(0))); ot.title = "Oscillator type: " + ot.textContent; });
  slider(() => osc(2), 3, 212);
  row(7, (k) => slot(() => osc(3 + k), 3, 234 + 22 * k));

  /* bend, play mode, drift, noise */
  label("Bend Depth", 159, 71, "w"); label("Play Mode", 238, 71, "w"); label("Down", 163, 98, "w s"); label("Up", 196, 98, "w s");
  field(() => S(K.S_PBD), 158, 110, 30, 14); field(() => S(K.S_PBU), 191, 110, 30, 14);
  radio(() => S(K.S_PMODE), 232, 84, 60, 52, 1, ["Poly", "Mono", "Mono ST", "Mono FP", "Mono ST+FP", "Latch"].map((t, k) => [k, t]), "", "Play mode");
  slider(() => S(K.S_DRIFT), 153, 140, { w: 1, name: "Osc Drift" }); slider(() => S(K.S_NCOL), 153, 163, { w: 1 });

  /* FM routing and filter configuration, drawn */
  label("Oscillator FM Routing", 373, 71, "w c"); label("Filter Configuration", 522, 71, "w c");
  const dia = (x, id, n, shapes) => {
    const e = el("div", "", x, 84, 140, 38);
    e.style.pointerEvents = "none";
    ctl.push(() => { const v = val(id()); if (e._v !== v) e._v = v, e.innerHTML = shapes[v] || ""; });
    radio(id, x, 124, 140, 11, n.length, n.map((t, k) => [k, t, options(id())[k][1]]), "", name(id()));
  };
  const box = (x, y, t, w = 18) => `<rect x="${x - w / 2}" y="${y - 6}" width="${w}" height="12" fill="#000"/><text x="${x}" y="${y + 3}" text-anchor="middle" fill="#fff" stroke="none">${t}</text>`;
  const svg = (d, b) => `<svg width="140" height="38" fill="none" stroke="#ff9000" stroke-width="1" style="font:600 8px Lato,sans-serif"><path d="${d}"/>${b}</svg>`;
  const O = (a) => box(26, 11, "3") + box(70, 11, "2") + box(114, 11, "1") + (a || "");
  dia(306, () => S(K.S_FMSW), ["Off", "2 › 1", "3 › 2 › 1", "2+3 › 1"], [
    svg("M26 17V34M70 17V34M114 17V34", O()), svg("M26 17V34M79 11H105M101 8l4 3-4 3M114 17V34", O()),
    svg("M35 11H61M57 8l4 3-4 3M79 11H105M101 8l4 3-4 3M114 17V34", O()), svg("M79 11H105M101 8l4 3-4 3M26 17V27H92V13M114 17V34", O())]);
  const F = (d, fb, b) => svg(d + (fb ? "M124 13V33H10V15M7 19l3-4 3 4" : ""), b + (fb ? `<text x="67" y="31" text-anchor="middle" fill="#ff9000" stroke="none">FB</text>` : ""));
  const ser = box(30, 13, "F1") + box(56, 13, "WS") + box(82, 13, "F2") + box(108, 13, "A", 12), line = "M2 13H138";
  const par = box(30, 7, "F1") + box(30, 21, "F2"), parl = "M2 13H14M14 7V21M14 7H46M14 21H46M46 7V21";
  dia(452, () => S(K.S_FBC), ["S1", "S2", "S3", "D1", "D2", "ST", "RM", "W"], [
    F(line, 0, ser), F(line, 1, ser), svg(line + "M124 13V28H90M74 28H10V15M7 19l3-4 3 4", box(30, 13, "F1") + box(56, 13, "WS") + box(108, 13, "A", 12) + box(82, 28, "F2")),
    F(parl + "M46 13H138", 1, par + box(76, 13, "WS") + box(106, 13, "A", 12)), F("M2 13H14M14 7V21M14 7H86M14 21H86M86 7V21M86 13H138", 1, par + box(60, 7, "WS") + box(106, 13, "A", 12)),
    F("M2 7H138M2 21H138", 0, box(40, 7, "F1") + box(40, 21, "F2") + box(72, 7, "WS") + box(72, 21, "WS") + '<text x="136" y="5" text-anchor="end" fill="#ff9000" stroke="none">L</text><text x="136" y="33" text-anchor="end" fill="#ff9000" stroke="none">R</text>'),
    F(parl + "M46 13H138", 1, par + box(52, 13, "×", 10) + box(80, 13, "WS") + box(108, 13, "A", 12)),
    F("M2 11H138M2 15H138", 1, ser)]);
  slider(() => S(K.S_FMD), 306, 152, { w: 1 }); slider(() => S(K.S_FB), 454, 152, { w: 1 });

  /* the scene's output */
  label("Scene Output", 674, 71, "w c");
  slider(() => S(K.S_VOL), 603, 80, { w: 1 }); slider(() => S(K.S_PAN), 603, 101, { w: 1 }); slider(() => S(K.S_WIDTH), 603, 122, { w: 1 });
  slider(() => S(K.S_SEND + sendPair()), 603, 143, { w: 1 }); slider(() => S(K.S_SEND + sendPair() + 1), 603, 164, { w: 1 });

  /* the scene's pitch */
  label("Scene", 160, 198, "w"); radio(() => S(K.S_OCT), 202, 195, 92, 14, 7, OCT, "", "Scene octave");
  slider(() => S(K.S_PITCH), 153, 211); slider(() => S(K.S_PORTA), 153, 234);

  /* the filters */
  for (const f of [0, 1]) {
    const x = f ? 603 : 303, b = el("button", "mn", x, 195, 126, 14), s = el("button", "tg", x + 128, 195, 13, 14);
    b.style.color = "#ff9a10";
    b.onclick = () => listMenu(filt(f, 0), b);
    s.onclick = () => { const o = options(filt(f, 1)); put(filt(f, 1), o[(o.findIndex((q) => q[0] === val(filt(f, 1))) + 1) % o.length][0]); };
    s.oncontextmenu = (ev) => { ev.preventDefault(); listMenu(filt(f, 1), s); };
    ctl.push(() => { b.textContent = text(filt(f, 0), val(filt(f, 0))); b.title = `Filter ${f + 1} type`; s.textContent = val(filt(f, 1)) + 1; s.title = `Filter ${f + 1} subtype: ` + text(filt(f, 1), val(filt(f, 1))); });
    slider(() => filt(f, 2), x - 6 * f, 212); slider(() => filt(f, 3), x - 6 * f, 234);
  }
  label("◀ Filter 1", 455, 198, "w"); label("Filter 2 ▶", 554, 198, "w");
  const fa = el("button", "tg", 511, 195, 30, 14, "Show"); fa.title = "Both filters' responses at their cutoffs";
  fa.onclick = () => { view.filt = !view.filt; redraw(); };
  slider(() => S(K.S_BAL), 453, 223, { name: "Filter Balance" });
  toggle(() => S(K.S_F2O), 734, 217, 12, 16, "+", "", "Filter 2's cutoff is an offset from filter 1's"); toggle(() => S(K.S_F2L), 734, 239, 12, 16, "=", "", "Filter 2's resonance follows filter 1's");

  /* the mixer */
  row(6, (k) => {
    const x = 154 + 20 * k, m = (j) => () => S(K.S_MIX + k * K.MX_N + j), n = ["Oscillator 1", "Oscillator 2", "Oscillator 3", "Ring 1x2", "Ring 2x3", "Noise"][k];
    toggle(m(1), x + 1, 266, 18, 10, "M", "m", n + " mute"); toggle(m(2), x + 1, 277, 18, 10, "S", "", n + " solo");
    const r = el("button", "tg", x + 1, 288, 18, 11);
    r.onclick = () => set(m(3)(), (val(m(3)()) + 1) % 3);
    ctl.push(() => { const v = val(m(3)()); r.textContent = ["◀1", "◀▶", "2▶"][v]; r.title = `${n} goes to ${["filter 1", "both filters", "filter 2"][v]}`; });
    slider(m(0), x, 301, { v: 1, w: 1 });
    label(["1", "2", "3", "1x2", "2x3", "N"][k], x + 10, 377, "w c s");
  });
  slider(() => S(K.S_PFG), 275, 301, { v: 1, w: 1 }); label("Gain", 285, 377, "w c s");
  el("div", "tag", 157, 387, 54, 7, "OSC"); el("div", "tag", 217, 387, 34, 7, "RING");

  /* keytrack, high pass, waveshaper */
  label("Keytrack", 332, 288, "w c"); field(() => S(K.S_KROOT), 311, 266, 43, 14);
  slider(() => filt(0, 5), 309, 301, { v: 1, w: 1 }); slider(() => filt(1, 5), 331, 301, { v: 1, w: 1 }); slider(() => S(K.S_HP), 355, 301, { v: 1, w: 1 });
  label("▸F1", 319, 377, "w c s"); label("▸F2", 341, 377, "w c s"); label("HP", 365, 377, "w c s");
  label("Waveshaper", 412, 288, "w c");
  radio(() => S(K.S_WS), 386, 306, 32, 60, 1, ["Off", "Soft", "Hard", "Asym", "Sine", "Digi"].map((t, k) => [k, t]), "gr", "Waveshaper");
  slider(() => S(K.S_WSD), 420, 301, { v: 1, w: 1 }); label("Drive", 430, 377, "w c s");

  /* the envelopes: Surge's filter EG left, amp EG right (the patch has the amp's first) */
  const CUR = ["M2 9Q2 2 10 2", "M2 9L10 2", "M2 9Q10 9 10 2"], CDN = ["M2 2Q2 9 10 9", "M2 2L10 9", "M2 2Q10 2 10 9"];
  for (const e of [1, 0]) {
    const x = e ? 453 : 603, n = e ? "Filter EG" : "Amp EG";
    [[1, 0], [3, 1], [6, 3]].forEach(([p, at]) => {
      const b = el("button", "tg", x + 1 + 20 * at, 266, 18, 14);
      b.onclick = () => set(env(e, p), (val(env(e, p)) + 1) % 3);
      ctl.push(() => { const v = val(env(e, p)), t = nice(str(E.e_name(env(e, p)))); b.innerHTML = `<svg width="12" height="11" fill="none" stroke="#000" stroke-width="1.4"><path d="${(p === 1 ? CUR : CDN)[v]}"/></svg>`; b.title = `${n} ${t}: ${text(env(e, p), v)}`; });
    });
    const [, g] = canvas(x + 86, 265, 26, 16);
    g.canvas.style.cssText += "background:#5f6068;border-radius:2px";
    ctl.push(() => { g.clearRect(0, 0, 26, 16); trace(g, 2, e, 26, 16, "#dcdcdc", 0, "#dcdcdc"); });
    radio(() => env(e, 7), x + 114, 265, 27, 18, 1, [[0, "Digital"], [1, "Analog"]].map(([v, t]) => [v, `<span style="font-size:6.5px">${t}</span>`]), "gr", n + " mode");
    label(n, x + 40, 288, "w c");
    [0, 2, 4, 5].forEach((p, k) => { slider(() => env(e, p), x + 20 * k, 301, { v: 1, w: 1 }); label("ADSR"[k], x + 20 * k + 10, 377, "w c s"); });
  }
  slider(() => filt(0, 4), 549, 301, { v: 1, w: 1 }); slider(() => filt(1, 4), 571, 301, { v: 1, w: 1 }); label("▸F1", 559, 377, "w c s"); label("▸F2", 581, 377, "w c s");
  slider(() => S(K.S_VEL), 699, 301, { v: 1, w: 1 }); slider(() => S(K.S_GAIN), 721, 301, { v: 1, w: 1 }); label("Vel ▸ Gain", 720, 377, "w c s"); label("Amp", 720, 288, "w c");

  buildRoute();
  buildLfo();
  buildFx();

  /* the filters' responses, over the envelopes until clicked away */
  const [fc, fg] = canvas(452, 262, 296, 135);
  fc.style.background = "#0a0a14"; fc.style.border = "1px solid #fff"; fc.title = "Click to close";
  fc.onclick = () => { view.filt = false; redraw(); };
  ctl.push(() => {
    fc.hidden = !view.filt;
    fa.classList.toggle("on", view.filt);
    if (!view.filt) return;
    fg.clearRect(0, 0, 296, 135);
    fg.font = "7px Lato, sans-serif"; fg.lineWidth = .4;
    for (const [hz, t] of [[100, "100"], [1000, "1k"], [10000, "10k"]]) { const x = Math.log2(hz / 20) / 9.97 * 296; fg.strokeStyle = "#444"; fg.beginPath(); fg.moveTo(x, 0); fg.lineTo(x, 135); fg.stroke(); fg.fillStyle = "#999"; fg.fillText(t + " Hz", x + 2, 132); }
    trace(fg, 1, 1, 296, 135, "#40adff"); trace(fg, 1, 0, 296, 135, "#ff9000");
    if (!val(filt(0, 0)) && !val(filt(1, 0))) { fg.fillStyle = "#cdced4"; fg.fillText("Both filters are off", 116, 68); }
    fg.fillStyle = "#ff9000"; fg.fillText("Filter 1", 4, 9); fg.fillStyle = "#40adff"; fg.fillText("Filter 2", 36, 9);
  });
}

/* ---------------------------------------------------------------- the modulation sources */
const srcName = (s) => {
  if (s >= K.MS_MAC && s < K.MS_MAC + 8) { const l = str(E.e_label(s - K.MS_MAC)); return l && l !== "-" ? l : "Macro " + (s - K.MS_MAC + 1); }
  return nice(str(E.e_src(s)));
};
const isLfo = (s) => (s >= K.MS_LFO && s < K.MS_LFO + 12);
function pick(s) {
  if (view.src === s) view.arm = !view.arm;
  view.src = s;
  if (isLfo(s)) view.lfo = s - K.MS_LFO;
  redraw();
}
function buildRoute() {
  view.src = K.MS_LFO;
  const used = (s) => curMods.some((m) => m.src === s && (m.dst < K.G_N ? m.sc === sc() : (m.dst >= K.G_N + K.S_N ? 1 : 0) === sc()));
  const but = (s, x, y, w, h) => {
    const b = el("button", "ms", x, y, w, h);
    b.onclick = () => pick(s);
    b.oncontextmenu = (ev) => { ev.preventDefault(); srcMenu(s, ev.clientX, ev.clientY); };
    ctl.push(() => {
      const sel = view.src === s;
      b.className = "ms" + (used(s) ? " used" : "") + (sel ? (view.arm ? " arm" : " sel") : "");
      b.textContent = srcName(s);
      b.setAttribute("aria-pressed", sel);
      b.title = `${srcName(s)}${sel ? (view.arm ? ": sliders set its depth (click to stop)" : ": click again to set its depth on the sliders") : ""}`;
    });
  };
  row(8, (k) => {
    const x = 3 + 93 * k, id = K.ED_MAC + k, m = () => new Float32Array(mem(), E.e_macro(), 8)[k], bip = () => E.e_bip() >> k & 1;
    but(K.MS_MAC + k, x, 402, 91, 13);
    const e = el("div", "mac", x, 415, 91, 9, "<i></i><b></b>");
    let on = false, at = 0, v = 0;
    e.tabIndex = 0; e.setAttribute("role", "slider");
    const put = (w) => { w = Math.min(1, Math.max(bip() ? -1 : 0, w)); change([id, f2b(w), bip(), 0]); return w; };
    e.onpointerdown = (ev) => { if (ev.button) return; e.setPointerCapture(ev.pointerId); on = true; at = ev.clientX; begin(); const r = e.getBoundingClientRect(), t = (ev.clientX - r.left) / r.width; v = put(bip() ? 2 * t - 1 : t); };
    e.onpointermove = (ev) => { if (on) { v = put(v + (ev.clientX - at) / (91 * scale) * (bip() ? 2 : 1) * (ev.shiftKey ? .1 : 1)); at = ev.clientX; } };
    e.onpointerup = e.onpointercancel = () => { on = false; end(); };
    e.ondblclick = () => put(0);
    e.oncontextmenu = (ev) => { ev.preventDefault(); srcMenu(K.MS_MAC + k, ev.clientX, ev.clientY); };
    e.onkeydown = (ev) => { const n = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1 }[ev.key]; if (n) { ev.preventDefault(); put(m() + n * .01); } };
    ctl.push(() => {
      const t = bip() ? (m() + 1) / 2 : m(), z = bip() ? .5 : 0;
      e.children[0].style.left = 100 * Math.min(t, z) + "%"; e.children[0].style.width = 100 * Math.abs(t - z) + "%"; e.children[1].style.left = 100 * t + "%";
      e.title = `${srcName(K.MS_MAC + k)}: ${(m() * 100).toFixed(1)}%`;
      e.setAttribute("aria-label", srcName(K.MS_MAC + k)); e.setAttribute("aria-valuenow", m()); e.setAttribute("aria-valuemin", bip() ? -1 : 0); e.setAttribute("aria-valuemax", 1);
    });
  });
  row(12, (k) => but(K.MS_LFO + k, 3 + 62 * k, 427, 60, 14));
  /* the filter and amp EG, velocity, release velocity, keytrack, poly and channel aftertouch, bend, wheel, breath,
   * expression, random, alternate (ModulationSource.h's numbers, from the consts) */
  const R = K.MS_SLFO + 6;                                /* MS_TIMBRE */
  [K.MS_FEG, K.MS_AEG, 1, R + 1, 2, 3, 4, 5, 6, R + 6, R + 7, R + 2, R + 4].forEach((s, k) => but(s, 3 + 57.2 * k, 443, 55.5, 14));
  const r = el("div", "", 4, 459, 740, 15);
  r.id = "routes";
  ctl.push(() => {
    const ms = curMods.filter((m) => m.src === view.src && (m.dst < K.G_N ? m.sc === sc() : m.dst >= K.G_N + sc() * K.S_N && m.dst < K.G_N + (sc() + 1) * K.S_N));
    r.innerHTML = `<span>${esc(srcName(view.src))} ${ms.length ? "▸" : "moves nothing yet: click it again, then drag a slider"}</span>`;
    for (const m of ms) {
      const b = document.createElement("button");
      b.type = "button"; b.className = m.mute ? "mu" : "";
      b.textContent = `${nice(str(E.e_dst(m.dst)))} ${unit(str(E.e_depth(m.dst, m.depth)))}`;
      b.onclick = (ev) => paramMenu(m.dst, ev.clientX, ev.clientY);
      r.append(b);
    }
  });
}
function srcMenu(s, x, y) {
  const ms = curMods.filter((m) => m.src === s), k = s - K.MS_MAC, it = [{ h: srcName(s) }];
  if (k >= 0 && k < 8) { const b = E.e_bip() >> k & 1, v = new Float32Array(mem(), E.e_macro(), 8)[k]; it.push({ t: "Bipolar", on: b, f: () => change([K.ED_MAC + k, f2b(b ? Math.max(0, v) : v), b ? 0 : 1, 0]) }); }
  if (ms.length) it.push({ t: `Clear its ${ms.length} routing${ms.length > 1 ? "s" : ""} (both scenes)`, f: () => change(...ms.map((m) => [K.ED_MOD + m.dst, 0, ED_DEL, modDt(m)])) });
  if (it.length === 1) it.push({ t: "Moves nothing yet", f: () => 0 });
  menu(x, y, it);
}

/* ---------------------------------------------------------------- the LFO */
function buildLfo() {
  const ti = el("div", "side", 4, 480, 14, 85);
  ti.style.cssText += "font-size:10px;line-height:14px;transform:rotate(180deg)";
  ctl.push(() => { ti.textContent = (view.lfo < 6 ? "LFO " : "S-LFO ") + (view.lfo % 6 + 1); });
  [1, 2, 4, 3].forEach((k, j) => slider(() => lfo(k), 26, 478 + 21.5 * j));
  label("Trigger", 197, 480, "c s");
  radio(() => lfo(5), 172, 489, 51, 36, 1, [[0, "Freerun"], [1, "Keytrigger"], [2, "Random"]], "gr", "LFO trigger");
  toggle(() => lfo(6), 172, 546, 51, 14, "UNIPOLAR");
  radio(() => lfo(0), 229, 480, 44, 84, 1, ["Sine", "Triangle", "Square", "Saw", "Noise", "S&amp;H", "Envelope", "Step Seq"].map((t, k) => [k, t]), "cl", "LFO shape");
  const [c, g] = canvas(276, 481, 332, 83), W = 332, H = 83, B = 62;   /* B: the steps' height; under them the loop, the triggers */
  const isSeq = () => val(lfo(0)) === LT_STEP, q = () => seq(sc(), view.lfo), id = (k) => K.ED_SEQ + 32 * (sc() * 12 + view.lfo) + k;
  c.tabIndex = -1;
  ctl.push(() => {
    g.clearRect(0, 0, W, H);
    const s = val(lfo(0)), uni = val(lfo(6));
    if (!isSeq()) {
      g.strokeStyle = "#c07000"; g.lineWidth = .6; g.strokeRect(.5, 2, W - 1, H - 4); g.beginPath(); g.moveTo(0, H / 2); g.lineTo(W, H / 2); g.stroke();
      if (s > 7) { g.fillStyle = "#000"; g.font = "600 10px Lato, sans-serif"; g.fillText(`${text(lfo(0), s)}: the FM-1 does not play it`, 8, 14); return; }
      trace(g, 3, view.lfo, W, H, "#000");
      c.title = "";
      return;
    }
    const x = q(), w = W / 16;
    for (let k = 0; k < 16; k++) {
      const inl = k >= x.a && k <= x.b, z = uni ? B : B / 2, y = uni ? B - B * Math.max(0, x.steps[k]) : z - x.steps[k] * B / 2;
      g.fillStyle = inl ? (k & 1 ? "#9abfe0" : "#a9d0ef") : (k & 1 ? "#d0d0d0" : "#dedede"); g.fillRect(k * w, 0, w - .6, B);
      g.fillStyle = inl ? "#123463" : "#808080"; g.fillRect(k * w, Math.min(y, z), w - .6, Math.max(.8, Math.abs(y - z)));
      g.fillStyle = inl ? "#123463" : "#d97a00"; g.fillRect(k * w, B + 2, w - .6, 6);
      if (view.lfo === 0) {
        const t = trig(x, k);
        g.fillStyle = t ? "#123463" : "#e3e3e3"; g.fillRect(k * w + 1, B + 10, w - 2.6, 10);
        g.fillStyle = "#fff"; g.font = "600 7px Lato, sans-serif"; g.textAlign = "center"; g.fillText(["", "F+A", "F", "A"][t], k * w + w / 2, B + 17.5); g.textAlign = "left";
      }
    }
    c.title = "Drag the steps (double click: 0). The strip under them: drag its ends for the loop." + (view.lfo === 0 ? " The buttons: which envelopes a step starts (F filter, A amp)." : "");
  });
  const trig = (x, k) => x.trig >>> k & 1 ? 1 : x.trig >>> (16 + k) & 1 ? 2 : x.hi >> k & 1 ? 3 : 0;
  let how = "", was = null;                               /* was: the step drawn last, [k, value]: those passed over get a line */
  const at = (ev) => { const r = c.getBoundingClientRect(); return [(ev.clientX - r.left) * W / r.width, (ev.clientY - r.top) * H / r.height]; };
  const go = (ev) => {
    const [x, y] = at(ev), k = Math.min(15, Math.max(0, Math.floor(x * 16 / W))), s = q();
    if (how === "step") {
      let v = val(lfo(6)) ? 1 - y / B : 1 - 2 * y / B;
      v = Math.min(1, Math.max(val(lfo(6)) ? 0 : -1, v));
      if (ev.shiftKey) v = Math.round(v * 12) / 12;
      const [k0, v0] = was || [k, v], n = Math.abs(k - k0), d = k < k0 ? -1 : 1;
      change(...Array.from({ length: n || 1 }, (_, j) => { const t = n ? (j + 1) / n : 1; return [id(n ? k0 + d * (j + 1) : k), f2b(Math.round((v0 + (v - v0) * t) * 32767) / 32767), 0, 0]; }));
      was = [k, v];
    } else if (how === "a") change([id(ED_LOOP), 0, 0, Math.min(k, s.b) | s.b << 8]);
    else if (how === "b") change([id(ED_LOOP), 0, 0, s.a | Math.max(k, s.a) << 8]);
  };
  c.onpointerdown = (ev) => {
    if (ev.button || !isSeq()) return;
    const [x, y] = at(ev), k = Math.min(15, Math.max(0, Math.floor(x * 16 / W))), s = q();
    c.setPointerCapture(ev.pointerId);
    begin();
    was = null;
    how = y < B + 1 ? "step" : y < B + 9 ? (Math.abs(k - s.a) <= Math.abs(k - s.b) && !(s.a === s.b && k > s.a) ? "a" : "b") : "trig";
    if (how === "trig" && view.lfo === 0) {
      const t = (trig(s, k) + 1) % 4, m = 1 << k;
      let lo = s.trig & 0xFFFF & ~m, fe = s.trig >>> 16 & ~m, hi = s.hi & ~m;
      if (t === 1) lo |= m; else if (t === 2) fe |= m; else if (t === 3) hi |= m;
      change([id(ED_TRIG), (fe << 16 | lo) | 0, 0, hi]);
    } else go(ev);
  };
  c.onpointermove = (ev) => { if (how) go(ev); };
  c.onpointerup = c.onpointercancel = () => { how = ""; end(); };
  c.ondblclick = (ev) => { const [x, y] = at(ev); if (isSeq() && y < B) change([id(Math.floor(x * 16 / W)), 0, 0, 0]); };
  label("LFO EG", 677, 480, "c");
  [7, 8, 9, 10, 11, 12].forEach((k, j) => { slider(() => lfo(k), 616 + 20 * j, 485, { v: 1 }); label("DAHDSR"[j], 626 + 20 * j, 559.5, "c s"); });
}

/* ---------------------------------------------------------------- the effects */
const FXA = ["", "DLY", "RV1", "PHA", "ROT", "DIST", "EQ", "FRQ", "CND", "CHO", "VOC", "RV2", "FLA", "RM", "AIR", "NEU", "GEQ", "RES", "CHW", "XCT", "ENS",
             "CMB", "NIM", "TAP", "TM", "WS", "M-S", "SPR", "BON", "IN", "FLT", "CNV"];
const FXN = ["A Insert 1", "A Insert 2", "B Insert 1", "B Insert 2", "Send 1", "Send 2", "Global 1", "Global 2", "A Insert 3", "A Insert 4", "B Insert 3", "B Insert 4", "Send 3", "Send 4", "Global 3", "Global 4"];
function buildFx() {
  const g = el("div", "fx", 760, 74, 139, 57), flip = (s) => set(K.G_FXDIS, (val(K.G_FXDIS) | 0) ^ 1 << s);
  FXS.forEach((r, y) => {
    g.insertAdjacentHTML("beforeend", `<span style="left:0;top:${y * 15}px">${"ABSG"[y]}</span>`);
    r.forEach((s, x) => {
      const b = document.createElement("button");
      b.type = "button"; b.style.left = 12 + 32 * x + "px"; b.style.top = y * 15 + "px";
      b.onclick = () => { view.fx = s; redraw(); };
      b.oncontextmenu = (ev) => { ev.preventDefault(); menu(ev.clientX, ev.clientY, [{ h: FXN[s] }, { t: "Switched off", on: val(K.G_FXDIS) >> s & 1, f: () => flip(s) }]); };
      g.append(b);
      ctl.push(() => {
        const t = val(K.G_FX + s * K.FX_N), off = val(K.G_FXDIS) >> s & 1;
        b.textContent = FXA[t] || "";
        b.className = (t ? "f" : "") + (off ? " off" : "") + (view.fx === s ? " on" : "");
        b.title = `${FXN[s]}: ${text(K.G_FX + s * K.FX_N, t)}${off ? " (switched off)" : ""}`;
        b.setAttribute("aria-label", b.title);
      });
    });
  });
  for (const k of [0, 1]) slider(() => sendPair() + k, 760, 137 + 22 * k, { name: " " });
  const rl = [0, 1].map((k) => { const e = label("", 896, 138 + 22 * k); e.style.transform = "translateX(-100%)"; return e; });
  ctl.push(() => rl.forEach((e, k) => { e.textContent = `Send ${sendPair() + k + 1} Return`; }));
  const t = el("button", "mn", 764, 188, 108, 18), o = el("button", "tg", 875, 188, 24, 18);
  t.onclick = () => listMenu(fx(0), t);
  o.onclick = () => flip(view.fx);
  ctl.push(() => {
    t.textContent = text(fx(0), val(fx(0))); t.title = `${FXN[view.fx]}: its effect`;
    const off = val(K.G_FXDIS) >> view.fx & 1;
    o.textContent = off ? "Off" : "On"; o.classList.toggle("on", !off); o.title = "This slot on or off";
  });
  const n = label("", 832, 210, "c");
  ctl.push(() => { n.textContent = FXN[view.fx]; });
  row(12, (k) => slot(() => fx(1 + k), 762, 221 + 23 * k, { hide: () => !val(fx(0)) }));
}

/* ================================================================ the FM-1: app/app.c's SysEx */
const HEAD = [0xF0, 0x7D, 0x53, 0x46], CHUNK = 448, ISFM1 = /SURGEFM|FM-1|FM1/i;
const STATUS = ["ok", "not a Surge patch", "bad patch", "busy: try again", "another patch plays", "no room for it in the FM-1's user slots", "the flash would not take it",
                "it needs an audio input", "saved, but not its wavetable: the FM-1's screen asks which stored one may go"];
let midi = null, waiting = null, busy = 0;
/* linked: the FM-1 plays the page's patch. gen: its load there; off: its values' sum less ours (a changed knob shows) */
const link = { on: false, gen: 0, off: 0, cpu: 0, voices: 0, patch: 0, slot: 0, odd: -1 };
let table = false;                                       /* a wavetable asked for: the FM-1 loads this patch again with it */
const queue = [];
const out = () => midi && midi.outputs.get($("out").value);
const wait = (ms) => new Promise((ok) => setTimeout(ok, ms));
const where = () => !link.on ? "" : link.slot ? `user slot ${link.slot}` : `patch ${link.patch + 1}`;

let turnstile = Promise.resolve();                       /* one question at a time */
function ask(cmd, data = [], ms = 3000) {
  const r = turnstile.then(() => new Promise((ok, fail) => {
    const o = out();
    if (!o) return fail(new Error("no FM-1 chosen"));
    const t = setTimeout(() => { waiting = null; fail(new Error("the FM-1 did not answer")); }, ms);
    waiting = (a) => { if (a.cmd !== cmd) return; waiting = null; clearTimeout(t); ok(a); };
    o.send([...HEAD, cmd, ...data, 0xF7]);
  }));
  turnstile = r.catch(() => 0);
  return r;
}
function onMessage(ev) {
  const d = ev.data;
  if (d.length < 8 || d[0] !== 0xF0 || d[1] !== 0x7D || d[2] !== 0x53 || d[3] !== 0x46 || d[4] !== 0x7F) return;
  if (waiting) waiting({ cmd: d[5], status: d[6], rest: Array.from(d.slice(7, -1)) });
}
function enc7(b) {
  const o = [];
  for (let i = 0; i < b.length; i += 7) { const g = b.slice(i, i + 7); let hi = 0; g.forEach((x, j) => { hi |= (x >> 7) << j; }); o.push(hi, ...Array.from(g, (x) => x & 0x7F)); }
  return o;
}
function dec7(b) {
  const o = [];
  for (let i = 0; i < b.length; i += 8) for (let j = 1; j < 8 && i + j < b.length; j++) o.push(b[i + j] | (b[i] >> (j - 1) & 1) << 7);
  return o;
}

async function state() {                                  /* 11, once no patch is loading there */
  for (let k = 0; k < 40; k++) {
    const a = await ask(0x11, [], 1500), r = a.rest;
    if (a.status === 0) return { gen: r[0], patch: r[1] | r[2] << 7, slot: r[3], voices: r[4], cpu: r[5], scene: r[6], sum: r[7] | r[8] << 7 | r[9] << 14 | r[10] << 21 };
    await wait(60);
  }
  throw new Error("the FM-1 is busy loading");
}
const ours = () => E.e_hash() & 0xFFFFFFF;

function sendEdit(e) {
  if (!link.on) return;
  const l = queue[queue.length - 1];
  if (l && keyOf(l) === keyOf(e)) queue[queue.length - 1] = e; else queue.push(e);   /* (a drag: its newest value) */
  pump();
}
let pumping = false;
async function pump() {
  if (pumping) return;
  pumping = true;
  try {
    for (let n = 0; queue.length && link.on;) {
      const [id, bits, fl, dt] = queue.shift();
      const a = await ask(0x12, [link.gen, id & 0x7F, id >> 7, ...enc7([bits & 255, bits >>> 8 & 255, bits >>> 16 & 255, bits >>> 24, fl & 255, dt & 255, dt >> 8 & 255])]);
      if (a.status === 3 && ++n < 40) { await wait(50); queue.unshift([id, bits, fl, dt]); continue; }
      n = 0;
      if (a.status) {
        const left = table && a.status === 4 ? [[id, bits, fl, dt], ...queue] : [];   /* (its own reload: they still hold) */
        unlink();
        pumping = false;
        await read(a.status === 2 ? "The FM-1 refused an edit: its sound again." : changed());
        left.filter((e) => e[0] < ED_WT || e[0] > ED_WT + 5).forEach(apply);
        return;
      }
    }
  } catch (e) { unlink(); log(`The FM-1 lost the last edits: ${e.message}. "Load from FM-1" links it again.`, true); }
  pumping = false;
}
const idle = async () => { while (pumping || queue.length) await wait(10); };

function unlink() { link.on = false; queue.length = 0; show(); }
function show() {
  const o = out();
  $("dev").textContent = !o ? "not connected" : link.on ? "linked: edits are heard at once" : "not linked to this sound";
  $("dev").className = link.on ? "on" : "";
  $("read").disabled = !o || !!busy;
  $("push").disabled = !o || !!busy || link.on;
  $("save").disabled = !!busy;
  skin.classList.toggle("busy", !!busy || !E);
  redraw();
}
async function working(f) {                               /* the page waits for the FM-1 meanwhile */
  if (busy) return false;
  busy = 1;
  show();
  try { await f(); return true; } catch (e) { log(e.message[0].toUpperCase() + e.message.slice(1) + ".", true); return false; } finally { busy = 0; show(); }
}

async function receive() {                                /* the patch playing as an .fxp: 0F 2, then 10 piece by piece */
  const a = await ask(0x0F, [2, 0, 0], 5000);
  if (a.status) return null;
  const size = a.rest[0] | a.rest[1] << 7 | a.rest[2] << 14 | a.rest[3] << 21, data = new Uint8Array(size);
  for (let k = 0, at = 0; at < size; k++) {
    const c = await ask(0x10, [k & 0x7F, k >> 7], 5000);
    if (c.status || (c.rest[0] | c.rest[1] << 7) !== k) return null;   /* (another patch was loaded: from the start) */
    const d = dec7(c.rest.slice(2));
    data.set(d.slice(0, size - at), at);
    at += d.length;
    if (k % 8 === 0) log(`Loading the FM-1's sound… ${Math.round(100 * at / size)}%`);
  }
  return data;
}
function took(s) { Object.assign(link, { on: true, gen: s.gen, off: (s.sum - ours()) & 0xFFFFFFF, patch: s.patch, slot: s.slot, cpu: s.cpu, voices: s.voices, odd: -1 }); }
function fresh() { undos = []; redos = []; gesture = null; dirty = false; synthHas = false; view.arm = false; if (sound === "web") armSynth(); }

const changed = () => table ? "The FM-1 loaded the wavetable." : "The FM-1 changed its patch: here it is.";
/* the FM-1's sound to the page; keep: the same patch as here, a value or a table changed there (undo still holds) */
async function read(why, keep) {
  keep = keep || table;
  await working(async () => {
    unlink();
    for (let n = 0; n < 6; n++) {
      let s;
      try { s = await state(); } catch (e) {
        if (!/answer/.test(e.message)) throw e;
        let old = false;
        try { await ask(0x09, [], 1500); old = true; } catch (x) { /* nothing there */ }
        throw new Error(old ? "this FM-1's SurgeFM is older than the editor: install the newest build, then load again" : "the FM-1 did not answer (is SurgeFM running?)");
      }
      const b = await receive();
      if (!b) { await wait(100); continue; }
      const t = await state();
      if (t.gen !== s.gen || t.sum !== s.sum) continue;   /* (it changed meanwhile: again) */
      const bad = loadBytes(b);
      if (bad) throw new Error("the FM-1's sound did not load: " + bad);
      took(t);
      if (keep) { gesture = null; dirty = true; synthHas = false; } else fresh();
      table = false;
      log(why || `"${str(E.e_str(0))}" is the FM-1's sound now, on this page.`);
      return;
    }
    throw new Error("the FM-1's sound could not be read: it kept changing, or it has more settings changed than SurgeFM can store");
  });
}

async function sendPatch() {                              /* this page's patch played there (01 0, 02, 03) */
  const data = fxp();
  const chk = (a) => { if (a.status) throw new Error("not sent: " + (STATUS[a.status] || a.status)); };
  const before = await state();
  chk(await ask(0x01, [0]));
  for (let n = 0, i = 0; i < data.length; n++, i += CHUNK) chk(await ask(0x02, [n & 0x7F, ...enc7(data.subarray(i, i + CHUNK))]));
  chk(await ask(0x03));
  let s = await state();
  for (let k = 0; k < 40 && s.gen === before.gen; k++) { await wait(50); s = await state(); }
  took(s);
}

/* the FM-1 watched: another patch chosen there, or a knob turned (once it rests), is read again */
async function watch() {
  if (link.on && !busy && !gesture && !queue.length && !pumping && !document.hidden) {
    try {
      const mine = ours(), s = await state();
      if (!link.on || busy || gesture || queue.length || pumping || mine !== ours()) { /* (edited meanwhile) */ }
      else if (s.gen !== link.gen) await read(changed());
      else {
        const d = (s.sum - ours() - link.off) & 0xFFFFFFF;
        Object.assign(link, { cpu: s.cpu, voices: s.voices, patch: s.patch, slot: s.slot });
        if (d && link.odd === s.sum) await read("Changed on the FM-1's knobs: read again.", true);
        else link.odd = d ? s.sum : -1;
        redraw();
      }
    } catch (e) { if (link.on) { unlink(); log(`The FM-1 is not there any more: ${e.message}.`, true); } }
  }
  setTimeout(watch, 600);
}

function wtStep(d) {
  if (!link.on) { log("The wavetables are the FM-1's: link it to choose one.", true); return; }
  const id = ED_WT + sc() * 3 + view.osc;
  table = true;
  queue.push([id, d < 0 ? -2147483648 : 0, 0, 0]);
  pump();
  log("The FM-1 loads the table…");
}
async function jog(d) {
  if (!link.on || busy) return;
  if (dirty && !confirm("The edits to this sound are not saved. Go to another patch?")) return;
  await idle();
  const n = link.patch + d;
  if (n < 0) return;
  out().send([0xB0, 0, n >> 7]);
  out().send([0xB0, 32, 0]);
  out().send([0xC0, n & 0x7F]);
  dirty = false;
}

$("read").onclick = () => { table = false; if (!dirty || link.on || confirm("Replace the sound on this page with the FM-1's?")) read(); };
$("push").onclick = () => working(async () => { await sendPatch(); log(`The FM-1 plays "${str(E.e_str(0))}" now (not saved).`); });

/* ---------------------------------------------------------------- save to a user slot (13) */
let slots = [];
async function openSave() {
  if (busy) return;
  if (!out()) { log("No FM-1 to save to: connect it, or export the sound as a .fxp file.", true); return; }
  const ok = await working(async () => {
    log("Reading the FM-1's user slots…");
    slots = [];
    for (let i = 0, n = 1; i < n; i++) {
      const a = await ask(0x0E, [1, i & 0x7F, i >> 7]);
      n = a.rest[0] | a.rest[1] << 7;
      const t = String.fromCharCode(...a.rest.slice(4)).split("\0");
      slots.push([t[0] || "", t[1] || ""]);
    }
    log("");
  });
  if (!ok) return;
  $("sname").value = str(E.e_str(0)); $("scat").value = str(E.e_str(1));
  $("cats").innerHTML = [...new Set(["Basses", "Brass", "Drums", "FX", "Keys", "Leads", "Pads", "Plucks", "Polysynths", "Sequences", "Strings", "Winds", ...slots.map((s) => s[1])])].filter(Boolean).sort().map((c) => `<option value="${esc(c)}">`).join("");
  const empty = slots.findIndex((s) => !s[0]), at = link.on && link.slot ? link.slot - 1 : empty < 0 ? 0 : empty;
  $("slots").innerHTML = slots.map((s, i) => `<label><input type="radio" name="slot" value="${i}"${i === at ? " checked" : ""}><i>${i + 1}</i> ${s[0] ? esc(s[0]) : "<i>empty</i>"}</label>`).join("");
  slotMsg();
  $("sdlg").showModal();
  $("slots").querySelector(":checked").scrollIntoView({ block: "center" });
  $("sname").select();
}
const chosenSlot = () => Number($("slots").querySelector(":checked").value);
function slotMsg() { const s = slots[chosenSlot()][0]; $("smsg").textContent = s ? `Replaces "${s}" in slot ${chosenSlot() + 1}.` : ""; $("sok").textContent = s ? "Replace" : "Save"; }
$("slots").onchange = slotMsg;
$("save").onclick = openSave;
$("scancel").onclick = () => $("sdlg").close();
$("sname").onkeydown = $("scat").onkeydown = (ev) => { if (ev.key === "Enter") { ev.preventDefault(); $("sok").click(); } };
const plain = (s) => s.normalize("NFD").replace(/[^\x20-\x7e]/g, "").trim();   /* (the FM-1's letters) */
$("sok").onclick = async () => {
  const nm = plain($("sname").value), ct = plain($("scat").value), slot = chosenSlot(), by = [...nm, "\0", ...ct, "\0"].map((c) => c.charCodeAt(0));
  if (!nm) { $("smsg").textContent = "Give it a name."; $("sname").focus(); return; }
  $("sdlg").close();
  await idle();
  await working(async () => {
    if (!link.on) await sendPatch();
    log("Saving…");
    let a = null;
    for (let k = 0; k < 40 && (!a || a.status === 3); k++) { if (a) await wait(60); a = await ask(0x13, [link.gen, slot, ...by], 8000); }
    if (a.status && a.status !== 8) { if (a.status === 4) unlink(); throw new Error("not saved: " + (STATUS[a.status] || a.status) + (a.status === 4 ? " on the FM-1 now. Send this sound, then save" : "")); }
    const puts = (p, s, n) => { const m = new Uint8Array(mem(), p, n); m.fill(0); [...s].slice(0, n - 1).forEach((c, i) => { m[i] = c.charCodeAt(0); }); };
    puts(E.e_str(0), nm, 32); puts(E.e_str(1), ct, 24);
    took(await state());
    dirty = false;
    log(a.status === 8 ? `"${nm}" is in user slot ${slot + 1}, but not its wavetable: the FM-1's screen asks which stored one may go.` : `"${nm}" is saved in user slot ${slot + 1}.`, a.status === 8);
  });
};

/* ---------------------------------------------------------------- files */
$("open").onclick = () => $("file").click();
async function openFile(f) {
  if (!f || busy) return;
  if (dirty && !confirm("The edits to this sound are not saved. Open the file?")) return;
  const bad = loadBytes(new Uint8Array(await f.arrayBuffer()));
  if (bad) { log(`${f.name} did not load: ${bad}.`, true); return; }
  unlink();
  fresh();
  log(`${f.name} is on this page` + (out() ? '; "Send to FM-1" plays it there.' : "."));
}
$("file").onchange = () => { openFile($("file").files[0]); $("file").value = ""; };
addEventListener("dragover", (ev) => ev.preventDefault());
addEventListener("drop", (ev) => { ev.preventDefault(); openFile(ev.dataTransfer.files[0]); });
$("export").onclick = () => {
  const a = document.createElement("a");
  a.href = URL.createObjectURL(new Blob([fxp()]));
  a.download = (str(E.e_str(0)) || "SurgeFM patch").replace(/[\\/:*?"<>|]/g, "_") + ".fxp";
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 10000);
};

/* ================================================================ the keyboard: the FM-1, or the engine in the page */
const synth = new SurgeSynth();
let sound = "web", synthHas = false, octave = 4;
const held = new Map();
let arming = null;
function armSynth() {                                     /* the page's patch into the browser's engine */
  return arming || (arming = (async () => {
    try {
      await synth.start();
      while (!synthHas) { synthHas = true; await synth.load(fxp()); }   /* (edits from here on follow it) */
      return true;
    } catch (e) { synthHas = false; log("The browser does not play it: " + e.message, true); return false; } finally { arming = null; }
  })());
}
async function note(on, k) {
  if (sound === "fm1") { if (out()) out().send([on ? 0x90 : 0x80, k, on ? 100 : 0]); return; }
  if (on && (!synthHas || !synth.running()) && !(await armSynth())) return;
  if (on && !held.has(k)) return;                         /* (let go while the engine started) */
  synth.midi([on ? 0x90 : 0x80, k, on ? 100 : 0]);
}
function keyDown(k, who) { if (k < 0 || k > 127 || held.has(k)) return; held.set(k, who); const e = $("keys").querySelector(`[data-k="${k}"]`); if (e) e.classList.add("on"); note(1, k); }
function keyUp(who) { for (const [k, w] of held) if (w === who) { held.delete(k); const e = $("keys").querySelector(`[data-k="${k}"]`); if (e) e.classList.remove("on"); note(0, k); } }
function buildKeys() {
  const n = 35, w = 100 / n;                              /* five octaves from C2 */
  let x = 0;
  for (let k = 36; k < 96; k++) {
    const b = [1, 3, 6, 8, 10].includes(k % 12), d = document.createElement("div");
    d.dataset.k = k;
    d.className = b ? "b" : "";
    d.style.cssText = b ? `left:${x * w - w * .3}%;width:${w * .6}%` : `left:${x++ * w}%;width:${w}%`;
    $("keys").append(d);
  }
  const at = (ev) => { const e = document.elementFromPoint(ev.clientX, ev.clientY); return e && e.dataset && e.parentNode === $("keys") ? Number(e.dataset.k) : -1; };
  $("keys").onpointerdown = (ev) => { ev.preventDefault(); $("keys").setPointerCapture(ev.pointerId); keyDown(at(ev), ev.pointerId); };
  $("keys").onpointermove = (ev) => { const who = ev.pointerId; if (![...held.values()].includes(who)) return; const k = at(ev); if (held.get(k) === who || k < 0) return; keyUp(who); keyDown(k, who); };
  $("keys").onpointerup = $("keys").onpointercancel = (ev) => keyUp(ev.pointerId);
}
const PIANO = "awsedftgyhujk";
document.addEventListener("keydown", (ev) => {
  if ((ev.ctrlKey || ev.metaKey) && ev.key.toLowerCase() === "z" && !ev.target.matches("input")) { ev.preventDefault(); if (ev.shiftKey) redo(); else undo(); return; }
  if (ev.key === "Escape" && view.arm) { view.arm = false; redraw(); return; }
  if (ev.ctrlKey || ev.metaKey || ev.altKey || ev.repeat || ev.target.matches("input, select") || $("sdlg").open || !$("menu").hidden) return;
  const k = ev.key.toLowerCase(), i = PIANO.indexOf(k);
  if (k === "z") octave = Math.max(0, octave - 1); else if (k === "x") octave = Math.min(8, octave + 1);
  else if (i >= 0 && k.length === 1) keyDown(12 * (octave + 1) + i, "key" + k);
});
document.addEventListener("keyup", (ev) => keyUp("key" + ev.key.toLowerCase()));
addEventListener("blur", () => { for (const w of new Set(held.values())) keyUp(w); });
function setSound(v) { for (const w of new Set(held.values())) keyUp(w); sound = v; $("where").value = v; if (v !== "web") synth.off(); }
$("where").onchange = () => setSound($("where").value);

/* ================================================================ start */
let scale = 1;
function fit() {
  scale = Math.max(1, Math.min(2, ($("fit").clientWidth - 16) / 904, Math.max(1, (innerHeight - 190) / 569)));
  skin.style.transform = `scale(${scale})`;
  $("size").style.width = $("keys").style.width = 904 * scale + "px";
  $("size").style.height = 569 * scale + "px";
}
addEventListener("resize", fit);

function listPorts() {
  const sel = $("out"), had = sel.value;
  sel.innerHTML = "";
  sel.add(new Option(midi.outputs.size ? "none chosen" : "none found", ""));
  for (const o of midi.outputs.values()) sel.add(new Option(o.name, o.id));
  if (had && midi.outputs.get(had)) sel.value = had;
  else for (const o of midi.outputs.values()) if (ISFM1.test(o.name)) { sel.value = o.id; break; }
  for (const i of midi.inputs.values()) i.onmidimessage = onMessage;
  if (sel.value !== had) chosePort();
  show();
}
function chosePort() {
  unlink();
  setSound(out() ? "fm1" : "web");
  if (!out()) return;
  if (dirty) log('The FM-1 is there. "Load from FM-1" brings its sound; "Send to FM-1" plays this one on it.'); else read();
}
$("out").onchange = chosePort;

(async () => {
  try {
    const t = atob(ENGINE_WASM), w = new Uint8Array(t.length);
    for (let i = 0; i < t.length; i++) w[i] = t.charCodeAt(i);
    E = (await WebAssembly.instantiate(w, {})).instance.exports;
    E.e_init();
    E.e_new();
    new Int32Array(mem(), E.e_consts(), KN.length).forEach((v, i) => { K[KN[i]] = v; });
  } catch (e) { log("The engine did not start: " + e.message, true); return; }
  build();
  buildKeys();
  fit();
  show();
  if (!navigator.requestMIDIAccess) { setSound("web"); log("This browser has no Web MIDI: open a .fxp and play it here; for the FM-1 use Chrome or Edge.", true); return; }
  setSound("web");
  try {
    midi = await navigator.requestMIDIAccess({ sysex: true });
    midi.onstatechange = listPorts;
    listPorts();
    if (!out()) log("No FM-1 found: connect it over USB. Meanwhile, open a .fxp or start from this Init sound, and play it here.");
    watch();
  } catch (e) { log("MIDI was refused: allow it, SysEx too, and reload for the FM-1.", true); }
})();
