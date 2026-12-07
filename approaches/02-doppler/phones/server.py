#!/usr/bin/env python3
"""Phone mics over Wi-Fi -> synced WAVs (approach 2, multi). Python 3 standard library only.

    python3 server.py --speaker "JBL1 0.5 -0.3 1500" --speaker "JBL2 3.5 -0.3 1800"

Friends open the printed https://<this-computer>:8443 address on their phones, type a name and
the phone's position, and tap Start. Each phone streams raw 48 kHz audio with a sample counter, so
Wi-Fi delay and stutter don't matter: the server writes every sample at its exact position (gaps
become silence). Clap once after everyone is streaming (and again before stopping).
Output: recordings/<time>/<name>.wav + scene.txt, ready for:   ../build/dopmulti recordings/<time>/scene.txt
"""
import argparse, json, os, re, socket, ssl, struct, subprocess, sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
LOCK = threading.Lock()
PHONES = {}          # id -> Phone
ARGS = None
SESSION_DIR = None


class Phone:
    def __init__(self, pid, name, x, y, rate):
        self.id, self.name, self.x, self.y, self.rate = pid, name, x, y, rate
        self.path = os.path.join(SESSION_DIR, name + ".wav")
        self.f = open(self.path, "w+b")
        self.f.write(b"\0" * 44)
        self.frames = 0             # samples written (incl. zero padding)
        self.gaps = 0
        self.level = -120.0
        self.tones = []
        self.last = time.time()
        self.header()

    def header(self):
        n = self.frames * 2
        self.f.seek(0)
        self.f.write(b"RIFF" + struct.pack("<I", 36 + n) + b"WAVEfmt " +
                     struct.pack("<IHHIIHH", 16, 1, 1, self.rate, self.rate * 2, 2, 16) +
                     b"data" + struct.pack("<I", n))
        self.f.seek(0, 2)

    def write(self, start, pcm):
        n = len(pcm) // 2
        if start > self.frames:                   # lost/late chunk: keep the timeline exact
            self.f.write(b"\0" * 2 * (start - self.frames)); self.gaps += 1; self.frames = start
        elif start < self.frames:                 # overlap (re-sent chunk): drop what we have
            skip = self.frames - start
            if skip >= n: return
            pcm = pcm[2 * skip:]; n -= skip
        self.f.write(pcm); self.frames += n
        self.header(); self.f.flush()
        self.last = time.time()

    def close(self):
        self.header(); self.f.close()


def write_scene():
    lines = ["# written by phones/server.py. Metres: x along the wall, y through it (wall at y = 0)"]
    lines += ["speaker " + s for s in ARGS.speaker]
    with LOCK:
        for p in sorted(PHONES.values(), key=lambda p: p.id):
            lines.append("mic %s %.2f %.2f %s.wav" % (p.name, p.x, p.y, p.name))
    if ARGS.area: lines.append("area " + ARGS.area)
    with open(os.path.join(SESSION_DIR, "scene.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def send(self, code, body, ctype="application/json"):
        if isinstance(body, (dict, list)): body = json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype); self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers(); self.wfile.write(body)

    def do_GET(self):
        if self.path in ("/", "/index.html"):
            with open(os.path.join(HERE, "phone.html"), "rb") as f: return self.send(200, f.read(), "text/html; charset=utf-8")
        if self.path == "/config":
            return self.send(200, {"tones": [float(s.split()[3]) for s in ARGS.speaker]})
        if self.path == "/status":
            with LOCK:
                return self.send(200, [{"name": p.name, "seconds": p.frames / p.rate, "level": p.level} for p in PHONES.values()])
        self.send(404, {"error": "not found"})

    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(n) if n else b""
        if self.path == "/start":
            d = json.loads(body or b"{}")
            name = re.sub(r"[^A-Za-z0-9_-]", "", str(d.get("name", "")))[:24] or "phone"
            with LOCK:
                taken = {p.name for p in PHONES.values()}
                base, k = name, 2
                while name in taken: name = "%s%d" % (base, k); k += 1
                pid = len(PHONES) + 1
                PHONES[pid] = Phone(pid, name, float(d.get("x", 0)), float(d.get("y", 0)), int(d.get("rate", 48000)))
            write_scene()
            print("\n+ %s joined (%.0f Hz, at x=%.2f y=%.2f)" % (name, PHONES[pid].rate, PHONES[pid].x, PHONES[pid].y))
            return self.send(200, {"id": pid, "name": name})
        if self.path.startswith("/audio"):
            try:
                pid = int(self.headers["X-Phone"]); start = int(self.headers["X-Start"])
                level = float(self.headers.get("X-Level", -120)); tones = json.loads(self.headers.get("X-Tones", "[]"))
            except (TypeError, ValueError, KeyError):
                return self.send(400, {"error": "bad headers"})
            with LOCK:
                p = PHONES.get(pid)
                if not p: return self.send(404, {"error": "unknown phone, press Start again"})
                p.write(start, body); p.level = level; p.tones = tones
            return self.send(200, {"ok": True})
        if self.path == "/stop":
            d = json.loads(body or b"{}")
            with LOCK:
                p = PHONES.get(int(d.get("id", 0)))
                if p: p.header(); p.f.flush()
            return self.send(200, {"ok": True})
        self.send(404, {"error": "not found"})


def local_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("10.255.255.255", 1)); return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        s.close()


