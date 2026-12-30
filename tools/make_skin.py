#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""make_skin.py - draws Isotope's touch UI for the MPC into skins/ (and preview/*.png to look at).

    python3 tools/make_skin.py          (after a native build: reads build/params.json)

The look: a semi-modular synthesizer's red Eurorack panel between wooden cheeks. White lines frame the sections,
their names in white tabs with red letters; darker red patterns (stripes, dots, waves) fill the spaces; black
skirted knobs with brushed silver caps and white scales; square white keys; amber lights by the waves, the ranges
and the filter's modes; blue lights for the LFO and the sample & hold; the patch bay's 56 jacks, the outputs' names
in white tabs. The maker's name, logo and lettering are not there: the name is ISOTOPE in letters of its own, and
a cluster of nucleons is the emblem.

Pages (function keys):
  F1 PANEL            the whole front panel, every control where it is; the patch bay shows the eight cables' plugs
  F2 OSC · VCF, ENV · LFO (F2 again), FX · OUT (F2 a third time): the sections in rows of four (the four Q-Links)
  F3 PATCH 1-4, PATCH 5-8 (F3 again): the cables, each a source, a destination and a level, by the patch bay
  F4 SETUP            the hardware's hidden settings (note priority, shapes blended or switched, the LFO's and the
                      delay's tempo, one shot, retrigger, the filter's MIDI modulation, ASSIGN, bend), the program

The panel is written in the coordinates of the 2000 x 707 top view it follows; PANEL maps them, the other pages
place their controls themselves. Needs Pillow. The JSON writer follows Anvil's tools/make_skin.py (same author);
the format: docs/ui-reference.md of the MPC Plugin SDK.
"""

import json
import math
import os
import random

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "skins")
PREVIEW = os.path.join(ROOT, "preview")
SS = 2                       # supersampling of the page pictures
W, H = 1280, 628
KNOB_FRAMES = 127

# colours (measured on the photograph)
RED = (222, 30, 34)
RED_DK = (178, 22, 26)
RED_PAT = (96, 70, 72)        # the dark grey-red of the patterns
SILK = (247, 245, 242)
INK = (214, 26, 30)           # red letters in the white tabs
AMBER_ON = (255, 196, 30)
LED_OFF = (52, 48, 48)
BLUE_ON = (60, 200, 255)
WOOD = (92, 50, 34)
FOCUS = (255, 255, 255)
CABLES = [(250, 210, 40), (40, 190, 240), (250, 130, 30), (110, 220, 90), (245, 245, 245), (170, 120, 245),
          (40, 40, 44), (255, 110, 170)]

# ------------------------------------------------------------------------------------------------ the panel
# photo coordinates. kinds: "big" (TUNE), "lfo" (the LFO's SHAPE), "std"; bipolar knobs show a centred overlay
KNOBS = [
    ("OSC1 Tune", 165, 215, "big", True), ("OSC2 Tune", 397, 215, "big", True), ("OSC Mix", 281, 148, "std", False),
    ("OSC1 Shape", 166, 382, "std", False), ("OSC2 Shape", 397, 382, "std", False),
    ("OSC1 Width", 165, 521, "std", False), ("OSC2 Width", 397, 521, "std", False),
    ("VCF Freq", 580, 105, "std", False), ("VCF Reso", 580, 240, "std", False),
    ("Mod Depth", 580, 382, "std", True), ("Env Depth", 580, 521, "std", True),
    ("LFO Rate", 820, 100, "std", False), ("LFO Shape", 759, 224, "lfo", False),
    ("Delay Time", 940, 100, "std", False), ("Repeats", 1060, 100, "std", False), ("Delay Mix", 1180, 100, "std", False),
    ("Drive", 940, 241, "std", False), ("Tone", 1060, 241, "std", False), ("OD Level", 1180, 241, "std", False),
    ("Noise", 700, 382, "std", False), ("VCA Bias", 700, 521, "std", False),
    ("Env1 Attack", 820, 382, "std", False), ("Env1 Decay", 940, 382, "std", False),
    ("Env1 Sustain", 1060, 382, "std", False), ("Env1 Release", 1180, 382, "std", False),
    ("Env2 Attack", 820, 521, "std", False), ("Env2 Decay", 940, 521, "std", False),
    ("Env2 Sustain", 1060, 521, "std", False), ("Env2 Release", 1180, 521, "std", False),
    ("Volume", 1300, 100, "std", False), ("S&H Rate", 1300, 241, "std", False), ("S&H Glide", 1420, 241, "std", False),
    ("Slew", 1300, 382, "std", False), ("Porta Time", 1420, 382, "std", False),
    ("Att 1", 1300, 521, "std", False), ("Att 2", 1420, 521, "std", False),
]
KNOB_R = {"big": 54, "lfo": 46, "std": 34}          # the black body's radius (photo px)
# square keys that toggle (an on/off parameter), and keys that only focus their choice (the hardware steps them)
TOGGLES = [("OSC Sync", 282, 470), ("Paraphonic", 282, 535), ("Key Track", 580, 318), ("LFO Key Sync", 700, 100)]
STEPPERS = [("OSC1 Range", 247, 397), ("OSC2 Range", 316, 397), ("VCF Mode", 502, 100)]
# legends: (x, y, text, size)
LS, TS = 19, 21
LEGENDS = [
    (165, 290, "TUNE", LS), (397, 290, "TUNE", LS), (281, 194, "OSC MIX", LS),
    (166, 429, "SHAPE", LS), (397, 429, "SHAPE", LS), (247, 429, "RANGE", 16), (316, 429, "RANGE", 16),
    (165, 567, "WIDTH", LS), (397, 567, "WIDTH", LS), (282, 502, "OSC SYNC", 17), (282, 567, "PARAPHONIC", 17),
    (282, 275, "8", 17), (282, 312, "16", 17), (282, 348, "32", 17),
    (502, 132, "MODE", 17), (580, 146, "FREQ", LS), (580, 287, "RESO", LS), (614, 310, "KEY", 14), (614, 326, "TRK", 14),
    (580, 428, "MOD DEPTH", 17), (580, 567, "ENV DEPTH", 17),
    (700, 132, "KEY SYNC", 17), (820, 146, "RATE", LS), (759, 287, "SHAPE", LS),
    (940, 146, "TIME", LS), (1060, 146, "REPEATS", LS), (1180, 146, "MIX", LS),
    (940, 287, "DRIVE", LS), (1060, 287, "TONE", LS), (1180, 287, "LEVEL", LS),
    (700, 428, "NOISE", LS), (700, 567, "VCA BIAS", LS),
    (820, 428, "A", LS), (940, 428, "D", LS), (1060, 428, "S", LS), (1180, 428, "R", LS),
    (820, 567, "A", LS), (940, 567, "D", LS), (1060, 567, "S", LS), (1180, 567, "R", LS),
    (1300, 146, "VOLUME", LS), (1420, 153, "MIDI IN", LS),
    (1300, 287, "RATE", LS), (1420, 287, "GLIDE", LS), (1300, 428, "SLEW", LS), (1420, 428, "PORTA TIME", 17),
    (1300, 567, "1", LS), (1420, 567, "2", LS),
]
# the sections' tabs (white, red letters)
TABS = [(167, 590, "OSC 1"), (397, 590, "OSC 2"), (580, 590, "VCF"), (282, 233, "OCTAVE"), (760, 310, "LFO"),
        (1060, 168, "DELAY"), (1060, 310, "OVERDRIVE"), (1000, 450, "ENVELOPE 1"), (1000, 590, "ENVELOPE 2"),
        (1300, 169, "OUTPUT"), (1360, 309, "SAMPLE & HOLD"), (1360, 450, "SLEW RATE LIMITER"), (1360, 590, "ATTENUATORS"),
        (1616, 34, "IN"), (1850, 34, "OUT")]
# the sections' frames (white lines)
FRAMES = [(38, 104, 486, 604), (494, 20, 634, 604), (642, 20, 872, 316), (880, 20, 1238, 172), (880, 178, 1238, 316),
          (642, 324, 758, 458), (642, 464, 758, 604), (766, 324, 1238, 458), (766, 464, 1238, 604),
          (1246, 20, 1478, 172), (1246, 178, 1478, 316), (1246, 324, 1478, 458), (1246, 464, 1478, 604),
          (1488, 20, 1952, 604)]
# lights: shape waves (top to bottom: tone mod, square, saw, triangle, sine = choices 4..0 of five)
SHAPE_Y = [311, 347, 382, 419, 454]
SHAPE_LEDS = {"OSC1 Shape": (109, 82), "OSC2 Shape": (454, 480)}          # the lights' x, the icons' x
WAVE_ICONS = ["tonemod", "square", "saw", "tri", "sine"]
RANGE_LEDS = {"OSC1 Range": 253, "OSC2 Range": 310}
RANGE_Y = {2: 275, 1: 312, 0: 348}                                       # 8', 16', 32' (Wide lights all three)
MODE_LEDS = [(2, 154, "hp"), (1, 183, "bp"), (0, 213, "lp")]             # HP, BP, LP at x 502, icons at x 530
LFO_LEDS = [(0, 725, 272, "sine", 708, 293), (1, 702, 206, "tri", 676, 197), (2, 759, 163, "saw", 762, 132),
            (3, 817, 206, "square", 843, 197), (4, 796, 272, "ramp", 812, 293)]

# the patch bay: inputs in four columns, outputs in three, eight rows
IN_X = [1520, 1586, 1652, 1718]
OUT_X = [1784, 1850, 1916]
BAY_Y = [93, 156, 219, 282, 345, 408, 471, 534]
IN_LABELS = ["OSC 1", "OSC 2", "OSC 1+2", "INVERT IN", "SHAPE 1", "SHAPE 2", "PW 1", "PW 2", "VCF IN", "FREQ MOD", "RES",
             "OD IN", "VCA IN", "VCA CV", "DELAY IN", "DELAY TIME", "E.GATE 1", "E.GATE 2", "S&H IN", "S&H CLOCK",
             "LFO RATE", "LFO SHAPE", "LFO TRIG", "MULT", "ATT 1 IN", "ATT 1 CV", "ATT 2 IN", "SLEW IN", "SUM 1 [A]",
             "SUM 1 [B]", "SUM 2 [A]", "SUM 2 [B]"]
OUT_LABELS = ["OSC 1", "OSC 2", "OSC MIX", "VCF 1", "VCF 2", "OVERDRIVE", "VCA", "OUTPUT", "NOISE", "ENV 1", "ENV 2",
              "INVERT", "LFO", "LFO UNI", "S&H", "MULT 1", "MULT 2", "MIDI GATE", "ATT 1", "ATT 2", "SLEW", "SUM 1",
              "SUM 2", "ASSIGN"]


def in_jack(i):
    return IN_X[i % 4], BAY_Y[i // 4]


def out_jack(o):
    return OUT_X[o % 3], BAY_Y[o // 3]


# ------------------------------------------------------------------------------------------------ JSON helpers
class O(list):
    pass


def obj(*pairs):
    return O(pairs)


def dumps(o):
    if isinstance(o, O):
        return "{" + ", ".join(json.dumps(k) + ": " + dumps(v) for k, v in o) + "}"
    if isinstance(o, (list, tuple)):
        return "[" + ", ".join(dumps(v) for v in o) + "]"
    return json.dumps(o)


def argb(rgb, a=255):
    return "%02x%02x%02x%02x" % (a, rgb[0], rgb[1], rgb[2])


TRANSPARENT = obj(("version", 1), ("focussed", obj(("version", 1), ("colour", "0"), ("image", ""))),
                  ("unfocussed", obj(("version", 1), ("colour", "0"), ("image", ""))))


def bounds(rect, focus="No", invalid="Show", when="Always", cond=None):
    items = [("version", 2 if cond else 1), ("acceptsHWFocus", focus), ("showWhenDataModelInvalid", invalid),
             ("whenVisible", when), ("boundsType", "Absolute"), ("bounds", "%g %g %g %g" % tuple(round(v) for v in rect))]
    if cond:
        items.append(("additionalInvalidatingHandles", [cond]))
    return obj(*items)


def entry(name, typ, data, rect, remap=None, **kw):
    return obj(("version", 2),
               ("componentData", obj(("version", 1), ("name", name), ("type", typ), ("data", data))),
               ("handle remapping", obj(("version", 1), ("map", [obj(("key", k), ("value", v)) for k, v in (remap or [])]))),
               ("bounds", bounds(rect, **kw)))


def action(on, handler, extra=""):
    return obj(("version", 1), ("onAction", on), ("handler", handler), ("handleName", "Data"), ("additionalData", extra))


def component(children, overlay=None, qlink=True):
    acts = [action("Mouse Down", "Q-Link")] if qlink else []
    if overlay:
        acts += [action("Double Click", "Show Overlay", overlay), action("Enter Pressed", "Show Overlay", overlay)]
    return obj(("version", 2), ("actions", acts), ("backgroundData", TRANSPARENT), ("ignoreMousePresses", False),
               ("disableCoarseDataWheel", False), ("componentsData", children))


def text_style(height, colour, just, style="SemiBold", case="Original"):
    return obj(("version", 1), ("font", obj(("version", 1), ("name", "Titillium Web"), ("style", style), ("height", float(height)))),
               ("colour", colour), ("justification", just), ("case", case))


def label(kind, rect, height, colour, just, style="SemiBold"):
    data = O([("version", 1), ("textStyle", text_style(height, colour, just, style)), ("type", kind), ("handleName", "Data")])
    return entry(kind.lower(), "Label", data, rect)


PREV_COND = []


def image(name, file, rect, cond=None):
    if cond:
        PREV_COND.append((file, rect, cond))
    return entry(name, "Image", obj(("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", file)), rect, cond=cond)


def focus_ring(w, h):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "14ffffff"), ("outlineColour", argb(FOCUS)),
                                       ("backgroundInset", 2.0), ("outlineThickness", 2.0)),
                 (0, 0, w, h), when="WhenFocussed")


def knob_overlay(polarity):
    focus_lost = [obj(("version", 1), ("onAction", "Focus Lost"), ("handler", "Focus Lost"), ("handleName", "Focus Lost"), ("additionalData", ""))]
    data = O([("version", 2), ("version", 1), ("actions", focus_lost), ("overlayType", "Knob With Header"), ("scaleType", "Linear"),
              ("polarityType", polarity), ("showMinusSign", True), ("handleName", "Data")])
    dark = obj(("version", 1), ("focussed", obj(("version", 1), ("colour", "ff1e1d1e"), ("image", ""))),
               ("unfocussed", obj(("version", 1), ("colour", "ff1e1d1e"), ("image", ""))))
    return obj(("version", 2), ("actions", []), ("backgroundData", dark), ("ignoreMousePresses", True), ("disableCoarseDataWheel", False),
               ("componentsData", [entry("overlay", "KnobOverlay", data, (0, 0, 1280, 800))]))


def film(name, strip, frames, rect):
    return entry(name, "Knob", obj(("version", 2), ("knobType", "FilmStrip"), ("filmStrip", strip), ("numFrames", frames),
                                   ("invert", False), ("handleName", "Data")), rect)


def button(name, on, off, k, n, rect):
    return entry(name, "Button", obj(("version", 2), ("onImage", on), ("offImage", off), ("buttonId", k),
                                     ("numButtonsInGroup", n), ("handleName", "Data"), ("gestureBehaviour", "Instant")), rect)


# ------------------------------------------------------------------------------------------------ drawing
def pil():
    global Image, ImageDraw, ImageFont, ImageFilter
    from PIL import Image, ImageDraw, ImageFont, ImageFilter  # noqa: F401


def font_path(kind):
    base = "/usr/share/fonts/truetype/"
    cands = {"bold": [base + "roboto/unhinted/RobotoCondensed-Bold.ttf", base + "dejavu/DejaVuSansCondensed-Bold.ttf"],
             "black": [base + "roboto/unhinted/RobotoTTF/Roboto-Black.ttf", base + "dejavu/DejaVuSans-Bold.ttf"],
             "reg": [base + "roboto/unhinted/RobotoCondensed-Regular.ttf", base + "dejavu/DejaVuSansCondensed.ttf"],
             "medium": [base + "roboto/unhinted/RobotoCondensed-Medium.ttf", base + "dejavu/DejaVuSansCondensed-Bold.ttf"]}[kind]
    for p in cands:
        if os.path.isfile(p):
            return p
    raise SystemExit("make_skin.py: no TrueType font found (install fonts-roboto or fonts-dejavu)")


_fonts = {}


def font(kind, size):
    k = (kind, int(round(size * SS)))
    if k not in _fonts:
        _fonts[k] = ImageFont.truetype(font_path(kind), max(4, k[1]))
    return _fonts[k]


def sc(*v):
    return tuple(int(round(x * SS)) for x in v)


def text(d, cx, cy, t, size, col=SILK, kind="medium", anchor="mm"):
    lines = t.split("\n")
    lh = size * 1.0
    y = cy - lh * (len(lines) - 1) / 2
    for ln in lines:
        d.text(sc(cx, y), ln, font=font(kind, size), fill=col + (255,), anchor=anchor)
        y += lh


def tab(d, cx, cy, t, size, pad=None):
    """a section's name: red letters in a white tab"""
    f = font("bold", size)
    w = d.textlength(t, font=f) / SS + (pad if pad is not None else size * 0.9)
    h = size * 1.25
    d.rounded_rectangle(sc(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2), radius=int(h * 0.22 * SS), fill=SILK + (255,))
    d.text(sc(cx, cy + size * 0.04), t, font=f, fill=INK + (255,), anchor="mm")


