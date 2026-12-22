#!/usr/bin/env python3
"""
screentool.py - define, check and preview the OpenWXTTGO screens.

    screentool.py fontgen <font.otf|ttf> <px> <Name> [-o RX_FSK/src/fonts/owx]
    screentool.py check   screens/owx_disp_TFT.scr [screens/owx_disp_OLED.scr ...]
    screentool.py preview screens/owx_disp_TFT.scr [--data decode|scan|nogps|worst|all]
                          [--zoom 3] [-o build/screens]
    screentool.py sheet   screens/owx_disp_*.scr [-o build/screens/sheet.png]
    screentool.py gen     screens/owx_disp_TFT.scr screens/owx_disp_ILI9341.scr [-o RX_FSK/src/owx/OwxScreens.h]

Needs Python 3.8+ and Pillow. Everything else is in this file.

Screen files (*.scr) describe what is drawn, nothing else: key actions and
scanning live in the firmware. One file per panel size. Syntax, one item
per line, '#' starts a comment:

    target  tft 220 176 color            # name, width, height, color|mono
    font    label owx/InterMedium9.h      # alias -> GFX font header (RX_FSK/src/fonts/)
    color   card 1a2129                   # alias -> RRGGBB
    screen  Decode                        # starts a screen; items follow
      fill    bg
      panel   4 20 212 50 r=6 fill=card line=edge
      text    10 31 label muted "FREQUENCY"
      field   10 62 hero text freq w=150 align=l
      badge   168 24 44 14 accent label text type
      bar     10 150 96 6 rssi min=-125 max=-60 on=green off=edge
      hist    112 148 98 10 quality ok=green err=amber none=edge
      icon    196 3 gps
      compass 160 110 40 sondebearing fg=text bg=card arrow=accent
      line    0 160 220 160 edge

Positions are pixels. For text and field, y is the baseline (GFX font
convention), x the left edge, or the right edge / centre with align=r / c
inside a box of width w. A field prints a value from the sample data; the
check pass runs every screen against the longest value each field can take.
"""

import argparse
import glob
import math
import os
import re
import shlex
import sys

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    sys.exit("screentool needs Pillow: pip install pillow")

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTDIR = os.path.join(REPO, "RX_FSK", "src", "fonts")

# --------------------------------------------------------------- sample data

# Each field: (scan, decode, worst). The worst case is the longest string the
# firmware can produce for it and is what the overflow check measures.
FIELDS = {
    "call":     ("DL2MF-7", "DL2MF-7", "DL2ABC-15"),
    "mode":     ("SCAN", "LOCK", "SCAN"),
    "chan":     ("3/15", "3/15", "50/50"),
    "site":     ("Bergen", "Bergen", "Idar-Oberstein  "),
    "freq":     ("403.100", "405.700", "405.995"),
    "type":     ("RS41", "RS41", "DFM17"),
    "serial":   ("", "W1234567", "M1234567890"),
    "lat":      ("", "52.61083", "-89.12345"),
    "lon":      ("", "10.28301", "-179.12345"),
    "alt":      ("", "12345", "39999"),
    "vs":       ("", "+5.2", "-25.4"),
    "hs":       ("", "34", "288"),
    "dist":     ("", "12.4", "1234"),
    "distunit": ("", "km", "km"),
    "bearing":  ("", "245°", "359°"),
    "dir":      ("", "SW", "NNW"),
    "rssi":     ("-118.0", "-95.5", "-120.5"),
    "frames":   ("0", "1234", "99999"),
    "kill":     ("", "1:23:45", "9:59:59"),
    "burst":    ("", "", "BURST"),
    "temp":     ("", "-45.3", "-100.0"),
    "hum":      ("", "12", "100"),
    "press":    ("", "234.5", "1013.2"),
    "ip":       ("192.168.178.23", "192.168.178.23", "192.168.178.123"),
    "sats":     ("9", "9", "12"),
    "gpslat":   ("52.60123", "52.60123", "-89.12345"),
    "gpslon":   ("10.27011", "10.27011", "-179.12345"),
    "gpsalt":   ("74", "74", "4807"),
    "battv":    ("4.12", "4.12", "4.20"),
    "battpct":  ("86", "86", "100"),
    "battstat": ("Charging", "Charging", "Discharging"),
    "chargei":  ("120", "120", "1300"),
    "dischargei": ("0", "0", "1300"),
    "usbv":     ("5.02", "5.02", "5.25"),
    "usbi":     ("450", "450", "1500"),
    "ictemp":   ("41.5", "41.5", "-10.5"),
    "screen":   ("Scan", "Decode", "Decode"),
    "time":     ("19:42:07", "19:42:07", "23:59:59"),
}
NUMERIC = {
    # field: (scan, decode, worst) numeric value for bars / compass
    "rssi": (-118.0, -95.5, -60.0),
    "battpct": (86, 86, 100),
    "sondebearing": (0, 245, 359),
    "course": (90, 90, 359),
}
DATASETS = ["scan", "decode", "nogps", "worst"]