def ensure_cert(ip):
    cert, key = os.path.join(HERE, "cert.pem"), os.path.join(HERE, "key.pem")
    if not (os.path.exists(cert) and os.path.exists(key)):
        print("making a self-signed certificate (phones will warn once: tap Advanced > Proceed)")
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "365",
                        "-keyout", key, "-out", cert, "-subj", "/CN=sonar-phones"], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return cert, key


def status_loop():
    while True:
        time.sleep(1)
        with LOCK:
            if not PHONES: continue
            parts = []
            for p in PHONES.values():
                stale = time.time() - p.last > 2
                tones = " ".join("%.0f" % t for t in p.tones)
                parts.append("%s %5.1fs %4.0fdB [%s]%s" % (p.name, p.frames / p.rate, p.level, tones, " STALLED" if stale else ""))
        sys.stdout.write("\r" + " | ".join(parts) + "   "); sys.stdout.flush()


def main():
    global ARGS, SESSION_DIR
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--speaker", action="append", default=[], metavar='"NAME X Y HZ"',
                    help="a speaker line for scene.txt (repeat per speaker), e.g. \"JBL1 0.5 -0.3 1500\"")
    ap.add_argument("--area", help='where someone can walk: "xmin ymin xmax ymax" (e.g. "-0.5 0.3 5 5")')
    ap.add_argument("--port", type=int, default=8443)
    ap.add_argument("--out", default=os.path.join(HERE, "recordings"))
    ap.add_argument("--http", action="store_true", help="plain HTTP (needs the Chrome flag, see README)")
    ARGS = ap.parse_args()
    for s in ARGS.speaker:
        if len(s.split()) != 4: ap.error('--speaker wants "NAME X Y HZ", got %r' % s)
    if not ARGS.speaker:
        ARGS.speaker = ["JBL1 0 0 1500", "JBL2 0 0 1800"]
        print("no --speaker given: assuming 1500 and 1800 Hz; fix the positions in scene.txt later")
    SESSION_DIR = os.path.join(ARGS.out, time.strftime("%Y%m%d-%H%M%S"))
    os.makedirs(SESSION_DIR, exist_ok=True)
    write_scene()
    ip = local_ip()
    srv = ThreadingHTTPServer(("0.0.0.0", ARGS.port), Handler)
    scheme = "http"
    if not ARGS.http:
        cert, key = ensure_cert(ip)
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(cert, key)
        srv.socket = ctx.wrap_socket(srv.socket, server_side=True); scheme = "https"
    print("phones: open  %s://%s:%d  (same Wi-Fi)" % (scheme, ip, ARGS.port))
    print("saving to     %s" % SESSION_DIR)
    print("Ctrl-C to finish.")
    threading.Thread(target=status_loop, daemon=True).start()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    with LOCK:
        for p in PHONES.values(): p.close()
    write_scene()
    print("\ndone. Next:  ../build/dopmulti %s" % os.path.join(SESSION_DIR, "scene.txt"))


if __name__ == "__main__":
    main()
