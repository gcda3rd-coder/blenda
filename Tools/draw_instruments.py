# SPDX-License-Identifier: AGPL-3.0-or-later
# Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
#
# Draws the 25 instrument-category illustrations used by the browser and the instrument panel.
# All artwork is original and drawn from code, so it is part of Blenda's own source.
#   python3 Tools/draw_instruments.py Assets/instruments
# Writes one SVG and one 512 px PNG per category, plus contact_sheet.png.
import math
import os
import sys

import cairocffi as cairo

S = 256  # design grid; every drawing uses 0..256

# accent colours per family (on the dark UI)
FAM = {
    "keys": (0.98, 0.66, 0.25),
    "strings": (0.95, 0.45, 0.30),
    "mallets": (0.30, 0.85, 0.80),
    "pads": (0.62, 0.50, 0.98),
    "plucks": (0.40, 0.80, 0.98),
    "bass": (0.98, 0.33, 0.42),
    "leads": (0.45, 0.92, 0.45),
    "guitars": (0.98, 0.55, 0.20),
    "voices": (0.95, 0.75, 0.90),
    "brass": (0.98, 0.82, 0.30),
    "fx": (0.70, 0.98, 0.30),
    "drums": (0.98, 0.50, 0.65),
}
INK = (0.92, 0.93, 0.96)
DARK = (0.09, 0.10, 0.12)


def rgba(c, a=1.0):
    return (*c, a)


class Pen:
    def __init__(self, cr, accent):
        self.cr, self.ac = cr, accent

    # --- primitives ---
    def stroke(self, w=5.0, col=INK, a=1.0):
        self.cr.set_source_rgba(*rgba(col, a))
        self.cr.set_line_width(w)
        self.cr.set_line_cap(cairo.LINE_CAP_ROUND)
        self.cr.set_line_join(cairo.LINE_JOIN_ROUND)
        self.cr.stroke()

    def fill(self, col=None, a=1.0, keep=False):
        self.cr.set_source_rgba(*rgba(col if col else self.ac, a))
        (self.cr.fill_preserve if keep else self.cr.fill)()

    def grad_fill(self, x0, y0, x1, y1, c0, c1, keep=True):
        g = cairo.LinearGradient(x0, y0, x1, y1)
        g.add_color_stop_rgba(0, *rgba(c0[0], c0[1]))
        g.add_color_stop_rgba(1, *rgba(c1[0], c1[1]))
        self.cr.set_source(g)
        (self.cr.fill_preserve if keep else self.cr.fill)()

    def rrect(self, x, y, w, h, r):
        cr = self.cr
        cr.new_sub_path()
        cr.arc(x + w - r, y + r, r, -math.pi / 2, 0)
        cr.arc(x + w - r, y + h - r, r, 0, math.pi / 2)
        cr.arc(x + r, y + h - r, r, math.pi / 2, math.pi)
        cr.arc(x + r, y + r, r, math.pi, 1.5 * math.pi)
        cr.close_path()

    def circle(self, x, y, r):
        self.cr.new_sub_path()
        self.cr.arc(x, y, r, 0, 2 * math.pi)

    def line(self, *pts):
        self.cr.move_to(*pts[0])
        for p in pts[1:]:
            self.cr.line_to(*p)

    def wave(self, x0, x1, y, amp, cycles, fn=math.sin, phase=0.0, steps=200):
        for i in range(steps + 1):
            t = i / steps
            x = x0 + (x1 - x0) * t
            v = y - amp * fn(2 * math.pi * cycles * t + phase)
            (self.cr.move_to if i == 0 else self.cr.line_to)(x, v)

    def panel(self, x, y, w, h, r=10):
        """filled body: accent gradient with ink outline"""
        self.rrect(x, y, w, h, r)
        self.grad_fill(x, y, x, y + h, (self.ac, 0.95), (tuple(c * 0.55 for c in self.ac), 0.95))
        self.stroke(4)

    def keys(self, x, y, w, h, n=14, blacks=True):
        kw = w / n
        self.cr.rectangle(x, y, w, h)
        self.fill(INK)
        for i in range(1, n):
            self.line((x + i * kw, y), (x + i * kw, y + h))
            self.stroke(1.6, DARK, 0.8)
        if blacks:
            for i in range(n - 1):
                if i % 7 in (2, 6):
                    continue
                self.cr.rectangle(x + (i + 0.68) * kw, y, kw * 0.64, h * 0.6)
                self.fill(DARK)
        self.cr.rectangle(x, y, w, h)
        self.stroke(3)

    def knob(self, x, y, r, ang=-0.6):
        self.circle(x, y, r)
        self.fill(DARK, keep=True)
        self.stroke(3)
        self.line((x, y), (x + r * 0.8 * math.sin(ang), y - r * 0.8 * math.cos(ang)))
        self.stroke(3, self.ac)

    def sparkle(self, x, y, r, a=1.0):
        cr = self.cr
        cr.move_to(x, y - r)
        cr.curve_to(x + r * 0.15, y - r * 0.15, x + r * 0.15, y - r * 0.15, x + r, y)
        cr.curve_to(x + r * 0.15, y + r * 0.15, x + r * 0.15, y + r * 0.15, x, y + r)
        cr.curve_to(x - r * 0.15, y + r * 0.15, x - r * 0.15, y + r * 0.15, x - r, y)
        cr.curve_to(x - r * 0.15, y - r * 0.15, x - r * 0.15, y - r * 0.15, x, y - r)
        cr.close_path()
        self.fill(INK, a)

    def note(self, x, y, s=1.0, col=INK, a=1.0):
        self.cr.save()
        self.cr.translate(x, y)
        self.cr.scale(s, s)
        self.cr.save()
        self.cr.translate(0, 0)
        self.cr.scale(1.3, 1.0)
        self.circle(0, 0, 7)
        self.cr.restore()
        self.fill(col, a)
        self.cr.rectangle(7.5, -36, 3.5, 36)
        self.fill(col, a)
        self.cr.move_to(11, -36)
        self.cr.curve_to(22, -30, 24, -20, 18, -12)
        self.stroke(3.5, col, a)
        self.cr.restore()