def wave(d, kind, cx, cy, s, col=SILK, circle=True, lw_k=0.11):
    """the panel's wave pictures (in a ring): sine, tri, saw, square, pulse, tonemod, ramp; the filter's lp, bp, hp"""
    lw = max(1, int(round(s * lw_k * SS)))
    if circle:
        r = s * 0.62
        d.ellipse(sc(cx - r, cy - r, cx + r, cy + r), outline=col + (255,), width=lw)
    w, h = s * 0.42, s * 0.3
    x0, x1, y0, y1 = cx - w, cx + w, cy - h, cy + h
    if kind == "sine":
        pts = [(x0 + (x1 - x0) * t / 24.0, cy - h * math.sin(2 * math.pi * t / 24.0)) for t in range(25)]
    elif kind == "tri":
        pts = [(x0, y1), (cx, y0), (x1, y1)]
    elif kind == "saw":
        pts = [(x0, y1), (x1 - w * 0.12, y0), (x1 - w * 0.12, y1)]
    elif kind == "ramp":
        pts = [(x0 + w * 0.12, y1), (x0 + w * 0.12, y0), (x1, y1)]
    elif kind == "square":
        pts = [(x0, y1), (x0, y0), (cx, y0), (cx, y1), (x1, y1), (x1, y0)]
    elif kind == "pulse":
        pts = [(x0, y1), (x0 + w * 0.4, y1), (x0 + w * 0.4, y0), (x0 + w * 0.9, y0), (x0 + w * 0.9, y1), (x1, y1)]
    elif kind == "tonemod":
        pts = [(x0, y1), (cx - w * 0.05, cy), (cx - w * 0.05, y1 - h * 0.25), (x1, y0), (x1, y1)]
    elif kind == "lp":
        pts = [(x0, cy - h * 0.4), (cx, cy - h * 0.4), (cx + w * 0.3, cy - h * 0.7), (x1, y1)]
    elif kind == "hp":
        pts = [(x0, y1), (cx - w * 0.3, cy - h * 0.7), (cx, cy - h * 0.4), (x1, cy - h * 0.4)]
    else:  # bp
        pts = [(x0, y1), (cx - w * 0.15, y0), (cx + w * 0.15, y0), (x1, y1)]
    d.line([sc(*p) for p in pts], fill=col + (255,), width=lw, joint="curve")


