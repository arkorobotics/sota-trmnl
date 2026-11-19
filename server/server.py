#!/usr/bin/env python3
"""
SOTA spots for TRMNL — a tiny "Bring Your Own Server" (BYOS) for one device.

The TRMNL wakes every REFRESH_SECONDS, asks GET /api/display what to show, and
only redraws the e-ink panel when the returned `filename` differs from the one
it is already showing. This server polls the SOTA API in the background and
names each image after a hash of the rows on it, so the panel redraws only when
the spot list actually changes (a new spot arrives, or one is edited/removed).

Run:  pip install -r requirements.txt && python3 server.py
Then point the device's "API server" (Wi-Fi portal > Advanced > Server) at
http://<this-machine-LAN-IP>:<PORT>
"""

import hashlib
import io
import json
import os
import sys
import threading
import time
import urllib.request
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse

from PIL import Image, ImageDraw, ImageFont


# ---------------------------------------------------------------- config ----

def env(name, default=""):
    return os.environ.get(name, default).strip()


def env_list(name, upper=False, lower=False):
    items = [s.strip() for s in env(name).split(",") if s.strip()]
    if upper:
        items = [s.upper() for s in items]
    if lower:
        items = [s.lower() for s in items]
    return items


PORT = int(env("PORT", "2300"))
PUBLIC_URL = env("PUBLIC_URL").rstrip("/")          # optional; else taken from the Host header
REFRESH_SECONDS = int(env("REFRESH_SECONDS", "30"))  # how often the device wakes and asks
SOTA_POLL_SECONDS = int(env("SOTA_POLL_SECONDS", "15"))
ALERTS_POLL_SECONDS = int(env("ALERTS_POLL_SECONDS", "300"))
VIEW = "alerts" if env("VIEW", "spots").lower().startswith("alert") else "spots"
SPOT_COUNT = int(env("SPOT_COUNT", "40"))            # how many recent spots to ask SOTA for
BAND_FILTER = env_list("BANDS", lower=True)         # e.g. "40m,20m,2m"
MODE_FILTER = env_list("MODES", upper=True)         # e.g. "CW,SSB,FM"
PREFIX_FILTER = env_list("PREFIXES", upper=True)    # e.g. "W7,HB9" — callsign or summit prefix
EXCLUDE_RBN = env("EXCLUDE_RBN").lower() in ("1", "true", "yes")
HIGHLIGHT_NEW = env("HIGHLIGHT_NEW", "yes").lower() in ("1", "true", "yes")
WIDTH = int(env("WIDTH", "800"))
HEIGHT = int(env("HEIGHT", "480"))
FONT_PATH = env("FONT_PATH")
BOLD_FONT_PATH = env("BOLD_FONT_PATH")

SPOTS_URL = f"https://api-db2.sota.org.uk/api/spots/{SPOT_COUNT}/all/all"
ALERTS_URL = "https://api-db2.sota.org.uk/api/alerts"
USER_AGENT = "trmnl-sota-byos/1.0"

BANDS = [
    ("160m", 1800, 2000), ("80m", 3500, 4000), ("60m", 5250, 5450),
    ("40m", 7000, 7300), ("30m", 10100, 10150), ("20m", 14000, 14350),
    ("17m", 18068, 18168), ("15m", 21000, 21450), ("12m", 24890, 24990),
    ("10m", 28000, 29700), ("6m", 50000, 54000), ("4m", 70000, 70500),
    ("2m", 144000, 148000), ("1.25m", 219000, 225000), ("70cm", 420000, 450000),
    ("33cm", 902000, 928000), ("23cm", 1240000, 1300000),
]
MONTHS = "Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec".split()


def log(*args):
    print(datetime.now().strftime("%H:%M:%S"), *args, flush=True)


# ------------------------------------------------------------ SOTA data ----

def fetch_json(url):
    req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT, "Accept": "application/json"})
    with urllib.request.urlopen(req, timeout=15) as resp:
        return json.load(resp)


def band_for(khz):
    for name, lo, hi in BANDS:
        if lo <= khz <= hi:
            return name
    return ""