def sample(field, dataset):
    if field not in FIELDS:
        raise KeyError(field)
    s, d, w = FIELDS[field]
    if dataset == "scan":
        return s
    if dataset == "worst":
        return w
    if dataset == "nogps" and field in ("dist", "bearing", "dir", "gpslat", "gpslon", "gpsalt", "sats"):
        return "--"
    return d


def sample_num(field, dataset):
    s, d, w = NUMERIC[field]
    return {"scan": s, "worst": w}.get(dataset, d)


# Reception history for "hist": 1 ok, 2 error, 0 nothing
HIST = {"scan": [0] * 18, "decode": [1, 1, 1, 2, 1, 1, 1, 1, 0, 1, 1, 1, 2, 2, 1, 1, 1, 1],
        "nogps": [1] * 18, "worst": [2, 1] * 9}

ICON_STATES = {  # icon: (scan, decode) state names
    "gps": ("ok", "ok"), "wifi": ("ok", "ok"), "ble": ("off", "ok"),
    "batt": ("ok", "ok"), "lock": ("off", "ok"),
}

# ------------------------------------------------------------- GFX fonts


class GfxFont:
    """An Adafruit-GFX font, read from its .h file."""

    def __init__(self, path):
        src = open(path, encoding="latin-1").read()
        src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
        src = re.sub(r"//[^\n]*", "", src)
        m = re.search(r"Bitmaps\s*\[\s*\]\s*[^=]*=\s*\{(.*?)\}\s*;", src, re.S)
        if not m:
            raise ValueError("%s: no bitmap array" % path)
        self.bitmap = [int(x, 0) for x in re.findall(r"0x[0-9A-Fa-f]+|\b\d+\b", m.group(1))]
        m = re.search(r"Glyphs\s*\[\s*\]\s*[^=]*=\s*\{(.*?)\}\s*;", src, re.S)
        self.glyphs = [tuple(int(v) for v in g.split(","))
                       for g in re.findall(r"\{\s*([-\d\s,]+?)\s*\}", m.group(1))]
        m = re.search(r"GFXfont\s+\w+\s*[^=]*=\s*\{(.*?)\}\s*;", src, re.S)
        tail = [t.strip() for t in m.group(1).split(",")]
        self.first, self.last, self.yadvance = int(tail[-3], 0), int(tail[-2], 0), int(tail[-1], 0)
        self.name = os.path.splitext(os.path.basename(path))[0]
        a = self.glyph("A")
        self.ascent = -a[5] if a else self.yadvance * 3 // 4

    def glyph(self, ch):
        c = ord(ch)
        if c < self.first or c > self.last:
            return None
        return self.glyphs[c - self.first]

    def width(self, text):
        return sum((self.glyph(ch) or (0, 0, 0, 0, 0, 0))[3] for ch in text)

    def bbox(self, text):
        """x0, y0, x1, y1 relative to (pen x, baseline)."""
        x = 0
        x0 = y0 = 10 ** 6
        x1 = y1 = -10 ** 6
        for ch in text:
            g = self.glyph(ch)
            if not g:
                continue
            off, w, h, adv, xo, yo = g
            if w and h:
                x0, y0 = min(x0, x + xo), min(y0, yo)
                x1, y1 = max(x1, x + xo + w), max(y1, yo + h)
            x += adv
        if x1 < x0:
            return (0, 0, 0, 0)
        return (x0, y0, x1, y1)

    def draw(self, img, x, y, text, color):
        px = img.load()
        W, H = img.size
        for ch in text:
            g = self.glyph(ch)
            if not g:
                continue
            off, w, h, adv, xo, yo = g
            bit = 0
            bits = 0
            for yy in range(h):
                for xx in range(w):
                    if not (bit & 7):
                        bits = self.bitmap[off]
                        off += 1
                    if bits & 0x80:
                        X, Y = x + xo + xx, y + yo + yy
                        if 0 <= X < W and 0 <= Y < H:
                            px[X, Y] = color
                    bits <<= 1
                    bit += 1
            x += adv
        return x


_fontcache = {}


def load_font(rel):
    path = rel if os.path.isabs(rel) else os.path.join(FONTDIR, rel)
    if path not in _fontcache:
        _fontcache[path] = GfxFont(path)
    return _fontcache[path]