# ------------------------------------------------------------------ drawings
def pianos(p):
    cr = p.cr
    # grand piano, seen from above at an angle: curved case, open lid, keyboard
    cr.move_to(52, 150)
    cr.line_to(52, 70)
    cr.curve_to(52, 40, 92, 36, 112, 52)
    cr.curve_to(130, 66, 150, 78, 186, 84)
    cr.curve_to(214, 90, 214, 150, 204, 150)
    cr.close_path()
    p.grad_fill(52, 40, 200, 150, (p.ac, 0.95), (tuple(c * 0.5 for c in p.ac), 0.95))
    p.stroke(4)
    # strings inside
    for i in range(6):
        y = 74 + i * 12
        p.line((64, y), (190 - max(0, (4 - i)) * 18, y + 8))
        p.stroke(1.5, DARK, 0.6)
    # lid prop
    p.line((112, 52), (150, 22))
    p.stroke(4)
    p.line((150, 22), (210, 70))
    p.stroke(4, INK, 0.5)
    p.keys(46, 152, 164, 34, 18)
    # legs
    for x in (60, 196):
        p.line((x, 186), (x, 222))
        p.stroke(7)
    p.line((128, 186), (128, 206))
    p.stroke(5)


def electric_pianos(p):
    # suitcase-style electric piano: lid, tolex body, keys, legs
    p.panel(34, 66, 188, 46, 12)
    p.circle(70, 89, 9); p.fill(DARK, keep=True); p.stroke(3)
    p.circle(186, 89, 9); p.fill(DARK, keep=True); p.stroke(3)
    p.rrect(98, 82, 60, 14, 6); p.fill(DARK)
    p.keys(38, 112, 180, 30, 20)
    p.cr.rectangle(34, 142, 188, 18); p.fill(DARK, keep=True); p.stroke(4)
    for x in (52, 204):
        p.line((x, 160), (x - 10, 222)); p.stroke(6)
        p.line((x, 160), (x + 10, 222)); p.stroke(6)
    # tine shimmer
    p.wave(80, 176, 46, 6, 3)
    p.stroke(3, p.ac)


def keyboards(p):
    # stage keyboard / organ: drawbars and knobs on top, keys
    p.panel(24, 76, 208, 98, 12)
    for i in range(9):
        x = 40 + i * 12
        h = [30, 22, 34, 14, 26, 10, 18, 8, 6][i]
        p.cr.rectangle(x, 84, 7, h); p.fill(INK if i % 3 else DARK)
    for i in range(3):
        p.knob(170 + i * 20, 98, 7, -1.0 + i * 0.9)
    p.keys(32, 126, 192, 40, 21)
    p.line((40, 174), (40, 214)); p.stroke(6)
    p.line((216, 174), (216, 214)); p.stroke(6)
    p.line((30, 214), (226, 214)); p.stroke(6)