def wood(d, x0, x1, y0, y1, seed):
    rnd = random.Random(seed)
    d.rectangle(sc(x0, y0, x1, y1), fill=WOOD + (255,))
    for k in range(int((x1 - x0) * 1.6)):
        x = rnd.uniform(x0 + 1, x1 - 1)
        c = (WOOD[0] + rnd.randint(-18, 16), WOOD[1] + rnd.randint(-10, 10), WOOD[2] + rnd.randint(-6, 6), 255)
        d.line(sc(x, y0, x + rnd.uniform(-1.5, 1.5), y1), fill=c, width=max(1, SS // 2))


def screw(d, x, y, r):
    d.ellipse(sc(x - r, y - r, x + r, y + r), fill=(30, 30, 32, 255))
    d.ellipse(sc(x - r * 0.8, y - r * 0.8, x + r * 0.8, y + r * 0.8), fill=(58, 58, 60, 255))
    lw = max(1, int(r * 0.25 * SS))
    d.line(sc(x - r * 0.55, y, x + r * 0.55, y), fill=(18, 18, 18, 255), width=lw)
    d.line(sc(x, y - r * 0.55, x, y + r * 0.55), fill=(18, 18, 18, 255), width=lw)


def jack(d, x, y, r):
    """a 3.5 mm socket seen from above: a black nut, a silver ring, the hole"""
    d.ellipse(sc(x - r * 1.08, y - r * 1.08, x + r * 1.08, y + r * 1.08), fill=(70, 16, 18, 255))
    d.ellipse(sc(x - r, y - r, x + r, y + r), fill=(18, 18, 19, 255))
    d.ellipse(sc(x - r * 0.78, y - r * 0.78, x + r * 0.78, y + r * 0.78), fill=(44, 44, 46, 255))
    d.ellipse(sc(x - r * 0.6, y - r * 0.6, x + r * 0.6, y + r * 0.6), fill=(226, 226, 228, 255))
    d.ellipse(sc(x - r * 0.46, y - r * 0.46, x + r * 0.46, y + r * 0.46), fill=(140, 140, 146, 255))
    d.ellipse(sc(x - r * 0.37, y - r * 0.37, x + r * 0.37, y + r * 0.37), fill=(8, 8, 8, 255))


def din(d, x, y, r):
    d.ellipse(sc(x - r, y - r, x + r, y + r), fill=(170, 170, 174, 255))
    d.ellipse(sc(x - r * 0.9, y - r * 0.9, x + r * 0.9, y + r * 0.9), fill=(70, 70, 72, 255))
    d.ellipse(sc(x - r * 0.8, y - r * 0.8, x + r * 0.8, y + r * 0.8), fill=(18, 18, 19, 255))
    for k in range(5):
        a = math.radians(-180 + 45 * k)
        px, py = x + r * 0.5 * math.cos(a), y + r * 0.5 * math.sin(a) + r * 0.05
        d.ellipse(sc(px - r * 0.08, py - r * 0.08, px + r * 0.08, py + r * 0.08), fill=(190, 190, 190, 255))
    d.rectangle(sc(x - r * 0.12, y - r * 0.8, x + r * 0.12, y - r * 0.62), fill=(150, 150, 154, 255))


def scale_ring(d, cx, cy, r, size_k=1.0):
    """the white scale round a knob: a ring of short ticks and two longer ones at the ends"""
    lw = max(1, int(round(1.6 * size_k * SS)))
    for k in range(31):
        a = math.radians(-150 + 10 * k)
        long_ = k in (0, 15, 30)
        r0, r1 = r * 1.06, r * (1.26 if long_ else 1.17)
        d.line(sc(cx + r0 * math.sin(a), cy - r0 * math.cos(a), cx + r1 * math.sin(a), cy - r1 * math.cos(a)),
               fill=SILK + (255,), width=lw)


def pattern(img, rect, kind, seed=0, col=RED_PAT):
    """the panel's darker patterns in a rectangle: diagonal stripes, a dot grid, waves, vertical bars"""
    x0, y0, x1, y1 = rect
    lay = Image.new("RGBA", (int((x1 - x0) * SS) + 1, int((y1 - y0) * SS) + 1), (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    w, h = lay.size
    c = col + (255,)
    if kind == "stripes":
        step = 7 * SS
        for k in range(-h, w, step):
            d.line((k, h, k + h * 0.55, 0), fill=c, width=max(1, int(2.6 * SS)))
    elif kind == "dots":
        step = 9 * SS
        for yy in range(0, h + step, step):
            for xx in range(0, w + step, step):
                ox = step // 2 if (yy // step) % 2 else 0
                r = 3.0 * SS
                d.ellipse((xx + ox - r, yy - r, xx + ox + r, yy + r), fill=c)
    elif kind == "waves":
        for yy in range(0, h, int(6 * SS)):
            pts = [(xx, yy + 2.5 * SS * math.sin(xx / (14.0 * SS) + yy * 0.05)) for xx in range(0, w, 4)]
            d.line(pts, fill=c, width=max(1, int(2.2 * SS)))
    elif kind == "bars":
        rnd = random.Random(seed)
        xx = 0
        while xx < w:
            bw = rnd.choice((3, 4, 6)) * SS
            if rnd.random() < 0.7:
                d.rectangle((xx, rnd.randint(0, h // 6), xx + bw, h - rnd.randint(0, h // 5)), fill=c)
            xx += bw + rnd.choice((4, 6, 8)) * SS
    elif kind == "arches":
        r = 26 * SS
        for xx in range(-r, w + r, int(r * 1.0)):
            for k in range(3):
                rr = r - k * 6 * SS
                d.arc((xx - rr, h * 0.25 - rr * 0.2, xx + rr, h * 0.25 + rr * 1.8), 180, 360, fill=c, width=max(1, int(2 * SS)))
    img.alpha_composite(lay, (int(x0 * SS), int(y0 * SS)))


def isotope_logo(d, x, cy, h, col=SILK):
    """ISOTOPE in rounded, open letters of its own (strokes with round ends), left-aligned at x"""
    u = h / 10.0
    S = {"I": [[(0, 0), (0, 10)]],
         "S": [[(7, 1.5), (5.5, 0), (1.5, 0), (0, 1.5), (0, 3.5), (1.5, 5), (5.5, 5), (7, 6.5), (7, 8.5), (5.5, 10), (1.5, 10), (0, 8.5)]],
         "O": [[(1.8, 0), (5.2, 0), (7, 1.8), (7, 8.2), (5.2, 10), (1.8, 10), (0, 8.2), (0, 1.8), (1.8, 0)]],
         "T": [[(0, 0), (7, 0)], [(3.5, 0), (3.5, 10)]],
         "P": [[(0, 10), (0, 0), (5.2, 0), (7, 1.8), (7, 3.7), (5.2, 5.5), (0, 5.5)]],
         "E": [[(7, 0), (0, 0), (0, 10), (7, 10)], [(0, 5), (5.5, 5)]]}
    widths = {"I": 0, "S": 7, "O": 7, "T": 7, "P": 7, "E": 7}
    xx = x
    lw = 1.7 * u
    for ch in "ISOTOPE":
        for st in S[ch]:
            pts = [sc(xx + px * u, cy - 5 * u + py * u) for px, py in st]
            d.line(pts, fill=col + (255,), width=max(1, int(lw * SS)), joint="curve")
            for p in (pts[0], pts[-1]):
                r = lw * SS / 2
                d.ellipse((p[0] - r, p[1] - r, p[0] + r, p[1] + r), fill=col + (255,))
        xx += (widths[ch] + 3.2) * u
    return xx


def nucleus(d, cx, cy, s, col=SILK, fill=RED):
    """the emblem: a cluster of nucleons (two shades), outlined"""
    pts = [(0, 0), (0.55, 0.1), (-0.5, 0.25), (0.15, -0.55), (-0.3, -0.45), (0.25, 0.6), (-0.35, 0.65), (0.75, -0.4)]
    r = s * 0.3
    lw = max(1, int(s * 0.06 * SS))
    for i, (px, py) in enumerate(pts):
        x, y = cx + px * s * 0.62, cy + py * s * 0.62
        d.ellipse(sc(x - r, y - r, x + r, y + r), fill=(fill if i % 2 else (250, 250, 248)) + (255,), outline=col + (255,), width=lw)


# ------------------------------------------------------------------------------------------------ strips and pictures
def knob_strip(size, ribbed):
    """knob_<size>.png: a black skirted knob with a brushed silver cap, its white pointer on the skirt"""
    name = "knob_%d%s.png" % (size, "r" if ribbed else "")
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return name
    S4 = 4
    N = size * S4
    c, R = N / 2, N * 0.47
    body = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    sh = Image.new("L", (N, N), 0)
    ImageDraw.Draw(sh).ellipse((c - R + N * 0.01, c - R + N * 0.04, c + R + N * 0.01, c + R + N * 0.04), fill=200)
    body.paste((0, 0, 0, 255), (0, 0), sh.filter(ImageFilter.GaussianBlur(N * 0.025)))
    bp = body.load()
    capR = R * (0.62 if ribbed else 0.6)
    for y in range(int(c - R) - 1, int(c + R) + 2):
        for x in range(int(c - R) - 1, int(c + R) + 2):
            dx, dy = (x + 0.5 - c), (y + 0.5 - c)
            rr = math.hypot(dx, dy)
            edgeR = R
            if ribbed:                                   # the big knobs' scalloped grip
                ang = math.atan2(dy, dx)
                edgeR = R * (0.955 + 0.045 * math.cos(ang * 18))
            if rr > edgeR:
                continue
            a = min(1.0, (edgeR - rr) / 1.5)
            if rr < capR:
                # brushed aluminium: a conic sheen, lit from the top left
                ang = math.atan2(dy, dx)
                v = 178 + 44 * math.cos(2 * (ang + 2.3)) + 18 * math.cos(6 * ang) - 30 * (rr / capR) ** 4
                v = max(120, min(250, v))
                col = (int(v), int(v), int(v + 4))
                if rr > capR - 1.6 * S4:
                    col = (90, 90, 94)
            else:
                t = (rr - capR) / (R - capR)
                lit = max(0.0, -(dx * 0.55 + dy * 0.83) / max(rr, 1))
                v = 22 + 30 * lit * (1 - t) + (10 if t < 0.12 else 0)
                col = (int(v), int(v), int(v + 2))
            bp[x, y] = col + (int(255 * a),)
    strip = Image.new("RGBA", (size, size * KNOB_FRAMES), (0, 0, 0, 0))
    for f in range(KNOB_FRAMES):
        ang = math.radians(-150.0 + 300.0 * f / (KNOB_FRAMES - 1.0))
        im = body.copy()
        dd = ImageDraw.Draw(im)
        # the pointer: a white line across the skirt, a white dot on the cap's edge
        r0, r1 = capR + (R - capR) * 0.18, R * 0.93
        dd.line([(c + r0 * math.sin(ang), c - r0 * math.cos(ang)), (c + r1 * math.sin(ang), c - r1 * math.cos(ang))],
                fill=(245, 245, 245, 255), width=int(N * 0.045))
        rd, pr = capR * 0.84, N * 0.03
        px, py = c + rd * math.sin(ang), c - rd * math.cos(ang)
        dd.ellipse((px - pr, py - pr, px + pr, py + pr), fill=(250, 250, 250, 255), outline=(60, 60, 60, 255), width=S4 // 2)
        strip.paste(im.resize((size, size), Image.LANCZOS), (0, f * size))
    strip.save(path, optimize=True)
    return name


def led_image(name, r, colour, lit):
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return
    S4 = 4
    size = led_size(r, lit)
    N = size * S4
    im = Image.new("RGBA", (N, N), colour + (0,) if lit else (0, 0, 0, 0))
    c = N / 2
    if lit:
        glow = Image.new("L", (N, N), 0)
        ImageDraw.Draw(glow).ellipse((c - r * S4 * 1.9, c - r * S4 * 1.9, c + r * S4 * 1.9, c + r * S4 * 1.9), fill=140)
        im.putalpha(glow.filter(ImageFilter.GaussianBlur(r * S4 * 0.7)))
        d = ImageDraw.Draw(im)
        d.ellipse((c - r * S4, c - r * S4, c + r * S4, c + r * S4), fill=colour + (255,))
        d.ellipse((c - r * S4 * 0.55, c - r * S4 * 0.6, c + r * S4 * 0.1, c - r * S4 * 0.05), fill=(255, 250, 230, 180))
    else:
        d = ImageDraw.Draw(im)
        d.ellipse((c - r * S4 * 1.15, c - r * S4 * 1.15, c + r * S4 * 1.15, c + r * S4 * 1.15), fill=(20, 20, 20, 255))
        d.ellipse((c - r * S4, c - r * S4, c + r * S4, c + r * S4), fill=colour + (255,))
        d.ellipse((c - r * S4 * 0.55, c - r * S4 * 0.6, c + r * S4 * 0.1, c - r * S4 * 0.05), fill=(255, 255, 255, 50))
    im.resize((size, size), Image.LANCZOS).save(path)


def led_size(r, lit):
    return int(math.ceil(r * 5.6 + 4)) if lit else int(math.ceil(r * 2.4 + 2))


def key_images(w, h):
    """a square white key in its dark bezel: lit (a warm glow in the cap) and dark"""
    on, off = "key_%d_%d_on.png" % (w, h), "key_%d_%d_off.png" % (w, h)
    if os.path.exists(os.path.join(OUT, on)):
        return on, off
    S4 = 4
    for name, lit in ((on, True), (off, False)):
        im = Image.new("RGBA", (w * S4, h * S4), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.rounded_rectangle((0, 0, w * S4 - 1, h * S4 - 1), radius=5 * S4, fill=(24, 22, 22, 255))
        m = int(w * S4 * 0.12)
        top, bot = ((255, 252, 236), (238, 226, 190)) if lit else ((236, 236, 236), (196, 196, 198))
        for y in range(m, h * S4 - m):
            t = (y - m) / float(h * S4 - 2 * m)
            col = tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(3))
            d.line((m, y, w * S4 - m, y), fill=col + (255,))
        d.rectangle((m, m, w * S4 - m, h * S4 - m), outline=(150, 150, 150, 255), width=S4)
        if lit:
            g = Image.new("RGBA", im.size, (255, 200, 80, 0))
            ga = Image.new("L", im.size, 0)
            ImageDraw.Draw(ga).ellipse((w * S4 * 0.15, h * S4 * 0.15, w * S4 * 0.85, h * S4 * 0.85), fill=110)
            g.putalpha(ga.filter(ImageFilter.GaussianBlur(w * S4 * 0.14)))
            im.alpha_composite(g)
        im.resize((w, h), Image.LANCZOS).save(os.path.join(OUT, name))
    return on, off


def plug_image(size, colour):
    """plug_<size>_<rgb>.png: a patch cable's plug in a socket, seen from above (its coloured sleeve, ribbed)"""
    name = "plug_%d_%02x%02x%02x.png" % (size, colour[0], colour[1], colour[2])
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return name
    S4 = 4
    N = size * S4
    c = N / 2
    im = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    sh = Image.new("L", (N, N), 0)
    ImageDraw.Draw(sh).ellipse((c - N * 0.46, c - N * 0.42, c + N * 0.48, c + N * 0.5), fill=150)
    im.paste((0, 0, 0, 255), (0, 0), sh.filter(ImageFilter.GaussianBlur(N * 0.03)))
    R_ = N * 0.44
    dark = tuple(int(v * 0.5) for v in colour)
    for i in range(40):
        a0 = 360.0 * i / 40
        lit = 0.62 + 0.38 * math.cos(math.radians(a0 - 315))
        col = tuple(min(255, int(v * lit + 20 * (1 - lit))) for v in colour)
        pts = [(c, c)] + [(c + R_ * math.sin(math.radians(a0 + t * 3)), c - R_ * math.cos(math.radians(a0 + t * 3))) for t in range(4)]
        d.polygon(pts, fill=col + (255,))
    d.ellipse((c - R_ * 0.64, c - R_ * 0.64, c + R_ * 0.64, c + R_ * 0.64), fill=dark + (255,))
    d.ellipse((c - R_ * 0.5, c - R_ * 0.5, c + R_ * 0.5, c + R_ * 0.5), fill=colour + (255,))
    d.ellipse((c - R_ * 0.18, c - R_ * 0.18, c + R_ * 0.18, c + R_ * 0.18), fill=(30, 30, 32, 255))
    d.ellipse((c - R_ * 0.42, c - R_ * 0.44, c - R_ * 0.05, c - R_ * 0.16), fill=(255, 255, 255, 80))
    im.resize((size, size), Image.LANCZOS).save(path)
    return name


def text_button(name, w, h, t, lit, size):
    path = os.path.join(OUT, name)
    if os.path.exists(path):
        return
    S4 = 4
    im = Image.new("RGBA", (w * S4, h * S4), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    fill, ink, edge = ((250, 248, 244), INK, (255, 255, 255)) if lit else ((150, 20, 24), (250, 200, 200), (196, 60, 62))
    d.rounded_rectangle((S4, S4, w * S4 - S4, h * S4 - S4), radius=6 * S4, fill=fill + (255,), outline=edge + (255,), width=S4 * 2)
    f = ImageFont.truetype(font_path("bold"), int(size * S4))
    d.text((w * S4 / 2, h * S4 / 2), t, font=f, fill=ink + (255,), anchor="mm")
    im.resize((w, h), Image.LANCZOS).save(path)


# ------------------------------------------------------------------------------------------------ a page
class Ctx:
    def __init__(self, index, params, defs):
        self.index, self.params, self.defs = index, params, defs
        self.children, self.prev = [], []

    def bind(self, p):
        return [("Data", "Parameter %d" % self.index[p])]


def place_knob(ctx, d, p, cx, cy, size, bipolar=False, ribbed=False, ring=True):
    r = size / 2
    if ring:
        scale_ring(d, cx, cy, r, size / 60.0)
    strip = knob_strip(size, ribbed)
    rect = (cx - r, cy - r, size, size)
    cname = "knob_%d%s_%s" % (size, "r" if ribbed else "", "bi" if bipolar else "uni")
    if cname not in ctx.defs:
        ctx.defs[cname] = component([focus_ring(size, size), film("knob", strip, KNOB_FRAMES, (0, 0, size, size))],
                                    "knob overlay bipolar" if bipolar else "knob overlay")
    ctx.children.append(entry(p, cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p), focus="Yes"))
    ctx.prev.append(("knob", p, rect, strip, KNOB_FRAMES))


def place_toggle(ctx, p, on, off, rect, k=1, n=1):
    cname = "btn_%s_%s_%d_%d_%d_%d" % (on[:-4], off[:-4], k, n, round(rect[2]), round(rect[3]))
    if cname not in ctx.defs:
        ctx.defs[cname] = component([button("button", on, off, k, n, (0, 0, rect[2], rect[3]))], qlink=False)
    ctx.children.append(entry("%s %d" % (p, k), cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p)))
    ctx.prev.append(("button", p, rect, on, off, k, n))


def place_focus(ctx, p, rect):
    """a touch target that gives a parameter the Q-Link (and its overlay on a double touch)"""
    cname = "focus_%d_%d" % (round(rect[2]), round(rect[3]))
    if cname not in ctx.defs:
        ctx.defs[cname] = component([focus_ring(round(rect[2]), round(rect[3]))], "knob overlay")
    ctx.children.append(entry(p + " focus", cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p), focus="Yes"))


def place_value(ctx, p, rect, size, colour, just="centred", touch=True):
    w, h = round(rect[2]), round(rect[3])
    cname = "value_%d_%d_%d_%s_%s_%d" % (w, h, size, colour, just.split()[0], 1 if touch else 0)
    if cname not in ctx.defs:
        kids = [focus_ring(w, h)] if touch else []
        ctx.defs[cname] = component(kids + [label("Value", (0, 0, w, h), size, colour, just + " verticallyCentred" if just != "centred" else just, "Bold")],
                                    "knob overlay" if touch else None, qlink=touch)
    ctx.children.append(entry(p + " value", cname, obj(("version", 1), ("handleName", "Data")), rect, remap=ctx.bind(p),
                              focus="Yes" if touch else "No"))
    ctx.prev.append(("value", p, rect, size, colour, just))


def led_radio(ctx, img, p, x, y, r, k, n, colour=AMBER_ON, extra_conds=()):
    """a light that is a choice's (or a position's) button: touch it to choose; lit while chosen (and for extra_conds)"""
    on, off = "led_%02x%02x%02x_%d_on.png" % (colour + (r,)), "led_%d_off.png" % r
    led_image(on, r, colour, True)
    led_image(off, r, LED_OFF, False)
    so, sf = led_size(r, True), led_size(r, False)
    dark = Image.open(os.path.join(OUT, off)).resize((sf * SS, sf * SS), Image.LANCZOS)
    img.alpha_composite(dark, sc(x - sf / 2, y - sf / 2))
    # the touch target (an empty-looking button: the lit picture is the condition's)
    blank = "blank_%d.png" % so
    if not os.path.exists(os.path.join(OUT, blank)):
        Image.new("RGBA", (so, so), (0, 0, 0, 0)).save(os.path.join(OUT, blank))
    place_toggle(ctx, p, on, blank, (x - so / 2, y - so / 2, so, so), k, n)
    for kk in extra_conds:
        ctx.children.append(image("%s light %d" % (p, kk), on, (x - so / 2, y - so / 2, so, so),
                                  cond="IndexedEnabling/%d/%d/Parameter %d" % (kk, n, ctx.index[p])))


def lamp(ctx, img, p, x, y, r, colour):
    """a light shown while a two-state parameter is on (the LFO's, the S&H's)"""
    on, off = "led_%02x%02x%02x_%d_on.png" % (colour + (r,)), "led_%d_off.png" % r
    led_image(on, r, colour, True)
    led_image(off, r, LED_OFF, False)
    so, sf = led_size(r, True), led_size(r, False)
    img.alpha_composite(Image.open(os.path.join(OUT, off)).resize((sf * SS, sf * SS), Image.LANCZOS), sc(x - sf / 2, y - sf / 2))
    ctx.children.append(image(p + " lamp", on, (x - so / 2, y - so / 2, so, so), cond="IndexedEnabling/1/2/Parameter %d" % ctx.index[p]))


def static_led(img, x, y, r, colour):
    name = "led_%02x%02x%02x_%d_on.png" % (colour + (r,))
    led_image(name, r, colour, True)
    so = led_size(r, True)
    img.alpha_composite(Image.open(os.path.join(OUT, name)).resize((so * SS, so * SS), Image.LANCZOS), sc(x - so / 2, y - so / 2))


def plugs(ctx, in_at, out_at, size):
    """each cable's plug in the jack its source and its destination choose (a picture shown under that condition)"""
    for c in range(8):
        img = plug_image(size, CABLES[c])
        for which, at, n in (("From", out_at, 24), ("To", in_at, 32)):
            p = "Cable %d %s" % (c + 1, which)
            for k in range(n):
                x, y = at(k)
                ctx.children.append(image("cable %d %s %d" % (c + 1, which, k + 1), img, (x - size / 2, y - size / 2, size, size),
                                          cond="IndexedEnabling/%d/%d/Parameter %d" % (k + 1, n + 1, ctx.index[p])))


# ------------------------------------------------------------------------------------------------ F1 PANEL
EX, EY = 1280.0 / 1935.0, 0.93          # the panel's x and y scales (it is stretched a little in height)
E = EX


def P(x, y):
    return ((x - 32) * EX, (y - 12) * EY)


def draw_panel(ctx, img):
    d = ImageDraw.Draw(img)
    d.rectangle((0, 0, W * SS, H * SS), fill=(22, 14, 14, 255))
    x0, y0 = P(32, 8)
    x1, y1 = P(1967, 612)
    d.rectangle(sc(x0, y0, x1, y1), fill=RED + (255,))
    wood(d, 0, P(32, 0)[0] + 1, 0, y1, 1)
    wood(d, P(1967, 0)[0] - 1, W, 0, y1, 2)
    # the patterns (darker red)
    for rect, kind in (((40, 104, 486, 250), "dots"), ((494, 20, 634, 70), "dots"), ((642, 20, 872, 90), "bars"),
                       ((880, 20, 1238, 72), "dots"), ((880, 178, 1238, 212), "waves"), ((642, 324, 758, 350), "dots"),
                       ((642, 464, 758, 490), "dots"), ((766, 324, 1238, 350), "arches"), ((766, 464, 1238, 490), "arches"),
                       ((1246, 20, 1478, 72), "dots"), ((1246, 178, 1478, 214), "bars"), ((1246, 324, 1478, 356), "bars"),
                       ((1246, 464, 1478, 496), "bars"), ((1752, 20, 1952, 604), "stripes"), ((1488, 20, 1752, 604), "stripes")):
        a, b = P(rect[0], rect[1])
        c, e = P(rect[2], rect[3])
        pattern(img, (a, b, c, e), kind, seed=int(rect[0]), col=RED_PAT if rect[0] < 1752 else (88, 64, 66))
    d = ImageDraw.Draw(img)
    # the patch bay's input half lighter (the photo's two halves)
    a, b = P(1488, 20)
    c, e = P(1752, 604)
    lay = Image.new("RGBA", (int((c - a) * SS), int((e - b) * SS)), RED + (110,))
    img.alpha_composite(lay, sc(a, b))
    d = ImageDraw.Draw(img)
    # the frames
    lw = max(1, int(2.0 * E * SS))
    for (fx0, fy0, fx1, fy1) in FRAMES:
        d.rounded_rectangle(sc(*P(fx0, fy0), *P(fx1, fy1)), radius=int(9 * E * SS), outline=SILK + (255,), width=lw)
    # the oscillators' inner lines: the OCTAVE tree, the shape lights' brackets, the width arcs
    def line(pts, w=2.0):
        d.line([sc(*P(*q)) for q in pts], fill=SILK + (255,), width=max(1, int(w * E * SS)), joint="curve")
    line([(282, 248), (282, 260), (234, 260), (234, 300), (234, 330), (196, 330), (196, 410), (226, 410)])
    line([(282, 260), (330, 260), (330, 330), (368, 330), (368, 410), (338, 410)])
    line([(234, 300), (246, 300)])
    line([(330, 300), (318, 300)])
    line([(270, 445), (270, 604)])
    line([(294, 445), (294, 604)])
    for x, side in ((122, 1), (440, -1)):
        line([(x, 311), (x, 454)])
        for y in SHAPE_Y:
            line([(x, y), (x - 6 * side, y)])
    for cx in (165, 397):
        for k in (1, 2):
            r = 46 + 9 * k
            a, b = P(cx - r, 521 - r)
            c, e = P(cx + r, 521 + r)
            d.arc(sc(a, b, c, e), 145, 215, fill=SILK + (255,), width=max(1, int(3 * E * SS)))
            d.arc(sc(a, b, c, e), -35, 35, fill=SILK + (255,), width=max(1, int(3 * E * SS)))
    # the LFO's arc of lights
    a, b = P(759 - 60, 224 - 60)
    c, e = P(759 + 60, 224 + 60)
    d.arc(sc(a, b, c, e), 130, 410, fill=SILK + (255,), width=max(1, int(6 * E * SS)))
    # the name and the emblem where the maker's are
    nucleus(d, *P(98, 56), 34 * E)
    isotope_logo(d, P(150, 0)[0], P(0, 52)[1], 40 * E)
    text(d, P(298, 0)[0], P(0, 88)[1], "PARAPHONIC  ·  SEMI-MODULAR", 11 * E * 1.2, (255, 214, 214), kind="medium")
    # screws
    for (x, y) in ((72, 22), (72, 598), (795, 22), (795, 598), (1205, 22), (1205, 598), (1922, 22), (1922, 598)):
        screw(d, *P(x, y), 9 * E)
    # legends, tabs, wave pictures
    for (x, y, t, s) in LEGENDS:
        text(d, *P(x, y), t, s * E)
    for (x, y, t) in TABS:
        tab(d, *P(x, y), t, 17 * E)
    for p, (lx, ix) in SHAPE_LEDS.items():
        for k, y in enumerate(SHAPE_Y):
            wave(d, WAVE_ICONS[k], *P(ix, y), 20 * E)
    for (_, y, kind) in MODE_LEDS:
        wave(d, kind, *P(530, y), 20 * E)
    for (_, _, _, kind, ix, iy) in LFO_LEDS:
        wave(d, kind, *P(ix, iy), 20 * E)
    # the patch bay
    for i, t in enumerate(IN_LABELS):
        x, y = in_jack(i)
        jack(d, *P(x, y), 19 * E)
        text(d, *P(x, y + 32), t, 11.5 * E * 1.15, kind="bold")
    for o, t in enumerate(OUT_LABELS):
        x, y = out_jack(o)
        jack(d, *P(x, y), 19 * E)
        cx, cy = P(x, y + 32)
        f = font("bold", 11.5 * E * 1.15)
        w = d.textlength(t, font=f) / SS + 6
        d.rounded_rectangle(sc(cx - w / 2, cy - 7.5 * E * 1.15, cx + w / 2, cy + 7.5 * E * 1.15), radius=int(2 * SS), fill=SILK + (255,))
        d.text(sc(cx, cy), t, font=f, fill=INK + (255,), anchor="mm")
    din(d, *P(1420, 100), 37 * E)
    # the knobs
    for (p, x, y, kind, bi) in KNOBS:
        cx, cy = P(x, y)
        size = int(round(2 * KNOB_R[kind] * E)) // 2 * 2
        place_knob(ctx, d, p, cx, cy, size, bipolar=bi, ribbed=(kind != "std"))
    # the keys
    ks = int(round(38 * E))
    on, off = key_images(ks, ks)
    for (p, x, y) in TOGGLES:
        cx, cy = P(x, y)
        place_toggle(ctx, p, on, off, (cx - ks / 2, cy - ks / 2, ks, ks))
    for (p, x, y) in STEPPERS:
        cx, cy = P(x, y)
        img.alpha_composite(Image.open(os.path.join(OUT, off)).resize((ks * SS, ks * SS), Image.LANCZOS), sc(cx - ks / 2, cy - ks / 2))
        place_focus(ctx, p, (cx - ks / 2, cy - ks / 2, ks, ks))
    # the lights
    lr = 6
    for p, (lx, _) in SHAPE_LEDS.items():
        for k, y in enumerate(SHAPE_Y):
            led_radio(ctx, img, p, *P(lx, y), lr, 4 - k, 5)
    for p, x in RANGE_LEDS.items():
        for k, y in RANGE_Y.items():
            led_radio(ctx, img, p, *P(x, y), lr, k, 4, extra_conds=(3,))
    for (k, y, _) in MODE_LEDS:
        led_radio(ctx, img, "VCF Mode", *P(502, y), lr, k, 3)
    for (k, x, y, _, _, _) in LFO_LEDS:
        led_radio(ctx, img, "LFO Shape", *P(x, y), lr, k, 5)
    lamp(ctx, img, "LFO Light", *P(760, 72), 6, BLUE_ON)
    lamp(ctx, img, "S&H Light", *P(1359, 214), 6, BLUE_ON)
    static_led(img, *P(999, 214), 5, (255, 60, 40))
    static_led(img, *P(1359, 72), 5, AMBER_ON)
    d = ImageDraw.Draw(img)
    # the strip under the panel: the program (touch it to choose one), and where the other pages are
    by = P(0, 612)[1]
    d.rectangle(sc(0, by, W, H), fill=(18, 12, 12, 255))
    d.rounded_rectangle(sc(14, by + 8, 520, H - 8), radius=int(5 * SS), fill=(6, 6, 6, 255), outline=(120, 30, 32, 255), width=SS)
    text(d, 30, (by + H) / 2, "PROGRAM", 15, (230, 120, 120), kind="bold", anchor="lm")
    place_value(ctx, "Program View", (118, by + 10, 396, H - by - 20), 22, argb((255, 236, 200)), "left", touch=False)
    place_focus(ctx, "Program", (14, by + 8, 506, H - by - 16))
    text(d, 1266, (by + H) / 2, "F2: the sections   ·   F3: the cables   ·   F4: setup   ·   F5: effects", 14, (220, 150, 150), kind="reg", anchor="rm")
    plugs(ctx, lambda i: P(*in_jack(i)), lambda o: P(*out_jack(o)), int(round(34 * E)))


def panel_banks():
    def rect(x0, y0, x1, y1):
        a, b = P(x0, y0)
        c, e = P(x1, y1)
        return (a, b, c - a, e - b)
    return [(rect(40, 104, 486, 460), ["OSC1 Tune", "OSC1 Shape", "OSC2 Tune", "OSC2 Shape"]),
            (rect(494, 20, 634, 604), ["VCF Freq", "VCF Reso", "Mod Depth", "Env Depth"]),
            (rect(642, 20, 1238, 316), ["LFO Rate", "LFO Shape", "Delay Time", "Delay Mix"]),
            (rect(766, 324, 1238, 458), ["Env1 Attack", "Env1 Decay", "Env1 Sustain", "Env1 Release"])]


# ------------------------------------------------------------------------------------------------ the other pages
def frame(img):
    """a zoomed page: the red panel between the wooden cheeks"""
    d = ImageDraw.Draw(img)
    d.rectangle((0, 0, W * SS, H * SS), fill=RED + (255,))
    wood(d, 0, 12, 0, H, 4)
    wood(d, W - 12, W, 0, H, 5)
    return d


def section(img, d, rect, title, pat="dots"):
    x0, y0, x1, y1 = rect
    pattern(img, (x0 + 3, y0 + 3, x1 - 3, y0 + 13), pat, seed=int(x0 + y0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle(sc(x0, y0, x1, y1), radius=int(10 * SS), outline=SILK + (255,), width=2 * SS)
    if title:
        tab(d, (x0 + x1) / 2, y1, title, 17)
    return d


ROW_H = 146
COL_X = [280, 470, 660, 850]


def row_title(d, y, t):
    tab(d, 128, y, t, 19, pad=26)


def knob_cell(ctx, d, p, x, y, title, bipolar=False, size=70):
    text(d, x, y - 50, title, 17)
    place_knob(ctx, d, p, x, y, size, bipolar=bipolar)
    place_value(ctx, p, (x - 80, y + 41, 160, 22), 15, argb((255, 236, 200)), touch=False)


def key_cell(ctx, d, p, x, y, title, size=46):
    text(d, x, y - 50, title, 17)
    on, off = key_images(size, size)
    place_toggle(ctx, p, on, off, (x - size / 2, y - size / 2, size, size))
    place_value(ctx, p, (x - 80, y + 41, 160, 22), 15, argb((255, 236, 200)), touch=False)


def choice_cell(ctx, d, p, x, y, title, labels, cols=2, bw=76, bh=34):
    text(d, x, y - 50, title, 17)
    n = len(labels)
    rows = (n + cols - 1) // cols
    gx, gy = 6, 6
    tw = cols * bw + (cols - 1) * gx
    th = rows * bh + (rows - 1) * gy
    for k, t in enumerate(labels):
        r, c = divmod(k, cols)
        on = "tb_%s_%d_%d_%d_on.png" % (p.replace(" ", "").replace("&", ""), k, bw, bh)
        off = on.replace("_on.png", "_off.png")
        text_button(on, bw, bh, t, True, 15)
        text_button(off, bw, bh, t, False, 15)
        place_toggle(ctx, p, on, off, (x - tw / 2 + c * (bw + gx), y - th / 2 + 8 + r * (bh + gy), bw, bh), k, n)


ROW_PAGES = {
    "OSC · VCF": [
        ("OSC 1", [("knob", "OSC1 Tune", "TUNE", True), ("knob", "OSC1 Shape", "SHAPE"), ("knob", "OSC1 Width", "WIDTH"),
                   ("choice", "OSC1 Range", "RANGE", ["32'", "16'", "8'", "WIDE"])]),
        ("OSC 2", [("knob", "OSC2 Tune", "TUNE", True), ("knob", "OSC2 Shape", "SHAPE"), ("knob", "OSC2 Width", "WIDTH"),
                   ("choice", "OSC2 Range", "RANGE", ["32'", "16'", "8'", "WIDE"])]),
        ("MIX", [("knob", "OSC Mix", "OSC MIX"), ("knob", "Noise", "NOISE"), ("key", "OSC Sync", "OSC SYNC"),
                 ("key", "Paraphonic", "PARAPHONIC")]),
        ("VCF", [("knob", "VCF Freq", "FREQ"), ("knob", "VCF Reso", "RESO"), ("knob", "Mod Depth", "MOD DEPTH", True),
                 ("knob", "Env Depth", "ENV DEPTH", True)]),
    ],
    "ENV · LFO": [
        ("ENVELOPE 1", [("knob", "Env1 Attack", "A"), ("knob", "Env1 Decay", "D"), ("knob", "Env1 Sustain", "S"),
                        ("knob", "Env1 Release", "R")]),
        ("ENVELOPE 2", [("knob", "Env2 Attack", "A"), ("knob", "Env2 Decay", "D"), ("knob", "Env2 Sustain", "S"),
                        ("knob", "Env2 Release", "R")]),
        ("LFO", [("knob", "LFO Rate", "RATE"), ("knob", "LFO Shape", "SHAPE"), ("key", "LFO Key Sync", "KEY SYNC"),
                 ("choice", "LFO Sync", "CLOCK", ["FREE", "MPC"])]),
        ("UTILITY", [("knob", "S&H Rate", "S&H RATE"), ("knob", "S&H Glide", "S&H GLIDE"), ("knob", "Slew", "SLEW"),
                     ("knob", "Porta Time", "PORTA TIME")]),
    ],
    "FX · OUT": [
        ("DELAY", [("knob", "Delay Time", "TIME"), ("knob", "Repeats", "REPEATS"), ("knob", "Delay Mix", "MIX"),
                   ("choice", "Delay Sync", "CLOCK", ["FREE", "MPC"])]),
        ("OVERDRIVE", [("knob", "Drive", "DRIVE"), ("knob", "Tone", "TONE"), ("knob", "OD Level", "LEVEL"),
                       ("knob", "Volume", "VOLUME")]),
        ("VCA · ATT", [("knob", "VCA Bias", "VCA BIAS"), ("knob", "VCA Velocity", "VELOCITY"), ("knob", "Att 1", "ATT 1"),
                       ("knob", "Att 2", "ATT 2 (PWM)")]),
    ],
}
# what the right-hand side of each row shows (lights, waves): a small panel of its own
SIDE_X = 1110


def draw_rows(ctx, img, name):
    d = frame(img)
    rows = ROW_PAGES[name]
    top = 26
    for i, (title, cells) in enumerate(rows):
        y0 = top + i * ROW_H
        d = section(img, d, (24, y0, 1256, y0 + ROW_H - 12), None, ("dots", "waves", "arches", "bars")[i % 4])
        row_title(d, y0 + (ROW_H - 12) / 2, title)
        cy = y0 + 70
        for j, cell in enumerate(cells):
            kind, p, t = cell[0], cell[1], cell[2]
            x = COL_X[j]
            if kind == "knob":
                knob_cell(ctx, d, p, x, cy, t, bipolar=(len(cell) > 3 and cell[3] is True))
            elif kind == "key":
                key_cell(ctx, d, p, x, cy, t)
            else:
                choice_cell(ctx, d, p, x, cy, t, cell[3])
        side(ctx, img, d, name, i, y0, cy)
        d = ImageDraw.Draw(img)
    if len(rows) < 4:
        y0 = top + len(rows) * ROW_H
        nucleus(d, 120, y0 + 66, 44)
        isotope_logo(d, 170, y0 + 64, 40)
        text(d, 1240, y0 + 66, "Each row: the four Q-Links.  F2 again: the next page.", 14, (255, 214, 214), kind="reg", anchor="rm")
    return d


def side(ctx, img, d, name, i, y0, cy):
    """the extra controls at a row's end: the wave lights, the filter's modes and key track"""
    d = ImageDraw.Draw(img)
    x = SIDE_X
    if name == "OSC · VCF" and i < 2:
        p = "OSC%d Shape" % (i + 1)
        for k in range(5):
            xx = x - 80 + 40 * k
            wave(d, ["sine", "tri", "saw", "square", "tonemod"][k], xx, cy - 22, 24)
            led_radio(ctx, img, p, xx, cy + 14, 7, k, 5)
        text(d, x, cy + 40, "touch a wave", 12, (255, 214, 214), kind="reg")
    elif name == "OSC · VCF" and i == 3:
        for j, (k, kind) in enumerate(((0, "lp"), (1, "bp"), (2, "hp"))):
            xx = x - 70 + 46 * j
            wave(d, kind, xx, cy - 22, 24)
            led_radio(ctx, img, "VCF Mode", xx, cy + 14, 7, k, 3)
        on, off = key_images(40, 40)
        text(d, x + 92, cy - 42, "KEY TRK", 13)
        place_toggle(ctx, "Key Track", on, off, (x + 72, cy - 26, 40, 40))
    elif name == "ENV · LFO" and i == 2:
        for k in range(5):
            xx = x - 80 + 40 * k
            wave(d, ["sine", "tri", "saw", "square", "ramp"][k], xx, cy - 22, 24)
            led_radio(ctx, img, "LFO Shape", xx, cy + 14, 7, k, 5)
        lamp(ctx, img, "LFO Light", x + 100, cy - 50, 6, BLUE_ON)
    elif name == "ENV · LFO" and i == 3:
        lamp(ctx, img, "S&H Light", x - 70, cy - 20, 6, BLUE_ON)
        text(d, x + 20, cy - 20, "S&H CLOCK", 13, anchor="mm")


def row_banks(name):
    rows = ROW_PAGES[name]
    banks = []
    for i, (_, cells) in enumerate(rows):
        y0 = 26 + i * ROW_H
        banks.append(((180, y0, 760, ROW_H - 12), [c[1] for c in cells] + [None] * (4 - len(cells))))
    return banks


# ------------------------------------------------------------------------------------------------ F3 PATCH
PX = [46, 112, 178, 244, 318, 384, 450]
PY = [52 + 70 * r for r in range(8)]


def bay_in(i):
    return PX[i % 4], PY[i // 4]


def bay_out(o):
    return PX[4 + o % 3], PY[o // 3]


def draw_patch(ctx, img, first):
    d = frame(img)
    # the patch bay, larger, on the left
    pattern(img, (22, 14, 280, 610), "stripes")
    pattern(img, (284, 14, 486, 610), "stripes", col=(88, 64, 66))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle(sc(20, 12, 488, 612), radius=int(10 * SS), outline=SILK + (255,), width=2 * SS)
    tab(d, 145, 16, "IN", 15)
    tab(d, 384, 16, "OUT", 15)
    for i, t in enumerate(IN_LABELS):
        x, y = bay_in(i)
        jack(d, x, y, 17)
        text(d, x, y + 27, t, 10.5, kind="bold")
    for o, t in enumerate(OUT_LABELS):
        x, y = bay_out(o)
        jack(d, x, y, 17)
        f = font("bold", 10.5)
        w = d.textlength(t, font=f) / SS + 6
        d.rounded_rectangle(sc(x - w / 2, y + 20, x + w / 2, y + 34), radius=int(2 * SS), fill=SILK + (255,))
        d.text(sc(x, y + 27), t, font=f, fill=INK + (255,), anchor="mm")
    plugs(ctx, bay_in, bay_out, 30)
    # the cables
    for r in range(4):
        c = first + r
        y0 = 14 + 150 * r
        d = section(img, d, (500, y0, 1256, y0 + 140), None, ("dots", "waves", "arches", "bars")[r])
        cy = y0 + 76
        pi = plug_image(44, CABLES[c])
        img.alpha_composite(Image.open(os.path.join(OUT, pi)).resize((44 * SS, 44 * SS), Image.LANCZOS), sc(520, cy - 22))
        d = ImageDraw.Draw(img)
        tab(d, 542, y0 + 2, "CABLE %d" % (c + 1), 15)
        for (t, p, x0) in (("FROM (OUT)", "Cable %d From" % (c + 1), 584), ("TO (IN)", "Cable %d To" % (c + 1), 818)):
            text(d, x0 + 105, cy - 44, t, 15)
            d.rounded_rectangle(sc(x0, cy - 24, x0 + 210, cy + 24), radius=int(6 * SS), fill=(24, 8, 8, 255), outline=SILK + (255,), width=SS)
            place_value(ctx, p, (x0 + 4, cy - 20, 202, 40), 22, argb(CABLES[c] if c != 6 else (200, 200, 204)))
        d.polygon([sc(798, cy - 9), sc(812, cy), sc(798, cy + 9)], fill=SILK + (255,))
        text(d, 1118, cy - 50, "LEVEL", 15)
        place_knob(ctx, d, "Cable %d Level" % (c + 1), 1118, cy, 60, bipolar=True)
        place_value(ctx, "Cable %d Level" % (c + 1), (1156, cy + 18, 96, 26), 15, argb((255, 236, 200)), "left", touch=False)
    text(d, 1250, 626 - 9, "F3 again: cables %s" % ("5-8" if first == 0 else "1-4"), 12, (255, 214, 214), kind="reg", anchor="rm")
    return d


def patch_banks(first):
    return [((500, 14 + 150 * r, 756, 140), ["Cable %d From" % (first + r + 1), "Cable %d To" % (first + r + 1),
                                              "Cable %d Level" % (first + r + 1), None]) for r in range(4)]


# ------------------------------------------------------------------------------------------------ F5 EFFECTS
ROUTINGS = ["1 > 2 > 3 > 4", "1+2 > 3 > 4", "1>2  +  3>4", "1 + 2 + 3 + 4"]


def draw_fx(ctx, img):
    d = frame(img)
    for i in range(4):
        y0 = 26 + i * ROW_H
        n = "FX%d" % (i + 1)
        d = section(img, d, (24, y0, 1256, y0 + ROW_H - 12), None, ("dots", "waves", "arches", "bars")[i])
        row_title(d, y0 + (ROW_H - 12) / 2, "FX %d" % (i + 1))
        cy = y0 + 70
        # the type: its name in a window (touch it: then turn the Q-Link, or touch twice for the overlay)
        text(d, COL_X[0], cy - 50, "TYPE", 17)
        d.rounded_rectangle(sc(COL_X[0] - 92, cy - 24, COL_X[0] + 92, cy + 24), radius=int(6 * SS), fill=(24, 8, 8, 255),
                            outline=SILK + (255,), width=SS)
        place_value(ctx, n + " Type", (COL_X[0] - 88, cy - 20, 176, 40), 21, argb((255, 236, 200)))
        knob_cell(ctx, d, n + " Mix", COL_X[1], cy, "MIX")
        knob_cell(ctx, d, n + " Param 1", COL_X[2], cy, "PARAM 1")
        knob_cell(ctx, d, n + " Param 2", COL_X[3], cy, "PARAM 2")
        d = ImageDraw.Draw(img)
    # the routing: four keys down the right-hand side, over the rows
    text(d, SIDE_X, 26 + 20, "ROUTING", 17)
    bw, bh = 200, 44
    for k, t in enumerate(ROUTINGS):
        on = "tb_FXRouting_%d_%d_%d_on.png" % (k, bw, bh)
        off = on.replace("_on.png", "_off.png")
        text_button(on, bw, bh, t, True, 17)
        text_button(off, bw, bh, t, False, 17)
        place_toggle(ctx, "FX Routing", on, off, (SIDE_X - bw / 2, 26 + k * ROW_H + 70 - bh / 2, bw, bh), k, 4)
    text(d, SIDE_X, 26 + 3 * ROW_H + 112, "the effects come after the delay", 12, (255, 214, 214), kind="reg")
    return d


def fx_banks():
    return [((180, 26 + i * ROW_H, 760, ROW_H - 12), ["FX%d Type" % (i + 1), "FX%d Mix" % (i + 1), "FX%d Param 1" % (i + 1),
                                                     "FX%d Param 2" % (i + 1)]) for i in range(4)]


# ------------------------------------------------------------------------------------------------ F4 SETUP
SETUP_LEFT = [("Note Priority", "NOTE PRIORITY", ["LAST", "LOW", "HIGH"], "Which held keys the oscillators play."),
              ("Env Retrigger", "ENVELOPES", ["LEGATO", "RETRIGGER"], "A key held over another: go on, or start again."),
              ("Tune Snap", "TUNE SNAP", ["OFF", "SEMITONES"], "The TUNE knobs in semitones (intervals in tune)."),
              ("VCF Mod Source", "VCF MOD SOURCE", ["OFF", "VELOCITY", "WHEEL", "PRESSURE"], "What moves the filter besides its knobs."),
              ("Assign Out", "ASSIGN OUT", ["OSC1 CV", "OSC2 CV", "VEL", "WHEEL", "PRESS"], "The ASSIGN jack's voltage.")]
SETUP_RIGHT = [("OSC1 Shapes", "OSC 1 SHAPES", ["BLEND", "SWITCH"], "SHAPE morphs between waves, or steps."),
               ("OSC2 Shapes", "OSC 2 SHAPES", ["BLEND", "SWITCH"], ""),
               ("LFO Shapes", "LFO SHAPES", ["BLEND", "SWITCH"], ""),
               ("LFO Sync", "LFO CLOCK", ["FREE", "MPC"], "MPC: RATE picks a division of the bar."),
               ("LFO One Shot", "LFO ONE SHOT", ["OFF", "ON"], "With KEY SYNC: one cycle per key."),
               ("Delay Sync", "DELAY CLOCK", ["FREE", "MPC"], "MPC: TIME picks a note value."),
               ("MIDI Learn Block", "MIDI LEARN BLOCK", ["OFF", "LIGHTS", "ALL"], "What MIDI Learn must not catch from Isotope.")]


def choice_row(ctx, d, p, title, labels, hint, x0, y, width, bh=36):
    text(d, x0, y - 24, title, 15, anchor="lm")
    if hint:
        text(d, x0 + width, y - 24, hint, 11.5, (255, 214, 214), kind="reg", anchor="rm")
    n = len(labels)
    gap = 6
    bw = int((width - gap * (n - 1)) / n)
    for k, t in enumerate(labels):
        on = "tb_%s_%d_%d_%d_on.png" % (p.replace(" ", "").replace("&", ""), k, bw, bh)
        off = on.replace("_on.png", "_off.png")
        text_button(on, bw, bh, t, True, 15 if bw > 80 else 13)
        text_button(off, bw, bh, t, False, 15 if bw > 80 else 13)
        place_toggle(ctx, p, on, off, (x0 + k * (bw + gap), y - 6, bw, bh), k, n)


def draw_setup(ctx, img):
    d = frame(img)
    d = section(img, d, (24, 14, 640, 612), None, "dots")
    d = section(img, d, (648, 14, 1256, 612), None, "waves")
    for i, (p, t, labels, hint) in enumerate(SETUP_LEFT):
        choice_row(ctx, d, p, t, labels, hint, 44, 70 + 80 * i, 576)
    for i, (p, t, labels, hint) in enumerate(SETUP_RIGHT):
        choice_row(ctx, d, p, t, labels, hint, 668, 66 + 67 * i, 568)
    # the knobs: the filter's MIDI modulation, velocity, bend; the program
    y = 512
    for (p, t, x) in (("VCF Mod Amount", "MOD AMOUNT", 80), ("VCA Velocity", "VELOCITY", 220), ("Bend Range", "BEND RANGE", 360)):
        text(d, x, y - 40, t, 14)
        place_knob(ctx, d, p, x, y + 10, 52)
        place_value(ctx, p, (x - 60, y + 44, 120, 22), 14, argb((255, 236, 200)), touch=False)
    py = 562
    text(d, 668, py - 36, "PROGRAM", 15, anchor="lm")
    d.rounded_rectangle(sc(668, py - 20, 1236, py + 30), radius=int(6 * SS), fill=(24, 8, 8, 255), outline=SILK + (255,), width=SS)
    place_value(ctx, "Program View", (680, py - 16, 548, 42), 24, argb((255, 236, 200)), "left", touch=False)
    place_focus(ctx, "Program", (668, py - 20, 568, 50))
    nucleus(d, 462, y + 2, 24)
    isotope_logo(d, 490, y + 2, 18)
    return d


def setup_banks():
    return [((30, 40, 604, 330), ["Note Priority", "Env Retrigger", "Tune Snap", "VCF Mod Source"]),
            ((654, 40, 596, 330), ["OSC1 Shapes", "OSC2 Shapes", "LFO Shapes", "LFO Sync"]),
            ((30, 372, 604, 236), ["Assign Out", "VCF Mod Amount", "VCA Velocity", "Bend Range"]),
            ((654, 372, 596, 236), ["LFO One Shot", "Delay Sync", "Program", "MIDI Learn Block"])]


# ------------------------------------------------------------------------------------------------ main
def main():
    pil()
    params_path = os.path.join(ROOT, "build", "params.json")
    if not os.path.isfile(params_path):
        raise SystemExit("build/params.json is missing: run the SDK's tools/build.py . --target native first")
    info = json.load(open(params_path))
    params = {p["name"]: p for p in info["params"]}
    index = {n: p["index"] for n, p in params.items()}
    names = [k[0] for k in KNOBS] + [t[0] for t in TOGGLES] + [s[0] for s in STEPPERS]
    for rows in ROW_PAGES.values():
        for _, cells in rows:
            names += [c[1] for c in cells]
    for p in names:
        if p not in index:
            raise SystemExit("make_skin.py: no parameter %r" % p)

    os.makedirs(OUT, exist_ok=True)
    os.makedirs(PREVIEW, exist_ok=True)
    for d_ in (OUT, PREVIEW):
        for f in os.listdir(d_):
            if f.endswith((".png", ".json")):
                os.remove(os.path.join(d_, f))

    defs, tabs, qmaps, previews = {}, [], [], []
    defs["knob overlay"] = knob_overlay("Unipolar")
    defs["knob overlay bipolar"] = knob_overlay("Bipolar")
    pages = [("PANEL", 0, 0, draw_panel, panel_banks())]
    for sub, name in enumerate(ROW_PAGES):
        pages.append((name, 1, sub, (lambda nm: lambda c, i: draw_rows(c, i, nm))(name), row_banks(name)))
    pages += [("PATCH 1-4", 2, 0, lambda c, i: draw_patch(c, i, 0), patch_banks(0)),
              ("PATCH 5-8", 2, 1, lambda c, i: draw_patch(c, i, 4), patch_banks(4)),
              ("SETUP", 3, 0, draw_setup, setup_banks()),
              ("EFFECTS", 4, 0, draw_fx, fx_banks())]
    for (name, fn, sub, draw, banks) in pages:
        img = Image.new("RGBA", (W * SS, H * SS), RED + (255,))
        ctx = Ctx(index, params, defs)
        start = len(PREV_COND)
        draw(ctx, img)
        slug = name.lower().replace(" · ", "_").replace(" ", "").replace("-", "_")
        bg_name = "page_%s.png" % slug
        img.resize((W, H), Image.LANCZOS).convert("RGB").save(os.path.join(OUT, bg_name), optimize=True)
        root = obj(("version", 2), ("actions", []),
                   ("backgroundData", obj(("version", 1), ("focussed", obj(("version", 1), ("colour", argb(RED)), ("image", ""))),
                                          ("unfocussed", obj(("version", 1), ("colour", argb(RED)), ("image", ""))))),
                   ("ignoreMousePresses", False), ("disableCoarseDataWheel", False),
                   ("componentsData", [image("panel", bg_name, (0, 0, W, H))] + ctx.children))
        tabs.append(obj(("version", 1), ("tabName", name), ("fnKeyIndex", fn), ("fnKeySubIndex", sub),
                        ("componentDefinition", root),
                        ("qlinkBoundsData", ["%d %d %d %d" % tuple(round(v) for v in r) for r, _ in banks])))
        ql = {}
        for b, (_, names_) in enumerate(banks):
            for c, n in enumerate(names_):
                ql[13 + c - 4 * b] = index[n] if n else -1
        qmaps.append(obj(("Tab", fn + 1), ("SubTab", sub + 1), ("Bank Direction", "RowTopDown"),
                         ("Q-Links", O([("Q-Link %d" % q, ql.get(q, -1)) for q in range(1, 17)]))))
        previews.append((bg_name, ctx.prev, PREV_COND[start:]))

    tui = obj(("pageData", obj(
        ("version", 1),
        ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                     ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs.items()]))),
        ("replacementStrings", []),
        ("info", obj(("version", 1), ("type", "CompleteDescription"))),
        ("tabs", tabs))))
    open(os.path.join(OUT, "TUI.json"), "w").write(dumps(tui) + "\n")
    program_qlinks = ["VCF Freq", "VCF Reso", "Env Depth", "Mod Depth", "OSC1 Shape", "OSC2 Shape", "OSC Mix", "OSC1 Width",
                      "LFO Rate", "LFO Shape", "Delay Time", "Delay Mix", "Drive", "Env1 Attack", "Env1 Release", "Volume"]
    qfile = obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
                ("Screen Mode Q-Links", obj(("version", 4), ("map", qmaps))),
                ("Program Mode Q-Links", O([("Q-Link %d" % (i + 1), index[n]) for i, n in enumerate(program_qlinks)])))
    open(os.path.join(OUT, "Q-Links.json"), "w").write(dumps(qfile) + "\n")
    make_previews(previews, params)
    n_png = len([f for f in os.listdir(OUT) if f.endswith(".png")])
    big = max(Image.open(os.path.join(OUT, f)).size[1] for f in os.listdir(OUT) if f.endswith(".png"))
    print("skins/: %d pages, %d components, %d images (tallest %d px); previews in preview/" % (len(tabs), len(defs), n_png, big))


def cond_true(cond, params_by_index):
    _, k, n, p = cond.split("/")
    v = params_by_index[int(p.split()[1])]["default"]
    return int(round(v * (int(n) - 1))) == int(k)


def make_previews(previews, params):
    by_index = {p["index"]: p for p in params.values()}
    for n, (bg_name, items, conds) in enumerate(previews):
        img = Image.open(os.path.join(OUT, bg_name)).convert("RGBA")
        d = ImageDraw.Draw(img)
        for it in items:
            kind, p, rect = it[0], it[1], it[2]
            x, y, w, h = [int(round(v)) for v in rect]
            v = params[p]["default"] if p in params else 0
            if kind == "knob":
                s = Image.open(os.path.join(OUT, it[3]))
                f = int(round(v * (it[4] - 1)))
                img.alpha_composite(s.crop((0, f * w, w, f * w + w)), (x, y))
            elif kind == "button":
                on, off, k, nn = it[3], it[4], it[5], it[6]
                lit = (v > 0.5) if nn == 1 else int(round(v * (nn - 1))) == k
                img.alpha_composite(Image.open(os.path.join(OUT, on if lit else off)), (x, y))
            elif kind == "value":
                size, colour, just = it[3], it[4], it[5]
                col = tuple(int(colour[i:i + 2], 16) for i in (2, 4, 6))
                f = ImageFont.truetype(font_path("bold"), int(size * 0.95))
                t = params[p]["display"]
                if just.startswith("left"):
                    d.text((x + 2, y + h / 2), t, font=f, fill=col, anchor="lm")
                else:
                    d.text((x + w / 2, y + h / 2), t, font=f, fill=col, anchor="mm")
        for (file, rect, cond) in conds:
            if cond_true(cond, by_index):
                x, y = int(round(rect[0])), int(round(rect[1]))
                img.alpha_composite(Image.open(os.path.join(OUT, file)), (x, y))
        img.convert("RGB").save(os.path.join(PREVIEW, "%02d_%s" % (n + 1, bg_name[5:])))


if __name__ == "__main__":
    main()