def fontgen(src, px, name, outdir, first=0x20, last=0xB0, threshold=None):
    """Rasterise an OTF/TTF to a 1-bit GFX font header.

    0x7F..0xAF are left empty; 0xB0 is the degree sign, which the firmware
    maps from UTF-8. Pixels are set at coverage >= threshold: 128 below
    13 px (clean stems), 110 above (fuller strokes)."""
    if threshold is None:   # small sizes break up less at 128, big ones fill better at 110
        threshold = 128 if px <= 12 else 110
    f = ImageFont.truetype(src, px)
    ascent, descent = f.getmetrics()
    bitmap, glyphs = [], []
    for c in range(first, last + 1):
        ch = chr(c)
        keep = c < 0x7F or c == 0xB0
        adv = int(round(f.getlength(ch))) if keep else 0
        if not keep or ch == " ":
            glyphs.append((len(bitmap), 0, 0, adv, 0, 0))
            continue
        x0, y0, x1, y1 = f.getbbox(ch, anchor="ls")
        w, h = x1 - x0, y1 - y0
        if w <= 0 or h <= 0:
            glyphs.append((len(bitmap), 0, 0, adv, 0, 0))
            continue
        im = Image.new("L", (w, h), 0)
        ImageDraw.Draw(im).text((-x0, -y0), ch, font=f, fill=255, anchor="ls")
        p = im.load()
        on = [[p[xx, yy] >= threshold for xx in range(w)] for yy in range(h)]
        # A thin stem that straddles two pixel columns (or rows) has neither
        # half over the threshold and would vanish - a '+' turns into a '-'.
        # Light the stronger half of such a pair.
        for yy in range(h):
            for xx in range(w - 1):
                a, b = p[xx, yy], p[xx + 1, yy]
                if not on[yy][xx] and not on[yy][xx + 1] and a + b >= threshold * 1.2:
                    on[yy][xx if a >= b else xx + 1] = True
        for xx in range(w):
            for yy in range(h - 1):
                a, b = p[xx, yy], p[xx, yy + 1]
                if not on[yy][xx] and not on[yy + 1][xx] and a + b >= threshold * 1.2:
                    on[yy if a >= b else yy + 1][xx] = True
        offset = len(bitmap)
        acc = nbits = 0
        for yy in range(h):
            for xx in range(w):
                acc = (acc << 1) | (1 if on[yy][xx] else 0)
                nbits += 1
                if nbits == 8:
                    bitmap.append(acc)
                    acc = nbits = 0
        if nbits:
            bitmap.append(acc << (8 - nbits))
        glyphs.append((offset, w, h, adv, x0, y0))
    os.makedirs(outdir, exist_ok=True)
    out = os.path.join(outdir, name + ".h")
    with open(out, "w", newline="\n") as fh:
        fh.write("/* %s - generated by tools/screentool.py fontgen from %s at %d px.\n"
                 "   Glyphs 0x%02X..0x%02X; 0x7F..0xAF empty, 0xB0 = degree sign.\n"
                 "   Font licence: see Licenses/. Do not edit by hand. */\n\n"
                 % (name, os.path.basename(src), px, first, last))
        fh.write("const uint8_t %sBitmaps[] PROGMEM = {\n" % name)
        for i in range(0, len(bitmap), 12):
            fh.write("  " + ", ".join("0x%02X" % b for b in bitmap[i:i + 12]) + ",\n")
        fh.write("};\n\nconst GFXglyph %sGlyphs[] PROGMEM = {\n" % name)
        for c, g in zip(range(first, last + 1), glyphs):
            fh.write("  { %5d, %3d, %3d, %3d, %4d, %4d },   // 0x%02X\n" % (g + (c,)))
        fh.write("};\n\nconst GFXfont %s PROGMEM = {\n  (uint8_t  *)%sBitmaps,\n"
                 "  (GFXglyph *)%sGlyphs,\n  0x%02X, 0x%02X, %d };\n"
                 % (name, name, name, first, last, ascent + descent))
    print("%s: %d glyphs, %d bitmap bytes, %d bytes in flash" %
          (out, len(glyphs), len(bitmap), len(bitmap) + 7 * len(glyphs) + 10))
    return out


# ------------------------------------------------------------ screen files


class ScrError(Exception):
    pass


class Item:
    def __init__(self, kind, pos, opts, line, src):
        self.kind, self.pos, self.opts, self.line, self.src = kind, pos, opts, line, src

    def where(self):
        return "%s:%d" % (self.src, self.line)