def strings(p):
    cr = p.cr
    cr.save()
    cr.translate(128, 132)
    cr.rotate(-0.5)
    # violin body (two bouts, waist)
    cr.move_to(0, -70)
    cr.curve_to(30, -70, 38, -54, 34, -36)
    cr.curve_to(30, -24, 22, -18, 24, -4)
    cr.curve_to(26, 8, 46, 16, 44, 44)
    cr.curve_to(42, 72, 18, 80, 0, 80)
    cr.curve_to(-18, 80, -42, 72, -44, 44)
    cr.curve_to(-46, 16, -26, 8, -24, -4)
    cr.curve_to(-22, -18, -30, -24, -34, -36)
    cr.curve_to(-38, -54, -30, -70, 0, -70)
    cr.close_path()
    p.grad_fill(-40, -70, 40, 80, (p.ac, 1.0), (tuple(c * 0.45 for c in p.ac), 1.0))
    p.stroke(4)
    # f-holes
    for s in (-1, 1):
        cr.move_to(s * 14, -10)
        cr.curve_to(s * 20, 4, s * 8, 18, s * 15, 34)
        p.stroke(3, DARK)
    # fingerboard, neck, scroll
    cr.rectangle(-6, -112, 12, 90); p.fill(DARK, keep=True); p.stroke(3)
    p.circle(0, -120, 10); p.fill(p.ac, keep=True); p.stroke(3)
    # bridge, strings, tailpiece
    cr.rectangle(-14, 24, 28, 5); p.fill(INK)
    for i in range(4):
        x = -4.5 + i * 3
        p.line((x, -110), (x, 60)); p.stroke(1.2, INK, 0.9)
    cr.move_to(-8, 44); cr.line_to(8, 44); cr.line_to(5, 70); cr.line_to(-5, 70); cr.close_path(); p.fill(DARK)
    cr.restore()
    # bow
    p.line((40, 214), (222, 96)); p.stroke(5)
    p.line((50, 220), (226, 104)); p.stroke(2, INK, 0.6)


def pitched_percussion(p):
    # marimba / vibraphone: graduated bars, resonator tubes, two mallets
    for i in range(8):
        x = 30 + i * 25
        h = 96 - i * 8
        p.rrect(x, 70 + i * 4, 20, h, 4)
        p.grad_fill(x, 70, x, 70 + h, (p.ac, 1.0), (tuple(c * 0.5 for c in p.ac), 1.0))
        p.stroke(3)
        p.cr.rectangle(x + 5, 70 + i * 4 + h + 4, 10, 40 - i * 3)
        p.fill(INK, 0.35)
    p.line((24, 66), (232, 98)); p.stroke(3, INK, 0.7)
    # mallets
    for (x0, y0, x1, y1) in ((70, 30, 104, 92), (178, 26, 152, 96)):
        p.line((x0, y0), (x1, y1)); p.stroke(4)
        p.circle(x1, y1, 9); p.fill(INK, keep=True); p.stroke(2, DARK)


def bells(p):
    cr = p.cr
    for (cx, cy, sc, a) in ((150, 120, 1.0, 1.0), (82, 150, 0.62, 0.85)):
        cr.save()
        cr.translate(cx, cy)
        cr.scale(sc, sc)
        cr.move_to(-12, -72)
        cr.curve_to(-12, -84, 12, -84, 12, -72)
        p.stroke(5)
        cr.move_to(0, -72)
        cr.curve_to(-40, -72, -42, -30, -46, 10)
        cr.curve_to(-48, 30, -66, 38, -70, 48)
        cr.line_to(70, 48)
        cr.curve_to(66, 38, 48, 30, 46, 10)
        cr.curve_to(42, -30, 40, -72, 0, -72)
        cr.close_path()
        p.grad_fill(-60, -72, 60, 48, (p.ac, a), (tuple(c * 0.45 for c in p.ac), a))
        p.stroke(4)
        cr.move_to(-30, -20); cr.curve_to(-32, 0, -34, 14, -40, 30); p.stroke(4, INK, 0.5)
        p.circle(0, 60, 11); p.fill(INK, keep=True); p.stroke(3, DARK)
        cr.restore()
    for (x, y, r) in ((212, 52, 12), (226, 88, 7), (40, 80, 9)):
        p.sparkle(x, y, r)


def pads_slow(p):
    for i in range(5):
        p.wave(20, 236, 90 + i * 20, 22 - i * 2, 1.2, phase=i * 0.6)
        p.stroke(7 - i, p.ac if i % 2 == 0 else INK, 1.0 - i * 0.15)
    # long attack ramp
    p.line((36, 214), (150, 176), (220, 176))
    p.stroke(4, INK, 0.7)


def pads_bright(p):
    cr = p.cr
    g = cairo.RadialGradient(128, 128, 4, 128, 128, 100)
    g.add_color_stop_rgba(0, 1, 1, 1, 0.9)
    g.add_color_stop_rgba(0.35, *p.ac, 0.6)
    g.add_color_stop_rgba(1, *p.ac, 0.0)
    cr.set_source(g)
    p.circle(128, 128, 100); cr.fill()
    for i in range(12):
        a = i * math.pi / 6
        r0, r1 = 40, 70 + (i % 2) * 26
        p.line((128 + r0 * math.cos(a), 128 + r0 * math.sin(a)), (128 + r1 * math.cos(a), 128 + r1 * math.sin(a)))
        p.stroke(4, INK)
    p.sparkle(128, 128, 30)
    for (x, y, r) in ((50, 54, 12), (208, 60, 10), (206, 204, 14), (52, 196, 8)):
        p.sparkle(x, y, r)