def matches_prefix(ref, call):
    """Prefix matches the start of the summit ref or of any /-separated callsign segment."""
    if not PREFIX_FILTER:
        return True
    ref = (ref or "").upper()
    segs = (call or "").upper().split("/")
    return any(ref.startswith(p) or any(s.startswith(p) for s in segs) for p in PREFIX_FILTER)


def parse_time(s):
    try:
        return datetime.fromisoformat(str(s).replace("Z", "+00:00")).astimezone(timezone.utc)
    except (TypeError, ValueError):
        return None


def transform_spots(raw):
    spots = []
    for s in raw or []:
        if not isinstance(s, dict) or s.get("callsign") == "DEPRECATED":
            continue
        if str(s.get("type") or "").upper() == "TEST":
            continue
        rbn = str(s.get("callsign") or "").upper() == "RBNHOLE"
        if EXCLUDE_RBN and rbn:
            continue
        try:
            khz = float(s.get("frequency") or 0) * 1000
        except (TypeError, ValueError):
            khz = 0
        band = band_for(khz)
        mode = str(s.get("mode") or "").upper()
        if BAND_FILTER and band.lower() not in BAND_FILTER:
            continue
        if MODE_FILTER and mode not in MODE_FILTER:
            continue
        if not matches_prefix(s.get("summitCode"), s.get("activatorCallsign")):
            continue
        t = parse_time(s.get("timeStamp"))
        spots.append({
            "id": s.get("id"),
            "utc": t.strftime("%H%M") if t else "",
            "activator": s.get("activatorCallsign") or "",
            "freq": f"{khz:.1f}" if khz else "",
            "mode": mode,
            "reference": s.get("summitCode") or "",
            "summit": s.get("summitName") or "",
            "pts": "" if s.get("points") is None else str(s.get("points")),
            "type": str(s.get("type") or "").upper(),   # e.g. QRT
            "ts": t.timestamp() if t else 0,
        })
    spots.sort(key=lambda x: x["ts"], reverse=True)
    return spots[:30]


def transform_alerts(raw):
    now = time.time()
    alerts = []
    for a in raw or []:
        if not isinstance(a, dict) or a.get("associationCode") == "DEPRECATED":
            continue
        t = parse_time(a.get("dateActivated"))
        if not t or t.timestamp() <= now:
            continue
        ref = (a.get("associationCode") + "/" if a.get("associationCode") else "") + (a.get("summitCode") or "")
        if not matches_prefix(ref, a.get("activatingCallsign")):
            continue
        details = str(a.get("summitDetails") or "")
        pts = ""
        for tok in details.replace(",", " ").split():
            if tok.isdigit():
                pts = tok
        alerts.append({
            "when": f"{MONTHS[t.month - 1]} {t.day} {t:%H:%M}",
            "activator": a.get("activatingCallsign") or "",
            "reference": ref,
            "summit": details.split(",")[0].strip(),
            "freqs": str(a.get("frequency") or "").strip(),
            "pts": pts,
            "ts": t.timestamp(),
        })
    alerts.sort(key=lambda x: x["ts"])
    return alerts[:30]


# ------------------------------------------------------------- rendering ----

FONT_CANDIDATES = [
    # (regular, bold)
    ("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"),
    ("/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"),
    ("/System/Library/Fonts/Supplemental/Arial.ttf", "/System/Library/Fonts/Supplemental/Arial Bold.ttf"),
    ("/Library/Fonts/Arial.ttf", "/Library/Fonts/Arial Bold.ttf"),
    ("C:/Windows/Fonts/arial.ttf", "C:/Windows/Fonts/arialbd.ttf"),
]


def _find_fonts():
    if FONT_PATH:
        return FONT_PATH, BOLD_FONT_PATH or FONT_PATH
    for reg, bold in FONT_CANDIDATES:
        if os.path.exists(reg):
            return reg, bold if os.path.exists(bold) else reg
    return None, None


_REG, _BOLD = _find_fonts()