class ScreenSet:
    def __init__(self, path):
        self.path = path
        self.target = None
        self.w = self.h = 0
        self.mono = False
        self.fonts = {}
        self.colors = {"black": (0, 0, 0), "white": (255, 255, 255)}
        self.screens = []          # (name, [Item])
        self.parse()

    def parse(self):
        cur = None
        for n, raw in enumerate(open(self.path, encoding="utf-8"), 1):
            line = raw.split("#", 1)[0] if '"' not in raw else self._strip_comment(raw)
            line = line.strip()
            if not line:
                continue
            try:
                tok = shlex.split(line)
            except ValueError as e:
                raise ScrError("%s:%d: %s" % (self.path, n, e))
            kw, args = tok[0], tok[1:]
            if kw == "target":
                self.target, self.w, self.h = args[0], int(args[1]), int(args[2])
                self.mono = len(args) > 3 and args[3] == "mono"
            elif kw == "font":
                self.fonts[args[0]] = load_font(args[1])
            elif kw == "color":
                self.colors[args[0]] = self._rgb(args[1], n)
            elif kw == "screen":
                cur = (" ".join(args), [])
                self.screens.append(cur)
            else:
                if cur is None:
                    raise ScrError("%s:%d: '%s' before the first 'screen'" % (self.path, n, kw))
                pos = [a for a in args if "=" not in a]
                opts = dict(a.split("=", 1) for a in args if "=" in a)
                cur[1].append(Item(kw, pos, opts, n, self.path))
        if not self.target:
            raise ScrError("%s: no 'target' line" % self.path)

    @staticmethod
    def _strip_comment(raw):
        out, q = [], False
        for ch in raw:
            if ch == '"':
                q = not q
            if ch == "#" and not q:
                break
            out.append(ch)
        return "".join(out)

    def _rgb(self, s, n=0):
        if not re.fullmatch(r"[0-9a-fA-F]{6}", s):
            raise ScrError("%s:%d: colour '%s' is not RRGGBB" % (self.path, n, s))
        return (int(s[0:2], 16), int(s[2:4], 16), int(s[4:6], 16))

    def color(self, name, item):
        if name in self.colors:
            c = self.colors[name]
        elif re.fullmatch(r"[0-9a-fA-F]{6}", name or ""):
            c = self._rgb(name)
        else:
            raise ScrError("%s: unknown colour '%s'" % (item.where(), name))
        if self.mono:  # anything not black is lit
            return (255, 255, 255) if sum(c) > 0 else (0, 0, 0)
        return c

    def font(self, name, item):
        if name not in self.fonts:
            raise ScrError("%s: unknown font '%s'" % (item.where(), name))
        return self.fonts[name]


# ---------------------------------------------------------------- renderer


def ints(item, n):
    try:
        v = [int(float(p)) for p in item.pos[:n]]
    except ValueError:
        raise ScrError("%s: %s needs %d numbers first" % (item.where(), item.kind, n))
    if len(v) < n:
        raise ScrError("%s: %s needs %d numbers first" % (item.where(), item.kind, n))
    return v