def pads_warm(p):
    cr = p.cr
    g = cairo.RadialGradient(128, 112, 10, 128, 112, 110)
    g.add_color_stop_rgba(0, *p.ac, 1.0)
    g.add_color_stop_rgba(0.5, *tuple(c * 0.8 for c in p.ac), 0.55)
    g.add_color_stop_rgba(1, *p.ac, 0.0)
    cr.set_source(g)
    p.circle(128, 112, 110); cr.fill()
    p.circle(128, 112, 44); p.fill((1.0, 0.86, 0.6), keep=True); p.stroke(4)
    for i in range(3):
        p.wave(30, 226, 184 + i * 16, 8, 2.0, phase=i)
        p.stroke(5 - i, INK, 0.9 - i * 0.25)


def pads_moving(p):
    cr = p.cr
    for k in range(3):
        cr.save()
        cr.translate(128, 128)
        cr.rotate(k * 2 * math.pi / 3)
        for i in range(140):
            t = i / 139
            a = t * 3.2 * math.pi
            r = 10 + t * 92
            (cr.move_to if i == 0 else cr.line_to)(r * math.cos(a), r * math.sin(a))
        p.stroke(6 - k, p.ac if k == 0 else INK, 1.0 - k * 0.25)
        cr.restore()
    p.circle(128, 128, 10); p.fill(INK)
    # motion arrows
    for a in (0.3, 2.4, 4.5):
        x, y = 128 + 112 * math.cos(a), 128 + 112 * math.sin(a)
        p.circle(x, y, 6); p.fill(p.ac)


def plucks(p):
    cr = p.cr
    # a plucked string: struck point, decaying vibration, and a pick
    for i in range(3):
        cr.move_to(20, 92 + i * 36)
        steps = 160
        for s in range(steps + 1):
            t = s / steps
            x = 20 + 216 * t
            env = math.exp(-3.2 * t) * (1 - i * 0.3)
            cr.line_to(x, 92 + i * 36 - 22 * env * math.sin(2 * math.pi * 7 * t))
        p.stroke(4 - i, p.ac if i == 0 else INK, 1 - i * 0.25)
    # pick
    cr.save()
    cr.translate(78, 186)
    cr.rotate(-0.4)
    cr.move_to(0, -34)
    cr.curve_to(30, -34, 34, -8, 0, 32)
    cr.curve_to(-34, -8, -30, -34, 0, -34)
    cr.close_path()
    p.grad_fill(0, -34, 0, 32, (p.ac, 1), (tuple(c * 0.5 for c in p.ac), 1))
    p.stroke(4)
    cr.restore()
    p.sparkle(176, 186, 16)


def speaker(p, x, y, r):
    p.circle(x, y, r); p.fill(DARK, keep=True); p.stroke(4)
    p.circle(x, y, r * 0.74); p.grad_fill(x - r, y - r, x + r, y + r, (p.ac, 0.9), (tuple(c * 0.4 for c in p.ac), 0.9)); p.stroke(3)
    p.circle(x, y, r * 0.28); p.fill(DARK, keep=True); p.stroke(3)


def synth_bass_sub(p):
    p.rrect(56, 34, 144, 188, 14); p.fill(DARK, keep=True); p.stroke(4)
    speaker(p, 128, 134, 58)
    p.circle(128, 62, 9); p.fill(INK, 0.6)
    # deep sine under it
    for i, a in enumerate((1.0, 0.5)):
        p.cr.save()
        p.wave(16, 240, 232 - i * 0, 8, 0.75)
        p.cr.restore()
    p.stroke(4, p.ac)
    for r in (72, 84):
        p.cr.arc(128, 134, r, -0.5, 0.5); p.stroke(3, INK, 0.5)
        p.cr.new_path()
        p.cr.arc(128, 134, r, math.pi - 0.5, math.pi + 0.5); p.stroke(3, INK, 0.5)


def synth_bass_drone(p):
    # one long, slowly breathing tone with a sustain bar
    p.cr.rectangle(20, 112, 216, 32); p.grad_fill(20, 0, 236, 0, (p.ac, 0.15), (p.ac, 0.9), keep=False)
    for i in range(4):
        p.wave(20, 236, 128, 26 - i * 5, 2.2, phase=i * 0.9)
        p.stroke(4 - i * 0.6, INK if i else p.ac, 1 - i * 0.2)
    p.line((20, 190), (56, 166), (236, 166))
    p.stroke(4, INK, 0.7)
    p.note(206, 76, 1.2, p.ac)
    p.note(52, 70, 0.9, INK, 0.7)