def font(size, bold=False):
    path = _BOLD if bold else _REG
    if path:
        return ImageFont.truetype(path, size)
    return ImageFont.load_default(size=size)  # Pillow >= 10.1


F_TITLE = font(26, bold=True)
F_SUB = font(18)
F_HEAD = font(15, bold=True)
F_ROW = font(20)
F_ROW_B = font(20, bold=True)
F_BIG = font(28)

BLACK, WHITE = 0, 1
PAD = 16
HEADER_H = 50
COLHEAD_H = 28
ROW_H = 31


def text_w(draw, s, f):
    return draw.textlength(s, font=f)


def fit(draw, s, f, width):
    """Truncate s with an ellipsis so it fits in width pixels."""
    if text_w(draw, s, f) <= width:
        return s
    while s and text_w(draw, s + "…", f) > width:
        s = s[:-1]
    return (s.rstrip() + "…") if s else ""


SPOT_COLS = [  # key, label, width, align
    ("utc", "UTC", 62, "l"),
    ("activator", "ACTIVATOR", 150, "l"),
    ("freq", "kHz", 104, "r"),
    ("mode", "MODE", 70, "l"),
    ("reference", "SUMMIT", 132, "l"),
    ("summit", "NAME", None, "l"),   # flexible
    ("pts", "PTS", 42, "r"),
]
ALERT_COLS = [
    ("when", "WHEN", 140, "l"),
    ("activator", "ACTIVATOR", 150, "l"),
    ("reference", "SUMMIT", 140, "l"),
    ("summit", "NAME", None, "l"),
    ("freqs", "FREQS", 150, "l"),
]
GAP = 12


def layout(cols):
    fixed = sum(w for _, _, w, _ in cols if w) + GAP * (len(cols) - 1)
    flex = max(40, WIDTH - 2 * PAD - fixed)
    x, out = PAD, []
    for key, label, w, align in cols:
        w = w or flex
        out.append((key, label, x, w, align))
        x += w + GAP
    return out


