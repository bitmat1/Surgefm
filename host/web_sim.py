#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The web pages against the simulated FM-1: serves web/ on localhost with a stand-in for Web MIDI put into each page,
whose one port is the simulator run with --serve, in real time (built here from a copy of app/ with fm1-base's companion
services on, which --serve needs: build/web_sim). Open http://localhost:8766/editor.html
  python3 host/web_sim.py [PORT]
/sim?turn=ROLE,N and /sim?expect=WHAT,VALUE reach the simulator too (a knob turned there, a check)."""
import http.server, json, os, pathlib, shutil, subprocess, sys, threading, time, urllib.parse

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "build" / "web_sim"
SHIM = """<script>(() => {
  const inp = { id: "i", name: "SurgeFM1 (simulated)", onmidimessage: null };
  let last = Promise.resolve();
  const go = (b) => { last = last.then(async () => {
    const r = await (await fetch("/sx", { method: "POST", body: JSON.stringify(b) })).json();
    for (const f of r) if (inp.onmidimessage) inp.onmidimessage({ data: Uint8Array.from(f) }); }); };
  const outp = { id: "o", name: "SurgeFM1 (simulated)", send: (d) => go(Array.from(d)) };
  navigator.requestMIDIAccess = async () => ({ inputs: new Map([["i", inp]]), outputs: new Map([["o", outp]]), onstatechange: null });
})();</script>"""


def build():
    app = OUT / "app"
    shutil.copytree(ROOT / "app", app, dirs_exist_ok=True, ignore=shutil.ignore_patterns("build"))
    t = app / "fm1.toml"
    t.write_text("companion = true\n" + t.read_text())
    base = next(b for b in (pathlib.Path(os.environ.get("FM1_BASE", ROOT / "base")), ROOT / "../FractalScope/base")
                if (b / "tools/build.py").exists()).resolve()
    py = base / ".venv/bin/python"
    subprocess.run([py if py.exists() else "python3", base / "tools/build.py", app, "--host"], check=True)
    return app / "build/host/surgefm_host"


class Sim:
    def __init__(self):
        OUT.mkdir(parents=True, exist_ok=True)
        self.p = subprocess.Popen([build(), "--serve", OUT], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True, bufsize=1)
        self.lock = threading.Lock()
        self.at = time.monotonic()
        self.run(800)

    def cmd(self, line):
        """one command, its answer line"""
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()
        return self.p.stdout.readline().strip()

    def run(self, ms):
        self.p.stdin.write(f"run {ms}\n")
        self.p.stdin.flush()
        got = []
        while True:
            s = self.p.stdout.readline()
            if not s:
                raise RuntimeError("the simulator stopped")
            if s.startswith("sx "):
                got.append(list(bytes.fromhex(s[3:])))
            elif s.startswith("ok"):
                self.at = time.monotonic()
                return got

    def due(self):
        """the time since the last run, 250 ms at most"""
        return self.run(max(1, min(250, int((time.monotonic() - self.at) * 1000))))

    def send(self, b):
        with self.lock:
            self.due()
            if b[0] != 0xF0:
                b = (b + [0, 0])[:3]
                self.cmd(f"midi {b[2] << 24 | b[1] << 16 | b[0] << 8 | b[0] >> 4:08X}")
                return self.run(2)
            self.p.stdin.write("sx " + bytes(b).hex() + "\n")
            got = []
            for _ in range(200):                # (an answer in 1 to 2 ms, most often)
                got += self.run(2)
                if got:
                    break
            return got


class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **k):
        super().__init__(*a, directory=str(ROOT / "web"), **k)

    def log_message(self, *a):
        pass

    def reply(self, body, kind="application/json"):
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        b = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        self.reply(json.dumps(sim.send(b)).encode())

    def do_GET(self):
        u = urllib.parse.urlparse(self.path)
        if u.path == "/sim":
            a = []
            with sim.lock:
                for k, v in urllib.parse.parse_qsl(u.query):
                    a.append(sim.cmd(k + " " + v.replace(",", " ")) if k != "run" else str(len(sim.run(int(v)))))
                sim.run(30)
            self.reply(json.dumps(a).encode())
        elif u.path.endswith(".html"):
            f = ROOT / "web" / os.path.basename(u.path)
            if not f.exists():
                self.send_error(404)
                return
            self.reply(f.read_text().replace("<head>", "<head>" + SHIM, 1).encode(), "text/html; charset=utf-8")
        else:
            super().do_GET()


sim = Sim()
http.server.ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1]) if len(sys.argv) > 1 else 8766), Handler).serve_forever()