def synth_bass(p):
    # filtered saw over a bass speaker
    speaker(p, 76, 150, 52)
    cr = p.cr
    x0, x1, y = 132, 236, 120
    n = 4
    for k in range(n):
        xa = x0 + (x1 - x0) * k / n
        xb = x0 + (x1 - x0) * (k + 1) / n
        cr.move_to(xa, y + 30)
        cr.curve_to(xa + 6, y - 34, xa + 12, y - 30, xb, y - 26)
        cr.line_to(xb, y + 30)
    p.stroke(5, p.ac)
    p.line((20, 52), (60, 52), (90, 78), (236, 78))
    p.stroke(3, INK, 0.6)
    p.cr.move_to(20, 34); p.cr.show_text("")


def monosynth(p, knobs_lit=False):
    p.panel(20, 70, 216, 120, 12)
    for r in range(2):
        for i in range(6):
            p.knob(44 + i * 34, 94 + r * 30, 10, -1.6 + (i + r * 2) * 0.55)
    p.keys(28, 152, 200, 30, 17)


def classic_leads(p):
    monosynth(p)
    # wood ends
    for x in (14, 230):
        p.rrect(x, 66, 12, 128, 4)
        p.fill((0.55, 0.32, 0.18), keep=True); p.stroke(3)
    # pitch and mod wheels
    p.wave(60, 196, 40, 10, 2.5)
    p.stroke(4, p.ac)


def hard_leads(p):
    cr = p.cr
    # jagged lightning saw
    pts = [(20, 170), (70, 60), (70, 150), (128, 40), (128, 140), (186, 30), (186, 128), (236, 70)]
    p.line(*pts)
    p.stroke(14, p.ac, 0.35)
    p.line(*pts)
    p.stroke(6, p.ac)
    cr.move_to(150, 150); cr.line_to(118, 204); cr.line_to(140, 204); cr.line_to(116, 244)
    cr.line_to(172, 180); cr.line_to(148, 180); cr.line_to(170, 150); cr.close_path()
    p.fill(INK, keep=True); p.stroke(3, DARK)


def soft_leads(p):
    cr = p.cr
    # a flute with a soft sine above it
    cr.save()
    cr.translate(128, 158)
    cr.rotate(-0.22)
    p.rrect(-108, -10, 216, 20, 10)
    p.grad_fill(0, -10, 0, 10, (INK, 1), ((0.6, 0.62, 0.68), 1)); p.stroke(3, DARK)
    p.circle(-84, 0, 4); p.fill(DARK)
    for i in range(6):
        p.circle(-30 + i * 20, 0, 5); p.fill(DARK)
    cr.restore()
    p.wave(24, 232, 80, 24, 1.5)
    p.stroke(9, p.ac, 0.3)
    p.wave(24, 232, 80, 24, 1.5)
    p.stroke(4, p.ac)


def oscillators(p):
    # oscilloscope screen with three waveforms
    p.rrect(24, 40, 208, 160, 16); p.fill(DARK, keep=True); p.stroke(5)
    p.rrect(36, 52, 184, 116, 8); p.fill((0.05, 0.12, 0.08), keep=True); p.stroke(2, p.ac, 0.5)
    for i in range(1, 6):
        p.line((36 + i * 184 / 6, 52), (36 + i * 184 / 6, 168)); p.stroke(1, p.ac, 0.15)
    for i in range(1, 4):
        p.line((36, 52 + i * 29), (220, 52 + i * 29)); p.stroke(1, p.ac, 0.15)
    p.wave(40, 216, 80, 16, 2)
    p.stroke(3, p.ac)
    cr = p.cr
    for k in range(3):  # square
        x = 40 + k * 58.7
        cr.move_to(x, 140) if k == 0 else None
        cr.line_to(x, 124); cr.line_to(x + 29.3, 124); cr.line_to(x + 29.3, 152); cr.line_to(x + 58.7, 152)
    p.stroke(3, INK, 0.9)
    for i in range(3):
        p.knob(70 + i * 58, 184, 9, -1 + i)


def guitar_body(p, cr):
    cr.move_to(0, -64)
    cr.curve_to(32, -64, 40, -46, 34, -28)
    cr.curve_to(30, -16, 30, -8, 44, 8)
    cr.curve_to(62, 30, 54, 82, 0, 82)
    cr.curve_to(-54, 82, -62, 30, -44, 8)
    cr.curve_to(-30, -8, -30, -16, -34, -28)
    cr.curve_to(-40, -46, -32, -64, 0, -64)
    cr.close_path()


def ac_guitars(p):
    cr = p.cr
    cr.save()
    cr.translate(132, 140)
    cr.rotate(0.62)
    guitar_body(p, cr)
    p.grad_fill(-50, -64, 50, 82, ((0.98, 0.78, 0.45), 1), (tuple(c * 0.6 for c in p.ac), 1))
    p.stroke(4)
    p.circle(0, 0, 17); p.fill(DARK, keep=True); p.stroke(3)
    p.circle(0, 0, 22); p.stroke(2, INK, 0.6)
    cr.rectangle(-16, 44, 32, 8); p.fill(DARK)
    cr.rectangle(-7, -150, 14, 92); p.fill(DARK, keep=True); p.stroke(3)
    p.rrect(-12, -184, 24, 36, 5); p.fill(p.ac, keep=True); p.stroke(3)
    for i in range(6):
        x = -5 + i * 2
        p.line((x, -150), (x, 48)); p.stroke(0.9, INK)
    cr.restore()