def render(view, rows, subtitle, new_ids=frozenset(), message=None):
    img = Image.new("1", (WIDTH, HEIGHT), WHITE)
    d = ImageDraw.Draw(img)

    # Header: title left, subtitle right, rule underneath.
    d.text((PAD, HEADER_H // 2), "Summits On The Air", font=F_TITLE, fill=BLACK, anchor="lm")
    d.text((WIDTH - PAD, HEADER_H // 2), subtitle, font=F_SUB, fill=BLACK, anchor="rm")
    d.rectangle([0, HEADER_H - 3, WIDTH, HEADER_H - 1], fill=BLACK)

    if message or not rows:
        d.text((WIDTH // 2, (HEIGHT + HEADER_H) // 2), message or ("No recent spots" if view == "spots" else "No upcoming alerts"),
               font=F_BIG, fill=BLACK, anchor="mm")
        return img

    cols = layout(SPOT_COLS if view == "spots" else ALERT_COLS)
    y = HEADER_H + 4
    for key, label, x, w, align in cols:
        if align == "r":
            d.text((x + w, y + COLHEAD_H // 2), label, font=F_HEAD, fill=BLACK, anchor="rm")
        else:
            d.text((x, y + COLHEAD_H // 2), label, font=F_HEAD, fill=BLACK, anchor="lm")
    y += COLHEAD_H
    d.line([PAD, y, WIDTH - PAD, y], fill=BLACK, width=1)

    max_rows = (HEIGHT - y - 4) // ROW_H
    for i, row in enumerate(rows[:max_rows]):
        top = y + i * ROW_H
        is_new = row.get("id") in new_ids
        fg = BLACK
        if is_new:  # inverted row marks spots that arrived since the last screen
            d.rectangle([PAD - 6, top + 2, WIDTH - PAD + 6, top + ROW_H - 1], fill=BLACK)
            fg = WHITE
        elif i % 2 == 1:  # light dotted zebra striping that survives 1-bit
            for yy in range(top + 3, top + ROW_H - 1, 3):
                for xx in range(PAD - 6 + (yy // 3) % 2 * 2, WIDTH - PAD + 6, 4):
                    d.point((xx, yy), fill=BLACK)
        cy = top + ROW_H // 2 + 1
        for key, _, x, w, align in cols:
            val = str(row.get(key, ""))
            if key == "activator" and row.get("type") == "QRT":
                val += " QRT"
            f = F_ROW_B if key == "activator" else F_ROW
            val = fit(d, val, f, w)
            if not val:
                continue
            if align == "r":
                d.text((x + w, cy), val, font=f, fill=fg, anchor="rm")
            else:
                d.text((x, cy), val, font=f, fill=fg, anchor="lm")
    return img


def to_bmp(img):
    buf = io.BytesIO()
    img.save(buf, format="BMP")  # 1-bit, 800x480 — the format TRMNL firmware has always accepted
    return buf.getvalue()


def to_png(img):
    buf = io.BytesIO()
    img.save(buf, format="PNG")
    return buf.getvalue()


# ----------------------------------------------------------------- state ----

class Screen:
    """The current image plus a content-derived filename."""

    def __init__(self):
        self.lock = threading.Lock()
        self.filename = None
        self.bmp = b""
        self.png = b""
        self.images = {}          # filename -> bmp bytes (last few, so in-flight downloads still work)
        self.spots = None
        self.alerts = None
        self.shown_ids = None     # spot ids on the previous distinct screen
        self.new_ids = frozenset()
        self.last_key = None
        self.last_error = None

    def publish(self, key, img):
        """Swap in a new image only if what it shows changed."""
        if key == self.last_key:
            return False
        digest = hashlib.sha1(key.encode()).hexdigest()[:12]
        filename = f"sota-{digest}"
        bmp = to_bmp(img)
        with self.lock:
            self.last_key = key
            self.filename = filename
            self.bmp = bmp
            self.png = to_png(img)
            self.images[filename] = bmp
            while len(self.images) > 5:
                self.images.pop(next(iter(self.images)))
        return True


screen = Screen()


def rebuild():
    if VIEW == "spots":
        if screen.spots is None:
            img = render(VIEW, [], "Recent Spots", message=screen.last_error or "Loading spots…")
            screen.publish("loading:" + str(screen.last_error), img)
            return
        rows = screen.spots
        ids = [r["id"] for r in rows]
        key = json.dumps([[r[k] for k in ("id", "utc", "activator", "freq", "mode", "reference", "type")] for r in rows])
        if key == screen.last_key:
            return
        if HIGHLIGHT_NEW and screen.shown_ids is not None:
            screen.new_ids = frozenset(i for i in ids if i not in screen.shown_ids)
        screen.shown_ids = set(ids)
        newest = rows[0]["utc"] + "Z" if rows and rows[0]["utc"] else ""
        sub = "Recent Spots" + (f" · latest {newest}" if newest else "")
        # The key decides the filename; the highlight only changes when the key does.
        if screen.publish(key, render(VIEW, rows, sub, new_ids=screen.new_ids)):
            log(f"new screen: {len(rows)} spots, {len(screen.new_ids)} new -> {screen.filename}")
    else:
        if screen.alerts is None:
            screen.publish("loading:" + str(screen.last_error),
                           render(VIEW, [], "Upcoming Alerts", message=screen.last_error or "Loading alerts…"))
            return
        rows = screen.alerts
        key = json.dumps([[r[k] for k in ("when", "activator", "reference", "freqs")] for r in rows])
        if screen.publish(key, render(VIEW, rows, "Upcoming Alerts")):
            log(f"new screen: {len(rows)} alerts -> {screen.filename}")


def poller():
    next_alerts = 0
    while True:
        try:
            if VIEW == "spots":
                screen.spots = transform_spots(fetch_json(SPOTS_URL))
            elif time.time() >= next_alerts:
                screen.alerts = transform_alerts(fetch_json(ALERTS_URL))
                next_alerts = time.time() + ALERTS_POLL_SECONDS
            screen.last_error = None
        except Exception as e:  # keep showing the last good screen
            screen.last_error = "SOTA API unreachable"
            log("fetch failed:", e)
        try:
            rebuild()
        except Exception as e:
            log("render failed:", e)
        time.sleep(SOTA_POLL_SECONDS)


# ------------------------------------------------------------------ HTTP ----

class Handler(BaseHTTPRequestHandler):
    server_version = "trmnl-sota"

    def base_url(self):
        if PUBLIC_URL:
            return PUBLIC_URL
        host = self.headers.get("Host") or f"localhost:{PORT}"
        return f"http://{host}"

    def send(self, code, body, ctype="application/json"):
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode()
        elif isinstance(body, str):
            body = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def do_HEAD(self):
        self.do_GET()

    def do_GET(self):
        path = urlparse(self.path).path
        mac = self.headers.get("ID", "")

        if path == "/api/setup":
            # First contact after the device is pointed at this server.
            log(f"setup from {mac or self.client_address[0]}")
            return self.send(200, {
                "status": 200,
                "api_key": "sota-byos",
                "friendly_id": "SOTA01",
                "image_url": f"{self.base_url()}/images/{screen.filename}.bmp",
                "message": "Registered with SOTA BYOS",
            })

        if path == "/api/display":
            batt = self.headers.get("Battery-Voltage", "?")
            rssi = self.headers.get("RSSI", "?")
            fw = self.headers.get("FW-Version", "?")
            with screen.lock:
                fn = screen.filename
            log(f"display poll  fw={fw} batt={batt}V rssi={rssi} -> {fn}")
            return self.send(200, {
                "status": 0,
                "image_url": f"{self.base_url()}/images/{fn}.bmp",
                "filename": fn,                 # unchanged filename => device skips the redraw
                "refresh_rate": REFRESH_SECONDS,
                "update_firmware": False,
                "firmware_url": None,
                "reset_firmware": False,
                "special_function": "identify",
            })

        if path.startswith("/images/") and path.endswith(".bmp"):
            name = path[len("/images/"):-len(".bmp")]
            with screen.lock:
                data = screen.images.get(name) or screen.bmp
            return self.send(200, data, "image/bmp")

        if path in ("/", "/preview", "/preview.png"):
            if path == "/":
                return self.send(200, PREVIEW_HTML, "text/html; charset=utf-8")
            with screen.lock:
                data = screen.png
            return self.send(200, data, "image/png")

        if path == "/healthz":
            return self.send(200, {"ok": True, "filename": screen.filename, "error": screen.last_error})

        self.send(404, {"error": "not found"})

    def do_POST(self):
        path = urlparse(self.path).path
        length = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(length) if length else b""
        if path == "/api/log":
            log("device log:", body[:2000].decode(errors="replace"))
            return self.send(204, b"")
        self.send(404, {"error": "not found"})

    def log_message(self, fmt, *args):  # quieter default access log
        pass


PREVIEW_HTML = """<!doctype html><meta charset=utf-8><meta name=viewport content="width=device-width">
<title>SOTA TRMNL preview</title>
<body style="margin:0;background:#888;display:grid;place-items:center;min-height:100vh">
<img id=i src="/preview.png" style="max-width:100%;image-rendering:pixelated;border:12px solid #222;border-radius:8px">
<script>setInterval(()=>{i.src='/preview.png?'+Date.now()},5000)</script>"""


def main():
    log(f"SOTA BYOS: view={VIEW} refresh={REFRESH_SECONDS}s sota_poll={SOTA_POLL_SECONDS}s "
        f"bands={BAND_FILTER or 'all'} modes={MODE_FILTER or 'all'} prefixes={PREFIX_FILTER or 'all'} "
        f"exclude_rbn={EXCLUDE_RBN} font={_REG or 'Pillow default'}")
    rebuild()  # "Loading…" screen so the device has something on first contact
    threading.Thread(target=poller, daemon=True).start()
    httpd = ThreadingHTTPServer(("0.0.0.0", PORT), Handler)
    log(f"listening on http://0.0.0.0:{PORT}  (preview at http://localhost:{PORT}/)")
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        sys.exit(0)


if __name__ == "__main__":
    main()