class Renderer:
    """Draws one screen and records the box of every text it placed."""

    def __init__(self, ss, dataset):
        self.ss, self.dataset = ss, dataset
        self.img = Image.new("RGB", (ss.w, ss.h), (0, 0, 0))
        self.dr = ImageDraw.Draw(self.img)
        self.boxes = []      # (x0, y0, x1, y1, item, text)
        self.problems = []

    def text_at(self, item, x, y, font, color, text, w=None, align="l"):
        tw = font.width(text)
        if w is not None and align == "r":
            x = x + w - tw
        elif w is not None and align == "c":
            x = x + (w - tw) // 2
        font.draw(self.img, x, y, text, color)
        bx0, by0, bx1, by1 = font.bbox(text)
        if bx1 > bx0:
            self.boxes.append((x + bx0, y + by0, x + bx1, y + by1, item, text))
        if w is not None and tw > w:
            self.problems.append("%s: '%s' is %d px wide, box is %d" % (item.where(), text, tw, w))

    def render(self, items):
        ss = self.ss
        for it in items:
            k, o = it.kind, it.opts
            if k == "fill":
                self.dr.rectangle((0, 0, ss.w - 1, ss.h - 1), fill=ss.color(it.pos[0], it))
            elif k == "panel":
                x, y, w, h = ints(it, 4)
                r = int(o.get("r", 0))
                fill = ss.color(o["fill"], it) if "fill" in o else None
                edge = ss.color(o["line"], it) if "line" in o else None
                self.dr.rounded_rectangle((x, y, x + w - 1, y + h - 1), r, fill=fill, outline=edge)
            elif k == "line":
                x0, y0, x1, y1 = ints(it, 4)
                self.dr.line((x0, y0, x1, y1), fill=ss.color(it.pos[4], it))
            elif k in ("text", "field"):
                x, y = ints(it, 2)
                font = ss.font(it.pos[2], it)
                color = ss.color(it.pos[3], it)
                if k == "text":
                    s = it.pos[4] if len(it.pos) > 4 else ""
                else:
                    try:
                        s = sample(it.pos[4], self.dataset)
                    except KeyError:
                        raise ScrError("%s: unknown field '%s'" % (it.where(), it.pos[4]))
                    if s == "" and "empty" in o:
                        s = o["empty"]
                    s = o.get("pre", "") + s + (o.get("unit", "") if s not in ("", "--") else "")
                w = int(o["w"]) if "w" in o else None
                self.text_at(it, x, y, font, color, s, w, o.get("align", "l"))
            elif k == "badge":
                x, y, w, h = ints(it, 4)
                fill = ss.color(it.pos[4], it)
                font = ss.font(it.pos[5], it)
                color = ss.color(it.pos[6], it)
                s = sample(it.pos[7], self.dataset) if len(it.pos) > 7 else o.get("text", "")
                if s:
                    self.dr.rounded_rectangle((x, y, x + w - 1, y + h - 1), int(o.get("r", h // 2)), fill=fill)
                    base = y + (h + font.ascent) // 2
                    self.text_at(it, x, base, font, color, s, w, "c")
            elif k == "bar":
                x, y, w, h = ints(it, 4)
                fld = it.pos[4]
                lo, hi = float(o.get("min", 0)), float(o.get("max", 100))
                v = sample_num(fld, self.dataset)
                frac = max(0.0, min(1.0, (v - lo) / (hi - lo)))
                r = int(o.get("r", h // 2))
                self.dr.rounded_rectangle((x, y, x + w - 1, y + h - 1), r, fill=ss.color(o.get("off", "black"), it))
                if frac > 0:
                    fw = max(h, int(round(w * frac)))
                    self.dr.rounded_rectangle((x, y, x + fw - 1, y + h - 1), r, fill=ss.color(o.get("on", "white"), it))
            elif k == "hist":
                x, y, w, h = ints(it, 4)
                cells = HIST[self.dataset]
                n = len(cells)
                cw = max(1, (w - (n - 1)) // n)
                cols = {1: o.get("ok", "white"), 2: o.get("err", "white"), 0: o.get("none", "black")}
                for i, c in enumerate(cells):
                    cx = x + i * (cw + 1)
                    ch = h if c else max(1, h // 3)
                    self.dr.rectangle((cx, y + h - ch, cx + cw - 1, y + h - 1), fill=ss.color(cols[c], it))
            elif k == "icon":
                x, y = ints(it, 2)
                self.icon(it, x, y, it.pos[2])
            elif k == "compass":
                x, y, r = ints(it, 3)
                self.compass(it, x, y, r)
            else:
                raise ScrError("%s: unknown item '%s'" % (it.where(), k))
        return self.img

    def icon(self, it, x, y, name):
        ss, o, d = self.ss, it.opts, self.dr
        states = ICON_STATES.get(name)
        if not states:
            raise ScrError("%s: unknown icon '%s'" % (it.where(), name))
        st = states[0] if self.dataset == "scan" else states[1]
        col = ss.color(o.get(st, o.get("ok", "white")), it)
        if name == "gps":          # 11x11: ring with a dot
            d.ellipse((x, y, x + 10, y + 10), outline=col)
            d.ellipse((x + 4, y + 4, x + 6, y + 6), fill=col)
        elif name == "wifi":       # 11x9: three arcs and a dot
            for i, rr in enumerate((10, 7, 4)):
                cx, cy = x + 5, y + 9
                d.arc((cx - rr, cy - rr, cx + rr, cy + rr), 225, 315, fill=col)
            d.rectangle((x + 5, y + 8, x + 5, y + 9), fill=col)
        elif name == "ble":        # 7x11 rune
            d.line((x + 1, y + 3, x + 6, y + 8, x + 3, y + 10, x + 3, y, x + 6, y + 3, x + 1, y + 8), fill=col)
        elif name == "batt":       # 16x9 battery with fill level
            d.rectangle((x, y, x + 13, y + 8), outline=col)
            d.rectangle((x + 14, y + 3, x + 15, y + 5), fill=col)
            lvl = sample_num("battpct", self.dataset) / 100.0
            if lvl > 0:
                d.rectangle((x + 2, y + 2, x + 2 + int(9 * lvl), y + 6), fill=col)
        elif name == "lock":       # 9x11 padlock
            d.arc((x + 1, y, x + 7, y + 7), 180, 360, fill=col)
            d.rectangle((x, y + 4, x + 8, y + 10), fill=col)

    def compass(self, it, x, y, r):
        ss, o, d = self.ss, it.opts, self.dr
        fg = ss.color(o.get("fg", "white"), it)
        d.ellipse((x - r, y - r, x + r, y + r), outline=fg, fill=ss.color(o.get("bg", "black"), it))
        for a in range(0, 360, 30):
            ra = math.radians(a)
            r0 = r - (5 if a % 90 == 0 else 3)
            d.line((x + r0 * math.sin(ra), y - r0 * math.cos(ra), x + r * math.sin(ra), y - r * math.cos(ra)), fill=fg)
        if self.dataset in ("nogps", "scan"):
            return
        b = math.radians(sample_num(it.pos[3] if len(it.pos) > 3 else "sondebearing", self.dataset))
        tip = (x + (r - 7) * math.sin(b), y - (r - 7) * math.cos(b))
        l = (x + 6 * math.sin(b - 2.5), y - 6 * math.cos(b - 2.5))
        rt = (x + 6 * math.sin(b + 2.5), y - 6 * math.cos(b + 2.5))
        d.polygon([tip, l, (x, y), rt], fill=ss.color(o.get("arrow", "white"), it))


# ------------------------------------------------------------------ checks


def check_set(ss):
    errors, warns = [], []
    names = set()
    for name, items in ss.screens:
        if name in names:
            errors.append("%s: screen '%s' defined twice" % (ss.path, name))
        names.add(name)
        for ds in DATASETS:
            r = Renderer(ss, ds)
            try:
                r.render(items)
            except ScrError as e:
                errors.append(str(e))
                break
            for msg in r.problems:
                (errors if ds == "worst" else warns).append("[%s/%s] %s" % (name, ds, msg))
            for (x0, y0, x1, y1, it, t) in r.boxes:
                if x0 < 0 or y0 < 0 or x1 > ss.w or y1 > ss.h:
                    errors.append("[%s/%s] %s: '%s' runs off the %dx%d panel (%d,%d..%d,%d)" %
                                  (name, ds, it.where(), t, ss.w, ss.h, x0, y0, x1, y1))
            bx = r.boxes
            for i in range(len(bx)):
                for j in range(i + 1, len(bx)):
                    a, b = bx[i], bx[j]
                    if a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]:
                        errors.append("[%s/%s] %s and line %d overlap: '%s' / '%s'" %
                                      (name, ds, a[4].where(), b[4].line, a[5], b[5]))
    return errors, warns


# -------------------------------------------------------------------- main


def render_screen(ss, items, ds, zoom):
    img = Renderer(ss, ds).render(items)
    if zoom > 1:
        img = img.resize((ss.w * zoom, ss.h * zoom), Image.NEAREST)
    return img


def slug(s):
    return re.sub(r"[^A-Za-z0-9]+", "_", s).strip("_")


def cmd_check(a):
    bad = 0
    for p in a.files:
        nscreens = 0
        try:
            ss = ScreenSet(p)
            nscreens = len(ss.screens)
            errors, warns = check_set(ss)
        except ScrError as e:
            errors, warns = [str(e)], []
        for w in warns:
            print("warning: " + w)
        for e in errors:
            print("error: " + e)
        print("%s: %d screen(s), %d error(s), %d warning(s)" % (p, nscreens, len(errors), len(warns)))
        bad += len(errors)
    return 1 if bad else 0


def cmd_preview(a):
    os.makedirs(a.out, exist_ok=True)
    sets = [d for d in DATASETS] if a.data == "all" else [a.data]
    for p in a.files:
        ss = ScreenSet(p)
        for name, items in ss.screens:
            for ds in sets:
                out = os.path.join(a.out, "%s_%s_%s.png" % (ss.target, slug(name), ds))
                render_screen(ss, items, ds, a.zoom).save(out)
                print(out)
    return 0


def cmd_sheet(a):
    tiles = []
    for p in a.files:
        ss = ScreenSet(p)
        row = []
        for name, items in ss.screens:
            ds = "scan" if name.lower().startswith("scan") else "decode"
            row.append((name, render_screen(ss, items, ds, a.zoom)))
        tiles.append((ss.target, row))
    pad, lab = 16, 22
    W = max(sum(im.width + pad for _, im in row) + pad for _, row in tiles)
    H = sum(max(im.height for _, im in row) + lab + pad for _, row in tiles) + pad
    sheet = Image.new("RGB", (W, H), (32, 36, 42))
    d = ImageDraw.Draw(sheet)
    y = pad
    for target, row in tiles:
        x = pad
        for name, im in row:
            d.text((x, y), "%s / %s" % (target, name), fill=(200, 205, 212))
            sheet.paste(im, (x, y + lab))
            x += im.width + pad
        y += max(im.height for _, im in row) + lab + pad
    os.makedirs(os.path.dirname(a.out) or ".", exist_ok=True)
    sheet.save(a.out)
    print(a.out)
    return 0



# --------------------------------------------------------------- generator

KINDS = ["fill", "panel", "line", "text", "field", "badge", "bar", "hist", "icon", "compass"]
ICONS = ["gps", "wifi", "ble", "batt", "lock"]
NUMERIC_ONLY = ["sondebearing", "course", "quality"]


def field_names():
    return list(FIELDS) + [f for f in NUMERIC_ONLY if f not in FIELDS]


def rgb565(c):
    r, g, b = c
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def c_str(s):
    if s is None:
        return "NULL"
    out = []
    for ch in s.encode("latin-1"):
        if ch == 0x22 or ch == 0x5C:
            out.append("\\" + chr(ch))
        elif 0x20 <= ch < 0x7F:
            out.append(chr(ch))
        else:
            out.append('\\x%02X""' % ch)   # "" ends the hex escape
    return '"%s"' % "".join(out)


def gen_set(ss, fontidx):
    """C initialisers for one screen set."""
    fields = field_names()
    screens = []
    for name, items in ss.screens:
        rows = []
        bgfill = ss.color("black", items[0]) if items else (0, 0, 0)
        panels = []          # (x0, y0, x1, y1, colour) in drawing order

        def under(x, y):
            for (x0, y0, x1, y1, col) in reversed(panels):
                if x0 <= x <= x1 and y0 <= y <= y1:
                    return col
            return bgfill

        for it in items:
            k, o = it.kind, it.opts
            if k not in KINDS:
                raise ScrError("%s: unknown item '%s'" % (it.where(), k))
            col = lambda n, d="white": rgb565(ss.color(o.get(n, d), it))
            r = dict(kind="OWX_" + k.upper(), font=0, field=0, align=0, r=0,
                     x=0, y=0, w=-1, h=0, lo=0, hi=0, c=[0, 0, 0, 0], s1=None, s2=None)
            if k == "fill":
                bgfill = ss.color(it.pos[0], it)
                r["c"][0] = rgb565(bgfill)
            elif k == "panel":
                x, y, w, h = ints(it, 4)
                r.update(x=x, y=y, w=w, h=h, r=int(o.get("r", 0)))
                if "fill" in o:
                    r["c"][0] = col("fill")
                    r["align"] |= 1
                    panels.append((x, y, x + w - 1, y + h - 1, ss.color(o["fill"], it)))
                if "line" in o:
                    r["c"][1] = col("line")
                    r["align"] |= 2
            elif k == "line":
                x0, y0, x1, y1 = ints(it, 4)
                r.update(x=x0, y=y0, w=x1, h=y1)
                r["c"][0] = rgb565(ss.color(it.pos[4], it))
            elif k in ("text", "field"):
                x, y = ints(it, 2)
                r.update(x=x, y=y, font=fontidx[ss.font(it.pos[2], it).name])
                r["c"][0] = rgb565(ss.color(it.pos[3], it))
                r["c"][3] = rgb565(under(x, y - 1))
                r["w"] = int(o["w"]) if "w" in o else -1
                r["align"] = {"l": 0, "r": 1, "c": 2}[o.get("align", "l")]
                if k == "text":
                    r["s1"] = it.pos[4] if len(it.pos) > 4 else ""
                else:
                    if it.pos[4] not in fields:
                        raise ScrError("%s: unknown field '%s'" % (it.where(), it.pos[4]))
                    r["field"] = fields.index(it.pos[4])
                    r["s1"] = o.get("unit")
                    r["s2"] = o.get("pre")
            elif k == "badge":
                x, y, w, h = ints(it, 4)
                r.update(x=x, y=y, w=w, h=h, r=int(o.get("r", h // 2)))
                r["c"][0] = rgb565(ss.color(it.pos[4], it))
                r["font"] = fontidx[ss.font(it.pos[5], it).name]
                r["c"][1] = rgb565(ss.color(it.pos[6], it))
                r["c"][3] = rgb565(under(x + w // 2, y + h // 2))
                r["field"] = fields.index(it.pos[7])
            elif k == "bar":
                x, y, w, h = ints(it, 4)
                r.update(x=x, y=y, w=w, h=h, r=int(o.get("r", h // 2)),
                         lo=int(float(o.get("min", 0))), hi=int(float(o.get("max", 100))))
                r["field"] = fields.index(it.pos[4])
                r["c"][0], r["c"][1] = col("on"), col("off", "black")
                r["c"][3] = rgb565(under(x + w // 2, y + h // 2))
            elif k == "hist":
                x, y, w, h = ints(it, 4)
                r.update(x=x, y=y, w=w, h=h, field=fields.index("quality"))
                r["c"][0], r["c"][1], r["c"][2] = col("ok"), col("err"), col("none", "black")
                r["c"][3] = rgb565(under(x + w // 2, y + h // 2))
            elif k == "icon":
                x, y = ints(it, 2)
                if it.pos[2] not in ICONS:
                    raise ScrError("%s: unknown icon '%s'" % (it.where(), it.pos[2]))
                r.update(x=x, y=y, field=ICONS.index(it.pos[2]))
                ok = o.get("ok", "white")
                r["c"][0], r["c"][1] = col("ok"), rgb565(ss.color(o.get("off", ok), it))
                r["c"][3] = rgb565(under(x + 4, y + 4))
            elif k == "compass":
                x, y, rad = ints(it, 3)
                fld = it.pos[3] if len(it.pos) > 3 else "sondebearing"
                r.update(x=x, y=y, w=rad, field=fields.index(fld))
                r["c"][0], r["c"][1], r["c"][2] = col("fg"), col("bg", "black"), col("arrow")
            rows.append(r)
        screens.append((name, rows))
    return screens


def cmd_gen(a):
    sets = [ScreenSet(p) for p in a.files]
    bad = 0
    for ss in sets:
        errors, _ = check_set(ss)
        for e in errors:
            print("error: " + e)
        bad += len(errors)
    if bad:
        return 1
    fonts = []
    for ss in sets:
        for f in ss.fonts.values():
            if f.name not in fonts:
                fonts.append(f.name)
    fontidx = {n: i for i, n in enumerate(fonts)}
    o = []
    o.append("/* Generated by tools/screentool.py gen from %s.\n   Do not edit: change the .scr file and run the tool again. */\n"
             % ", ".join(os.path.relpath(p, REPO).replace(os.sep, "/") for p in a.files))
    o.append("#pragma once\n#include \"OwxScreen.h\"\n")
    for n in fonts:
        o.append('#include "../fonts/owx/%s.h"' % n)
    o.append("\nstatic const GFXfont *const owxFonts[] = { %s };\n" % ", ".join("&" + n for n in fonts))
    for ss in sets:
        tag = slug(ss.target)
        screens = gen_set(ss, fontidx)
        for name, rows in screens:
            o.append("static const OwxItem owx_%s_%s[] = {" % (tag, slug(name)))
            for r in rows:
                o.append("  { %s, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, { 0x%04X, 0x%04X, 0x%04X, 0x%04X }, %s, %s }," % (
                    r["kind"], r["font"], r["field"], r["align"], r["r"], r["x"], r["y"], r["w"], r["h"],
                    r["lo"], r["hi"], r["c"][0], r["c"][1], r["c"][2], r["c"][3], c_str(r["s1"]), c_str(r["s2"])))
            o.append("};")
        o.append("static const OwxScreen owx_%s_screens[] = {" % tag)
        for name, rows in screens:
            o.append('  { %s, owx_%s_%s, %d },' % (c_str(name), tag, slug(name), len(rows)))
        o.append("};")
        o.append("static const OwxSet owx_%s = { %d, %d, %d, owx_%s_screens, %d };\n" % (
            tag, ss.w, ss.h, 1 if ss.mono else 0, tag, len(screens)))
    o.append("static const OwxSet *const owxSets[] = { %s };" % ", ".join("&owx_" + slug(ss.target) for ss in sets))
    o.append("static const int owxNumSets = %d;" % len(sets))
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    with open(a.out, "w", newline="\n") as fh:
        fh.write("\n".join(o) + "\n")
    # Field and icon ids, shared with the firmware's value formatter
    fo = ["/* Generated by tools/screentool.py gen. Do not edit. */", "#pragma once", "enum OwxField {"]
    fo += ["  OWXF_%s = %d," % (f.upper(), i) for i, f in enumerate(field_names())]
    fo += ["  OWXF_COUNT", "};", "enum OwxIcon {"]
    fo += ["  OWXI_%s = %d," % (n.upper(), i) for i, n in enumerate(ICONS)]
    fo += ["};"]
    fpath = os.path.join(os.path.dirname(a.out), "OwxFields.h")
    with open(fpath, "w", newline="\n") as fh:
        fh.write("\n".join(fo) + "\n")
    print("%s, %s: %d set(s), %d font(s)" % (a.out, fpath, len(sets), len(fonts)))
    return 0


def cmd_fontgen(a):
    fontgen(a.src, a.px, a.name, a.out, threshold=a.threshold)
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("check")
    c.add_argument("files", nargs="+")
    c.set_defaults(fn=cmd_check)
    p = sub.add_parser("preview")
    p.add_argument("files", nargs="+")
    p.add_argument("--data", default="all", choices=DATASETS + ["all"])
    p.add_argument("--zoom", type=int, default=3)
    p.add_argument("-o", "--out", default=os.path.join(REPO, "build", "screens"))
    p.set_defaults(fn=cmd_preview)
    s = sub.add_parser("sheet")
    s.add_argument("files", nargs="+")
    s.add_argument("--zoom", type=int, default=2)
    s.add_argument("-o", "--out", default=os.path.join(REPO, "build", "screens", "sheet.png"))
    s.set_defaults(fn=cmd_sheet)
    g = sub.add_parser("gen")
    g.add_argument("files", nargs="+")
    g.add_argument("-o", "--out", default=os.path.join(REPO, "RX_FSK", "src", "owx", "OwxScreens.h"))
    g.set_defaults(fn=cmd_gen)
    f = sub.add_parser("fontgen")
    f.add_argument("src")
    f.add_argument("px", type=int)
    f.add_argument("name")
    f.add_argument("--threshold", type=int, default=None)
    f.add_argument("-o", "--out", default=os.path.join(FONTDIR, "owx"))
    f.set_defaults(fn=cmd_fontgen)
    a = ap.parse_args(argv)
    try:
        return a.fn(a)
    except ScrError as e:
        print("error: %s" % e)
        return 1


if __name__ == "__main__":
    sys.exit(main())