def el_guitars(p):
    cr = p.cr
    cr.save()
    cr.translate(120, 152)
    cr.rotate(0.62)
    cr.scale(0.92, 0.92)
    # offset double-cut body
    cr.move_to(-8, -58)
    cr.curve_to(10, -86, 34, -82, 30, -54)
    cr.curve_to(28, -36, 34, -22, 46, -2)
    cr.curve_to(62, 30, 50, 74, 4, 76)
    cr.curve_to(-46, 78, -60, 40, -46, 8)
    cr.curve_to(-38, -12, -40, -30, -48, -48)
    cr.curve_to(-56, -76, -24, -78, -8, -58)
    cr.close_path()
    p.grad_fill(-50, -80, 50, 78, (p.ac, 1), (tuple(c * 0.45 for c in p.ac), 1))
    p.stroke(4)
    # pickguard, pickups, bridge, knobs
    cr.move_to(-30, -30); cr.curve_to(-10, -40, 20, -30, 24, 10); cr.curve_to(20, 40, -20, 46, -34, 20); cr.close_path()
    p.fill(INK, 0.9)
    for y in (-18, 2, 22):
        p.rrect(-12, y - 4, 24, 8, 3); p.fill(DARK)
    cr.rectangle(-14, 40, 28, 6); p.fill(DARK)
    p.circle(30, 40, 5); p.fill(DARK); p.circle(22, 56, 5); p.fill(DARK)
    cr.rectangle(-6, -156, 12, 104); p.fill(DARK, keep=True); p.stroke(3)
    cr.move_to(-6, -156); cr.line_to(-6, -190); cr.line_to(12, -186); cr.line_to(8, -156); cr.close_path()
    p.fill(INK, keep=True); p.stroke(2, DARK)
    for i in range(6):
        x = -4.5 + i * 1.8
        p.line((x, -156), (x, 43)); p.stroke(0.8, INK)
    cr.restore()


def bass_guitars(p):
    cr = p.cr
    cr.save()
    cr.translate(112, 166)
    cr.rotate(0.62)
    cr.scale(0.84, 0.84)
    cr.move_to(-6, -50)
    cr.curve_to(14, -80, 40, -74, 32, -46)
    cr.curve_to(28, -30, 38, -16, 46, 4)
    cr.curve_to(58, 34, 46, 66, 2, 68)
    cr.curve_to(-44, 70, -56, 36, -44, 6)
    cr.curve_to(-36, -12, -36, -30, -42, -44)
    cr.curve_to(-50, -66, -22, -70, -6, -50)
    cr.close_path()
    p.grad_fill(-50, -80, 50, 70, (p.ac, 1), (tuple(c * 0.45 for c in p.ac), 1))
    p.stroke(4)
    p.rrect(-14, -14, 28, 10, 3); p.fill(DARK)
    p.rrect(-14, 12, 28, 10, 3); p.fill(DARK)
    cr.rectangle(-14, 38, 28, 6); p.fill(DARK)
    cr.rectangle(-7, -186, 14, 140); p.fill(DARK, keep=True); p.stroke(3)
    p.rrect(-11, -214, 22, 30, 5); p.fill(INK, keep=True); p.stroke(2, DARK)
    for k in range(4):
        p.circle(-16 if k < 2 else 16, -206 + (k % 2) * 14, 4); p.fill(INK)
    for i in range(4):
        x = -4 + i * 2.7
        p.line((x, -186), (x, 41)); p.stroke(1.3, INK)
    cr.restore()


def choirs(p):
    cr = p.cr
    # three singers, mouths open, with notes rising
    for (x, y, s, a) in ((70, 150, 0.85, 0.8), (186, 150, 0.85, 0.8), (128, 140, 1.0, 1.0)):
        cr.save()
        cr.translate(x, y)
        cr.scale(s, s)
        cr.move_to(-58, 90)
        cr.curve_to(-58, 40, -36, 26, 0, 26)
        cr.curve_to(36, 26, 58, 40, 58, 90)
        cr.close_path()
        p.grad_fill(0, 26, 0, 90, (p.ac, a), (tuple(c * 0.5 for c in p.ac), a))
        p.stroke(4)
        p.circle(0, -12, 30); p.fill(INK, keep=True); p.stroke(4, DARK)
        # closed, smiling eyes and an open singing mouth
        for ex in (-11, 11):
            cr.arc(ex, -18, 5, math.pi * 1.1, math.pi * 1.9); p.stroke(3, DARK)
        cr.save(); cr.translate(0, 2); cr.scale(1, 1.3); p.circle(0, 0, 7); cr.restore()
        p.fill(DARK)
        cr.restore()
    p.note(62, 66, 0.8, p.ac)
    p.note(170, 50, 1.0, INK)
    p.note(214, 84, 0.7, p.ac, 0.8)


def brass(p):
    cr = p.cr
    cr.save()
    cr.translate(0, 8)
    # trumpet: bell, lead pipe, valves, mouthpiece
    cr.move_to(150, 100)
    cr.curve_to(186, 96, 206, 76, 224, 58)
    cr.line_to(232, 166)
    cr.curve_to(210, 146, 186, 126, 150, 122)
    cr.close_path()
    p.grad_fill(150, 60, 232, 166, (p.ac, 1), (tuple(c * 0.55 for c in p.ac), 1))
    p.stroke(4)
    cr.rectangle(40, 100, 112, 12); p.fill(p.ac, keep=True); p.stroke(3)
    cr.rectangle(60, 126, 90, 10); p.fill(p.ac, keep=True); p.stroke(3)
    cr.move_to(60, 131); cr.curve_to(36, 131, 36, 106, 48, 106); p.stroke(10, INK)
    cr.move_to(60, 131); cr.curve_to(36, 131, 36, 106, 48, 106); p.stroke(6, p.ac)
    for i in range(3):
        x = 86 + i * 20
        cr.rectangle(x - 6, 84, 12, 62); p.fill(INK, keep=True); p.stroke(3, DARK)
        p.rrect(x - 8, 70, 16, 10, 3); p.fill(INK, keep=True); p.stroke(2, DARK)
    cr.rectangle(18, 102, 24, 8); p.fill(INK, keep=True); p.stroke(2, DARK)
    p.circle(18, 106, 7); p.fill(INK, keep=True); p.stroke(2, DARK)
    cr.restore()
    for r in (18, 30):
        cr.arc(236, 120, r, -0.6, 0.6); p.stroke(3, INK, 0.6)
        cr.new_path()


def fx(p):
    cr = p.cr
    # burst + magic wand
    for i in range(16):
        a = i * math.pi / 8
        r0, r1 = 30, (100 if i % 2 == 0 else 70)
        p.line((150 + r0 * math.cos(a), 100 + r0 * math.sin(a)), (150 + r1 * math.cos(a), 100 + r1 * math.sin(a)))
        p.stroke(5 if i % 2 == 0 else 3, p.ac if i % 2 == 0 else INK)
    p.circle(150, 100, 20); p.fill(INK)
    cr.save()
    cr.translate(150, 100)
    cr.rotate(math.radians(135))
    p.rrect(28, -6, 150, 12, 6); p.fill(DARK, keep=True); p.stroke(3)
    p.rrect(150, -7, 30, 14, 6); p.fill(INK)
    cr.restore()
    for (x, y, r) in ((40, 44, 12), (226, 206, 10), (210, 30, 7)):
        p.sparkle(x, y, r)


def percussion(p):
    cr = p.cr
    # snare drum with sticks
    cr.save()
    cr.translate(128, 150)
    cr.scale(1, 0.38)
    p.circle(0, 0, 86); p.fill(INK, keep=True); p.stroke(10)
    cr.restore()
    cr.rectangle(42, 150, 172, 58)
    p.grad_fill(42, 0, 214, 0, (tuple(c * 0.55 for c in p.ac), 1), (p.ac, 1), keep=False)
    cr.save(); cr.translate(128, 208); cr.scale(1, 0.38); cr.arc(0, 0, 86, 0, math.pi); cr.restore()
    cr.line_to(42, 150); cr.line_to(214, 150); cr.close_path()
    p.grad_fill(42, 0, 214, 0, (tuple(c * 0.55 for c in p.ac), 1), (p.ac, 1), keep=False)
    p.line((42, 150), (42, 208)); p.stroke(4)
    p.line((214, 150), (214, 208)); p.stroke(4)
    cr.save(); cr.translate(128, 208); cr.scale(1, 0.38); cr.arc(0, 0, 86, 0, math.pi); cr.restore(); p.stroke(4)
    for i in range(7):
        x = 52 + i * 25.5
        p.line((x, 160 + (abs(x - 128) / 86) ** 2 * -8 + 8), (x, 214 + (1 - (abs(x - 128) / 86) ** 2) * 18)); p.stroke(3, INK, 0.8)
    cr.save(); cr.translate(128, 150); cr.scale(1, 0.38); p.circle(0, 0, 86); cr.restore(); p.stroke(4)
    for (x0, y0, x1, y1) in ((40, 40, 118, 140), (216, 34, 144, 138)):
        p.line((x0, y0), (x1, y1)); p.stroke(8, (0.85, 0.7, 0.5))
        p.circle(x1, y1, 5); p.fill((0.85, 0.7, 0.5))
    for (x, y) in ((92, 104), (168, 100)):
        p.sparkle(x, y, 10, 0.8)


CATS = [
    ("pianos", "Pianos", "keys", pianos),
    ("electric_pianos", "Electric Pianos", "keys", electric_pianos),
    ("keyboards", "Keyboards", "keys", keyboards),
    ("strings", "Strings", "strings", strings),
    ("pitched_percussion", "Pitched Percussion", "mallets", pitched_percussion),
    ("bells", "Bells", "mallets", bells),
    ("pads_slow", "Pads Slow", "pads", pads_slow),
    ("pads_bright", "Pads Bright", "pads", pads_bright),
    ("pads_warm", "Pads Warm", "pads", pads_warm),
    ("pads_moving", "Pads Moving", "pads", pads_moving),
    ("plucks", "Plucks", "plucks", plucks),
    ("synth_bass_sub", "Synth-Bass Sub", "bass", synth_bass_sub),
    ("synth_bass_drone", "Synth-Bass Drone", "bass", synth_bass_drone),
    ("synth_bass", "Synth-Bass", "bass", synth_bass),
    ("classic_leads", "Classic Leads", "leads", classic_leads),
    ("hard_leads", "Hard Leads", "leads", hard_leads),
    ("soft_leads", "Soft Leads", "leads", soft_leads),
    ("oscillators", "Oscillators", "leads", oscillators),
    ("ac_guitars", "AC Guitars", "guitars", ac_guitars),
    ("el_guitars", "EL Guitars", "guitars", el_guitars),
    ("bass_guitars", "Bass Guitars", "guitars", bass_guitars),
    ("choirs", "Choirs", "voices", choirs),
    ("brass", "Brass", "brass", brass),
    ("fx", "FX", "fx", fx),
    ("percussion", "Percussion", "drums", percussion),
]


def draw_tile(cr, fam, fn, size, background=True):
    cr.save()
    cr.scale(size / S, size / S)
    if background:
        g = cairo.RadialGradient(128, 110, 10, 128, 128, 190)
        ac = FAM[fam]
        g.add_color_stop_rgba(0, *(c * 0.28 + 0.06 for c in ac), 1)
        g.add_color_stop_rgba(1, *DARK, 1)
        cr.set_source(g)
        Pen(cr, ac).rrect(0, 0, S, S, 22)
        cr.fill()
    fn(Pen(cr, FAM[fam]))
    cr.restore()


def main(out):
    os.makedirs(out, exist_ok=True)
    for key, label, fam, fn in CATS:
        svg = cairo.SVGSurface(os.path.join(out, key + ".svg"), S, S)
        draw_tile(cairo.Context(svg), fam, fn, S, background=False)   # transparent: the UI draws the tile
        svg.finish()
        png = cairo.ImageSurface(cairo.FORMAT_ARGB32, 512, 512)
        draw_tile(cairo.Context(png), fam, fn, 512)
        png.write_to_png(os.path.join(out, key + ".png"))
        ui = cairo.ImageSurface(cairo.FORMAT_ARGB32, 256, 256)   # transparent, for the plugin interface
        draw_tile(cairo.Context(ui), fam, fn, 256, background=False)
        os.makedirs(os.path.join(out, "ui"), exist_ok=True)
        ui.write_to_png(os.path.join(out, "ui", key + ".png"))
    # contact sheet
    cols, tile, pad, lab = 5, 220, 18, 30
    rows = (len(CATS) + cols - 1) // cols
    W, H = cols * (tile + pad) + pad, rows * (tile + pad + lab) + pad + 60
    sheet = cairo.ImageSurface(cairo.FORMAT_RGB24, W, H)
    cr = cairo.Context(sheet)
    cr.set_source_rgb(0.06, 0.065, 0.075)
    cr.paint()
    cr.select_font_face("DejaVu Sans", cairo.FONT_SLANT_NORMAL, cairo.FONT_WEIGHT_BOLD)
    cr.set_font_size(26)
    cr.set_source_rgb(*INK)
    cr.move_to(pad, 42)
    cr.show_text("Blenda instrument categories")
    cr.set_font_size(15)
    for i, (key, label, fam, fn) in enumerate(CATS):
        x = pad + (i % cols) * (tile + pad)
        y = 60 + pad + (i // cols) * (tile + pad + lab)
        cr.save()
        cr.translate(x, y)
        draw_tile(cr, fam, fn, tile)
        cr.restore()
        cr.set_source_rgb(*INK)
        ext = cr.text_extents(label)
        cr.move_to(x + (tile - ext[2]) / 2, y + tile + 21)
        cr.show_text(label)
    sheet.write_to_png(os.path.join(out, "contact_sheet.png"))
    print("wrote", len(CATS), "illustrations to", out)


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "Assets/instruments")
