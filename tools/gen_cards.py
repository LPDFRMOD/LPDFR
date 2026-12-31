#!/usr/bin/env python3
"""Draws what's in cards/: the Leonida driver license and ID card, the plates and the characters stamped on them.

    py -X utf8 tools/gen_cards.py [name ...]        (Windows, needs Edge and Pillow)

src/cards.cpp puts them on the screen with the person's or the car's own details on top. Everything is drawn here, from
what the game calls each plate and the colour of its characters: nothing is taken from the game's files.
"""
import base64
import io
import os
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "cards")
EDGE = r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"

# ---- Pictures for the middle of a plate: about 200 wide and 280 high round 0,0 ----
def orange_(x, y, r):
    return (f'<circle cx="{x}" cy="{y}" r="{r}" fill="#f28a1c"/><circle cx="{x - r * .12}" cy="{y - r * .14}" r="{r * .8}" fill="#f9a13a"/>'
            f'<ellipse cx="{x - r * .34}" cy="{y - r * .42}" rx="{r * .24}" ry="{r * .15}" fill="#fff" opacity=".55" transform="rotate(-35 {x - r * .34} {y - r * .42})"/>')


def leaf(x, y, l, turn, fill="#2f8a3e"):
    return (f'<g transform="translate({x} {y}) rotate({turn})"><path d="M0,0 C{l * .25},{-l * .38} {l * .75},{-l * .34} {l},0 C{l * .75},{l * .26} {l * .25},{l * .3} 0,0Z" fill="{fill}"/>'
            f'<path d="M0,0 L{l * .9},0" stroke="#fff" stroke-opacity=".45" stroke-width="3"/></g>')


ORANGES = (leaf(0, -34, 92, -152) + leaf(2, -38, 96, -32, "#3a9c49") + leaf(4, -40, 70, -88, "#247433") + orange_(-36, 36, 62) + orange_(44, 58, 54)
           + "".join(f'<ellipse cx="0" cy="-19" rx="11" ry="19" fill="#fff" stroke="#e8dcc0" stroke-width="2" transform="translate(6 -28) rotate({a})"/>' for a in range(0, 360, 72))
           + '<circle cx="6" cy="-28" r="8" fill="#f5c63a"/>')
FISH = ('<path d="M-104,0 L-160,-50 C-146,-16 -146,16 -160,50Z" fill="#4c6a2c"/><path d="M-52,-42 L-34,-84 L2,-70 L10,-86 L50,-46Z" fill="#5d7d36"/><path d="M-30,42 L-52,76 L0,50Z" fill="#5d7d36"/>'
        '<path d="M-118,0 C-80,-54 20,-64 96,-22 L126,-20 L104,2 L124,22 C90,40 60,46 20,48 C-40,50 -84,36 -118,0Z" fill="#6f9340"/>'
        '<path d="M-118,0 C-60,22 40,20 104,2 L124,22 C90,40 60,46 20,48 C-40,50 -84,36 -118,0Z" fill="#e9e7b8"/>'
        '<path d="M-100,-2 C-50,-14 10,-10 60,-6" stroke="#3c5522" stroke-width="13" fill="none" stroke-dasharray="26 9"/><path d="M62,-34 C50,-10 52,14 64,36" stroke="#3c5522" stroke-width="5" fill="none"/>'
        '<path d="M34,2 C14,12 10,28 18,36 C34,30 42,18 34,2Z" fill="#54732f"/><circle cx="84" cy="-18" r="8" fill="#f3d24a"/><circle cx="85" cy="-18" r="4.4" fill="#161a10"/>')
SPLASH = ('<path d="M-104,104 C-70,82 -52,118 -22,98 C6,80 30,120 58,98 C78,84 92,100 106,104 L106,140 L-104,140Z" fill="#3f9cc4"/><path d="M-104,120 C-60,104 -30,134 6,116 C40,100 70,130 106,118 L106,142 L-104,142Z" fill="#2b7ea8"/>'
          '<g fill="#8fd0e8"><circle cx="-74" cy="68" r="8"/><circle cx="-90" cy="44" r="5"/><circle cx="52" cy="70" r="7"/><circle cx="76" cy="50" r="5"/><circle cx="28" cy="84" r="4"/></g>')
BASS = f'<g transform="translate(4 -28) rotate(-56) scale(.93)">{FISH}</g>' + SPLASH


def flamingo(pink="#f0628c", deep="#d43f70"):
    return (f'<g fill="none" stroke-linecap="round" stroke-linejoin="round"><path d="M14,48 L14,140 M14,140 L-6,140" stroke="{deep}" stroke-width="7"/><path d="M34,44 L58,84 L20,92" stroke="{deep}" stroke-width="7"/>'
            f'<path d="M-24,2 C-78,-22 -12,-62 -34,-104 C-42,-126 -72,-122 -74,-102" stroke="{pink}" stroke-width="19"/></g>'
            f'<path d="M-40,8 C-20,-34 50,-40 104,-8 C92,8 84,20 60,40 C30,62 -30,52 -40,8Z" fill="{pink}"/><path d="M-8,4 C20,-18 60,-16 104,-8 C80,14 40,34 6,26Z" fill="{deep}"/>'
            '<path d="M-84,-104 C-92,-92 -96,-80 -92,-66 C-82,-72 -72,-86 -66,-94Z" fill="#fbe3d0"/><path d="M-95,-80 C-97,-74 -95,-66 -92,-62 C-86,-66 -82,-72 -79,-77Z" fill="#222"/><circle cx="-68" cy="-107" r="3.6" fill="#222"/>')


def dolphin(top="#2f6f9f", belly="#d8ebf4"):
    return (f'<g transform="rotate(-8) scale(.84)"><path d="M-12,-66 C-14,-92 -30,-112 -46,-118 C-22,-122 18,-104 34,-72Z" fill="{top}"/><path d="M-118,92 C-104,-26 4,-104 88,-52 C104,-46 130,-42 132,-30 C122,-18 104,-18 86,-16 C30,-34 -44,12 -74,92 L-52,128 L-92,110 L-138,126Z" fill="{top}"/>'
            f'<path d="M110,-24 C100,-18 94,-17 86,-16 C30,-34 -34,2 -66,72 C-52,14 10,-52 74,-38 C90,-34 100,-28 110,-24Z" fill="{belly}"/><path d="M34,-34 C36,-8 22,18 4,28 C4,6 6,-14 14,-28Z" fill="{top}"/><circle cx="80" cy="-42" r="4.6" fill="#0d1a24"/></g>')


WAVE = '<path d="M-100,104 C-74,84 -52,86 -34,102 C-14,84 10,86 28,102 C48,84 74,86 100,104 L100,128 C74,110 48,110 28,126 C10,110 -14,110 -34,126 C-52,110 -74,110 -100,128Z" fill="{}"/>'


def shield(fill, rim, inside):
    return (f'<path d="M-88,-116 C-50,-104 -24,-112 0,-128 C24,-112 50,-104 88,-116 C100,-20 78,72 0,128 C-78,72 -100,-20 -88,-116Z" fill="{fill}" stroke="{rim}" stroke-width="9"/>' + inside)


def book(paper="#fff", line="#8a1f2b"):
    return (f'<path d="M-60,-30 C-36,-44 -16,-42 0,-30 C16,-42 36,-44 60,-30 L60,34 C36,22 16,24 0,36 C-16,24 -36,22 -60,34Z" fill="{paper}"/><path d="M0,-30 L0,36" stroke="{line}" stroke-width="5"/>'
            f'<path d="M-48,-14 C-32,-22 -20,-20 -10,-14 M-48,4 C-32,-4 -20,-2 -10,4 M48,-14 C32,-22 20,-20 10,-14 M48,4 C32,-4 20,-2 10,4" stroke="{line}" stroke-width="4" fill="none"/>')


def sunrays(c, r0=44, r1=78, n=16):
    return "".join(f'<path d="M-6,{-r0} L0,{-r1} L6,{-r0}Z" fill="{c}" transform="rotate({k * 360 / n})"/>' for k in range(n)) + f'<circle r="{r0 - 6}" fill="{c}"/>'


def letters(s, size, fill, y=0, font="Georgia", weight=700, extra=""):
    return f'<text x="0" y="{y}" text-anchor="middle" font-family="{font}" font-weight="{weight}" font-size="{size}" fill="{fill}" {extra}>{s}</text>'


HELMET = ('<path d="M-62,86 L62,86 L78,122 L-78,122Z" fill="#b57f2e"/><circle r="84" cy="4" fill="#d49b3d"/><circle r="84" cy="4" fill="none" stroke="#8d5f1d" stroke-width="7"/><circle r="50" cy="6" fill="#8d5f1d"/><circle r="40" cy="6" fill="#9fdcec"/>'
          '<path d="M-26,-14 C-14,-28 4,-30 14,-24" stroke="#fff" stroke-width="8" fill="none" stroke-linecap="round"/><path d="M-13,-30 L-13,42 M13,-30 L13,42" stroke="#8d5f1d" stroke-width="6"/><rect x="-18" y="-104" width="36" height="28" rx="6" fill="#b57f2e"/>'
          + "".join(f'<circle cx="{x}" cy="{y}" r="6" fill="#f0cd84"/>' for x, y in ((-66, 4), (66, 4), (-46, -46), (46, -46), (-46, 54), (46, 54))) + '<g fill="none" stroke="#cfeef6" stroke-width="5"><circle cx="82" cy="-86" r="13"/><circle cx="60" cy="-118" r="8"/><circle cx="96" cy="-122" r="6"/></g>')
DIVEFLAG = '<path d="M-92,-128 L-92,136" stroke="#6b7278" stroke-width="10" stroke-linecap="round"/><path d="M-86,-116 C-40,-134 20,-96 96,-116 L96,4 C20,24 -40,-14 -86,4Z" fill="#d8202b"/><path d="M-86,-116 L-52,-122 L96,-22 L96,4 L66,11 L-86,-86Z" fill="#fff"/>'
TARGET = "".join(f'<circle r="{r}" fill="{c}"/>' for r, c in ((98, "#1c1c1c"), (80, "#f4f1e6"), (64, "#1c1c1c"), (46, "#f4f1e6"), (29, "#c9252c"))) + '<g fill="#f4f1e6" stroke="#1c1c1c" stroke-width="3"><circle cx="-8" cy="5" r="6"/><circle cx="17" cy="-9" r="6"/><circle cx="6" cy="22" r="6"/></g>'
SNAKE = ('<g fill="none" stroke-linecap="round"><path id="s" d="M-86,118 C20,142 96,112 82,74 C66,34 -84,62 -78,12 C-72,-34 64,-8 58,-54 C54,-86 10,-84 -4,-74" stroke="#d98a4e" stroke-width="35"/><path d="M-86,118 C20,142 96,112 82,74 C66,34 -84,62 -78,12 C-72,-34 64,-8 58,-54 C54,-86 10,-84 -4,-74" stroke="#7a3315" stroke-width="35" stroke-dasharray="20 25" stroke-linecap="butt"/></g>'
         '<path d="M10,-98 C-16,-116 -60,-106 -76,-84 C-62,-62 -20,-48 8,-54Z" fill="#c97a40"/><circle cx="-34" cy="-90" r="6" fill="#ffe08a"/><circle cx="-34" cy="-90" r="2.8" fill="#111"/><path d="M-74,-84 L-98,-88 M-88,-86 L-102,-76" stroke="#e23a3a" stroke-width="4" stroke-linecap="round"/>')
GOLF = '<path d="M-100,96 C-60,60 60,60 100,96 L100,134 L-100,134Z" fill="#4fae57"/><ellipse cx="4" cy="92" rx="26" ry="8" fill="#1f5a2b"/><path d="M4,92 L4,-118" stroke="#7b828a" stroke-width="8" stroke-linecap="round"/><path d="M8,-116 C40,-126 58,-92 98,-100 L98,-38 C58,-30 40,-64 8,-54Z" fill="#e0382f"/><circle cx="-54" cy="86" r="17" fill="#fff" stroke="#b9c2bb" stroke-width="3"/><g fill="#c9d1ca"><circle cx="-60" cy="82" r="2.4"/><circle cx="-50" cy="80" r="2.4"/><circle cx="-54" cy="90" r="2.4"/><circle cx="-46" cy="88" r="2.4"/></g>'
JACKAL = ('<path d="M-88,-126 L-34,-66 L34,-66 L88,-126 L80,-6 L44,62 L0,126 L-44,62 L-80,-6Z" fill="#e8b04a"/><path d="M-76,-98 L-44,-58 L-66,-26Z M76,-98 L44,-58 L66,-26Z" fill="#5b2c86"/><path d="M-80,-6 L-44,62 L0,126 L44,62 L80,-6 L36,18 L0,70 L-36,18Z" fill="#fff3d6"/>'
          '<path d="M-60,-20 L-16,2 L-24,16 L-52,2Z M60,-20 L16,2 L24,16 L52,2Z" fill="#1c1030"/><path d="M-20,92 L20,92 L0,122Z" fill="#1c1030"/><path d="M0,-60 L0,20" stroke="#b9822a" stroke-width="7"/>')
NARCOS = ('<path d="M-104,-46 C-60,-60 -30,-52 0,-44 C30,-52 60,-60 104,-46 L96,-34 C96,14 66,28 42,22 C16,16 10,-14 0,-22 C-10,-14 -16,16 -42,22 C-66,28 -96,14 -96,-34Z" fill="#161616"/><path d="M-82,-30 L-44,-36 L-70,8Z M22,-32 L56,-38 L30,8Z" fill="#ff8a3d" opacity=".85"/>'
          '<path d="M0,54 C24,38 58,46 72,70 C84,86 98,86 106,76 C100,112 48,116 0,84 C-48,116 -100,112 -106,76 C-98,86 -84,86 -72,70 C-58,46 -24,38 0,54Z" fill="#161616"/>')


def checks_(x, y, cols, rows, s, a="#111", b="#fff"):
    return f'<rect x="{x}" y="{y}" width="{cols * s}" height="{rows * s}" fill="{b}"/>' + "".join(f'<rect x="{x + c * s}" y="{y + r * s}" width="{s}" height="{s}" fill="{a}"/>' for r in range(rows) for c in range(cols) if (r + c) % 2 == 0)


def raceflag(m):
    return f'<g transform="scale({m} 1) rotate(24)"><path d="M0,138 L0,-124" stroke="#d9dee2" stroke-width="9" stroke-linecap="round"/><g transform="translate(4 -122) skewY(8)">{checks_(0, 0, 5, 4, 21)}</g></g>'


RACE = f'<g transform="scale(.84)">{raceflag(-1) + raceflag(1)}</g>'
FLUKE = '<path d="M-22,96 C-18,30 -16,-6 -30,-34 C-60,-74 -96,-72 -108,-104 C-66,-116 -22,-96 0,-62 C22,-96 66,-116 108,-104 C96,-72 60,-74 30,-34 C16,-6 18,30 22,96Z" fill="#0c2036"/><path d="M-6,80 C-6,20 -4,-20 0,-50 C4,-20 6,20 6,80Z" fill="#fff" opacity=".28"/>' + WAVE.format("#7fd0ee")
MANATEE = ('<g transform="rotate(-6) scale(.92)"><path d="M-116,14 C-112,-50 -30,-72 36,-50 C76,-46 106,-26 108,6 C110,32 86,42 64,36 C20,66 -60,66 -92,40 C-104,60 -124,66 -136,58 C-126,40 -124,28 -116,14Z" fill="#7d8c94"/><path d="M64,36 C20,66 -60,66 -92,40 C-50,46 10,40 48,20Z" fill="#a9b6bb"/>'
           '<path d="M22,30 C16,64 -2,84 -22,86 C-26,62 -16,42 -4,28Z" fill="#66757d"/><circle cx="66" cy="-14" r="5" fill="#1c2428"/><path d="M84,14 C92,20 100,18 106,12" stroke="#4d5a61" stroke-width="4" fill="none"/><g fill="#5b6970"><circle cx="90" cy="2" r="2.4"/><circle cx="98" cy="-2" r="2.4"/><circle cx="96" cy="8" r="2.4"/></g></g>'
           + WAVE.format("#2f8fb8"))
PANTHER = ('<path d="M-76,-74 C-92,-104 -78,-122 -56,-114 C-44,-110 -38,-98 -34,-88 C-12,-96 12,-96 34,-88 C38,-98 44,-110 56,-114 C78,-122 92,-104 76,-74 C96,-20 78,46 46,76 C30,96 -30,96 -46,76 C-78,46 -96,-20 -76,-74Z" fill="#c9a06a"/><path d="M-66,-88 C-70,-102 -58,-104 -48,-94Z M66,-88 C70,-102 58,-104 48,-94Z" fill="#6b4a2c"/>'
           '<path d="M-40,30 C-20,10 20,10 40,30 C46,60 24,82 0,82 C-24,82 -46,60 -40,30Z" fill="#f4e6cf"/><path d="M-62,-26 C-46,-42 -24,-34 -18,-16 C-34,-8 -52,-10 -62,-26Z M62,-26 C46,-42 24,-34 18,-16 C34,-8 52,-10 62,-26Z" fill="#f1d34b"/><ellipse cx="-38" cy="-24" rx="5" ry="11" fill="#111"/><ellipse cx="38" cy="-24" rx="5" ry="11" fill="#111"/>'
           '<path d="M-20,24 L20,24 L0,44Z" fill="#4a2b23"/><path d="M0,44 L0,56 M0,56 C-10,68 -22,66 -28,58 M0,56 C10,68 22,66 28,58" stroke="#4a2b23" stroke-width="5" fill="none" stroke-linecap="round"/><path d="M-14,-84 L-10,-52 M14,-84 L10,-52 M0,-88 L0,-50" stroke="#8c6638" stroke-width="6" stroke-linecap="round"/>')
BEE = ('<g transform="rotate(-18)"><ellipse cx="-40" cy="-52" rx="36" ry="58" fill="#fff" stroke="#9fb6c4" stroke-width="4" opacity=".92" transform="rotate(-28 -40 -52)"/><ellipse cx="34" cy="-56" rx="36" ry="60" fill="#fff" stroke="#9fb6c4" stroke-width="4" opacity=".92" transform="rotate(18 34 -56)"/><clipPath id="b"><ellipse cx="0" cy="30" rx="78" ry="48"/></clipPath>'
       '<ellipse cx="0" cy="30" rx="78" ry="48" fill="#f7b71d"/><g clip-path="url(#b)" fill="#22190f"><rect x="-44" y="-30" width="22" height="120"/><rect x="0" y="-30" width="22" height="120"/><rect x="42" y="-30" width="46" height="120"/></g><circle cx="72" cy="22" r="27" fill="#22190f"/><circle cx="80" cy="15" r="6" fill="#fff"/><path d="M84,0 C92,-20 104,-24 110,-20 M74,-4 C78,-26 88,-34 96,-34" stroke="#22190f" stroke-width="5" fill="none" stroke-linecap="round"/><path d="M-78,30 L-100,36 L-76,42Z" fill="#22190f"/></g>')
ROD = f'<path d="M-92,132 C-70,30 -30,-90 62,-128" stroke="#6d4424" stroke-width="10" fill="none" stroke-linecap="round"/><circle cx="-72" cy="70" r="17" fill="#2b3a44"/><circle cx="-72" cy="70" r="7" fill="#c7d2d8"/><path d="M62,-128 C70,-90 66,-60 58,-34" stroke="#59666e" stroke-width="3.5" fill="none"/><g transform="translate(38 44) rotate(-72) scale(.62)">{FISH}</g>'
HERON = ('<path d="M-96,136 C-60,120 60,120 100,136Z" fill="#7d8f3a"/><g fill="none" stroke="#f6f3e6" stroke-linecap="round"><path d="M10,58 L4,132 M26,56 L34,132" stroke="#d9b45a" stroke-width="6"/><path d="M-6,24 C-58,-10 28,-50 -16,-96" stroke-width="15"/></g><path d="M-22,22 C0,-14 52,-10 92,56 C60,72 4,76 -22,22Z" fill="#f6f3e6"/><path d="M14,22 C40,18 66,34 92,56 C66,58 34,52 14,22Z" fill="#cfd8cf"/>'
         '<path d="M-6,-108 C-24,-114 -36,-102 -32,-88 L-94,-74 L-26,-78 C-14,-80 -4,-92 -6,-108Z" fill="#f6f3e6"/><path d="M-32,-90 L-96,-74 L-28,-79Z" fill="#e8b23a"/><circle cx="-20" cy="-98" r="3.6" fill="#1c241c"/><path d="M-8,-106 L30,-112" stroke="#1c241c" stroke-width="5" stroke-linecap="round"/><path d="M-78,134 C-80,90 -74,60 -66,40 M-60,134 C-60,100 -52,80 -44,66 M78,134 C80,100 76,84 70,70" stroke="#a9bd4e" stroke-width="7" fill="none" stroke-linecap="round"/>')
GATOR = ('<path d="M-560,36 C-470,0 -400,-20 -300,-22 L-280,-46 L-262,-24 L-238,-50 L-218,-26 L-192,-54 L-170,-28 L-144,-54 L-122,-28 L-96,-52 L-74,-26 L-48,-48 L-26,-24 C40,-26 90,-34 130,-28 C150,-60 186,-58 194,-30 C290,-26 380,-18 452,-6 C470,-14 486,-6 484,6 C476,16 440,18 420,18 L160,24 L470,34 C450,52 300,58 180,50 C120,64 80,66 40,62 L58,92 L10,92 L-14,64 C-80,70 -140,68 -190,60 L-172,92 L-222,92 L-250,54 C-360,44 -460,34 -560,36Z" fill="{}"/>'
         '<circle cx="164" cy="-38" r="8" fill="#ffe08a"/><path d="{}" fill="#fff"/>')
TEETH = "".join(f"M{x},22 l10,16 l10,-16Z " for x in range(210, 440, 32))
TURTLE = ('<path d="M96,-14 C130,-40 168,-34 176,-8 C174,16 136,24 100,16Z" fill="#8fb86a"/><path d="M40,-46 C70,-104 116,-122 150,-116 C130,-86 104,-50 70,-26Z M30,46 C40,92 70,116 104,118 C100,88 88,60 66,36Z M-88,-34 C-118,-60 -140,-62 -154,-54 C-142,-34 -122,-18 -100,-12Z M-88,34 C-116,52 -130,64 -134,78 C-112,76 -92,62 -76,44Z" fill="#7aa457"/>'
          '<ellipse cx="4" cy="0" rx="108" ry="66" fill="#3f6b3a"/><ellipse cx="4" cy="0" rx="92" ry="52" fill="#6e9a4c"/><path d="M-46,0 L-20,-34 L28,-34 L54,0 L28,34 L-20,34Z M-46,0 L-88,0 M54,0 L96,0 M-20,-34 L-36,-50 M28,-34 L44,-50 M-20,34 L-36,50 M28,34 L44,50" fill="none" stroke="#3f6b3a" stroke-width="7"/><circle cx="150" cy="-12" r="5" fill="#111"/>')


def palm(x, y, h, c, lean=0, s=1.0):
    fr = "".join(f'<path d="M0,0 C{40 * s},{-30 * s} {84 * s},{-18 * s} {104 * s},{26 * s} C{74 * s},{4 * s} {40 * s},{0} 0,{10 * s}Z" transform="rotate({a})"/>' for a in (-10, 28, -50, -96, -140, -178, 150))
    return f'<g transform="translate({x} {y})" fill="{c}"><path d="M-9,0 C{lean * .3},{-h * .4} {lean * .7},{-h * .7} {lean - 4},{-h} L{lean + 6},{-h} C{lean * .8 + 10},{-h * .6} {lean * .4 + 14},{-h * .3} 13,0Z"/><g transform="translate({lean} {-h})">{fr}</g></g>'


# ---- The plates: 1200 x 600, the characters go from y 171 to 453 ----
def bg(top, bottom=None, mid=None):
    return ("grad", top, mid, bottom or top)


BLOCK, SERIF, WIDE, SCRIPT, TALL = "Bahnschrift", "Georgia", "Segoe UI", "Segoe Script", "Impact"
P = {}


def plate(name, back, ink, head, foot="", motif="", rim=None, scene="", headfont=BLOCK, headsize=92, footfont=BLOCK, footsize=54, headink=None, footink=None, space=10, heady=132, scale=.95, my=312):
    P[name] = dict(back=back, ink=ink, head=head, foot=foot, motif=motif, rim=rim, scene=scene, headfont=headfont, headsize=headsize, footfont=footfont, footsize=footsize,
                   headink=headink or ink, footink=footink or ink, space=space, heady=heady, scale=scale, my=my)


GREEN, RED, BLUE, BLACK, WHITE, YEL = "#0f6a3f", "#b3202a", "#1c4c94", "#1b1d20", "#fbfbf7", "#f3c93c"
hills = '<path d="M0,470 C200,410 420,440 600,470 C800,500 1000,430 1200,455 L1200,600 L0,600Z" fill="#cfe6b8"/><path d="M0,520 C260,470 520,520 760,505 C940,494 1080,500 1200,510 L1200,600 L0,600Z" fill="#b2d796"/>'
water = '<path d="M0,452 C150,430 250,470 400,452 C550,434 650,472 800,452 C950,432 1050,470 1200,450 L1200,600 L0,600Z" fill="{}"/><path d="M0,506 C150,486 250,526 400,506 C550,486 650,526 800,506 C950,486 1050,526 1200,504 L1200,600 L0,600Z" fill="{}"/>'
sunset = '<circle cx="600" cy="420" r="230" fill="#ffd79a" opacity=".8"/>' + "".join(f'<rect x="330" y="{y}" width="540" height="{h}" fill="#fbd3c3"/>' for y, h in ((440, 8), (470, 12), (505, 16), (545, 22)))
plate("LeonidaOranges", bg("#fdfefb", "#e3f1d6", "#fbf6e6"), GREEN, "LEONIDA", "DISCOVER LEONIDA", ORANGES, scene=hills)
plate("LeonidaBass", bg("#f6fbfb", "#bfe0ea", "#e9f5f3"), GREEN, "LEONIDA", "BASS CAPITAL", BASS, scene=water.format("#a5d3e2", "#8cc4d8"))
plate("LeonidaFlamingo", bg("#fff4ee", "#ffc9bd", "#ffe6d4"), GREEN, "LEONIDA", "DISCOVER LEONIDA", flamingo(), scene=sunset)
plate("LeonidaClassicWhite", bg("#f8f7f1"), RED, "LEONIDA", "AMERICANA", rim=RED)
plate("LeonidaClassicGreen", bg("#17724a", "#0f6040"), WHITE, "LEONIDA", "AMERICANA", rim=WHITE)
plate("LeonidaClassicRed", bg("#bf2f34", "#a62329"), WHITE, "LEONIDA", "AMERICANA", rim=WHITE)
gl = dict(headfont=SERIF, headsize=96, footfont=SERIF, footsize=50, space=2)
sea = '<path d="M0,480 C150,458 250,500 400,480 C550,460 650,500 800,480 C950,460 1050,500 1200,478 L1200,600 L0,600Z" fill="{}"/>'
plate("GlorianaDolphinWhite", bg("#fdfdfb", "#e2eef4"), BLACK, "Gloriana", "Gloriana Americana", dolphin(), scene=sea.format("#c2deea"), headink="#1f5f8e", footink="#1f5f8e", **gl)
plate("GlorianaStateMotto", bg("#fdf7ec", "#f8d3ab", "#fdeeda"), BLACK, "Gloriana", "Steadfast and True", scene='<path d="M0,500 C300,430 900,430 1200,500 L1200,600 L0,600Z" fill="#f2b988"/>', headink="#a8431f", footink="#7c2f14", **gl)
plate("GlorianaDolphinYellow", bg("#ffe88f", "#f9c84a"), GREEN, "Gloriana", "Gloriana Americana", dolphin("#1f7a5c", "#fff3c0"), scene=sea.format("#f3b530"), **gl)
plate("GlorianaClassicRed", bg("#b5292f", "#98202a"), WHITE, "Gloriana", "Americana", rim=WHITE, **gl)
plate("GlorianaClassicGreenRim", bg("#f8f8f2"), BLACK, "Gloriana", "Americana", rim=GREEN, headink=GREEN, footink=GREEN, **gl)
plate("GlorianaClassicWhite", bg("#fafaf5"), GREEN, "Gloriana", "Americana", rim="#c7ccc6", **gl)
bubbles = "".join(f'<circle cx="{x}" cy="{y}" r="{r}" fill="none" stroke="#7fc4dd" stroke-width="4" opacity=".55"/>' for x, y, r in ((70, 520, 20), (110, 470, 11), (150, 540, 14), (1090, 500, 22), (1130, 440, 12), (1050, 550, 13), (60, 420, 8), (1150, 540, 9)))
plate("BENDS", bg("#0f4d78", "#07283f"), WHITE, "BENDS", "LEONIDA", HELMET, scene=bubbles, headfont=TALL, headsize=104, space=26)
plate("DivingInstitute", bg("#f7fbfd", "#c3e4f0"), BLACK, "DIVING INSTITUTE", "LEONIDA", DIVEFLAG, scene=water.format("#abd8e8", "#93cbe0"), headsize=78, space=6, headink="#c1202b")
plate("GriffinShootingRange", bg("#efe7d2", "#dcceab"), BLACK, "GRIFFIN", "SHOOTING RANGE", TARGET, rim="#6b5a34", headfont=SERIF, space=18)
plate("CognitioSapientia", bg("#7d1f2d", "#5b1420"), WHITE, "COGNITIO SAPIENTIA", "LEONIDA", shield("#f3ead2", "#d8b356", f'<g transform="translate(0 -18)">{book()}</g>' + letters("1896", 40, "#7d1f2d", 78)), rim="#d8b356", headfont=SERIF, headsize=66, space=4, headink="#f0d58e", footink="#f0d58e", heady=122)
lsc = lambda a, b: shield(a, b, letters("L", 118, b, 14) + letters("STATE", 38, b, 66, "Bahnschrift"))
plate("LeonidaStateCollegeRed", bg("#ef8d86", "#e06a64"), BLACK, "LEONIDA STATE COLLEGE", "LEONIDA", lsc("#fff", "#a3161f"), headsize=62, space=4, headink="#fff", footink="#fff", heady=120)
plate("LeonidaStateCollegeWhite", bg("#fcfbf8", "#efe9e2"), BLACK, "LEONIDA STATE COLLEGE", "LEONIDA", lsc("#a3161f", "#fff"), rim="#a3161f", headsize=62, space=4, headink="#a3161f", footink="#a3161f", heady=120)
plate("NovakBurgess", bg("#f5f0e2", "#e4dabe"), BLACK, "NOVAK BURGESS", "LEONIDA", rim="#23395b", headfont=SERIF, headsize=74, footfont=SERIF, footsize=48, headink="#23395b", footink="#23395b", space=8, heady=124)
uvc = lambda a, b, c: shield(a, b, f'<g transform="translate(0 -30) scale(.86)">{sunrays(c)}</g>' + letters("UVC", 54, b, 86, "Bahnschrift"))
plate("UVCLaetumMunicipium", bg("#0f6b57", "#0a4a40"), YEL, "LAETUM MUNICIPIUM", "UNIVERSITY OF VICE CITY", uvc("#f6f0dc", "#0a4a40", "#f08a2c"), rim=YEL, headfont=SERIF, headsize=64, footsize=42, space=5, heady=122)
plate("UVCBlack", bg("#25272b", "#121316"), WHITE, "UVC", "UNIVERSITY OF VICE CITY", uvc("#fff", "#e0662b", "#1f8a70"), headfont=SERIF, footsize=42, headink="#f08a4c", footink="#f08a4c", space=22)
plate("UVCWhiteAndBlue", bg("#fdfdfd", "#d5e6f5"), BLACK, "UVC", "UNIVERSITY OF VICE CITY", uvc("#1c4c94", "#fff", "#f3c93c"), rim=BLUE, headfont=SERIF, footsize=42, headink=BLUE, footink=BLUE, space=22)
plate("AmbrosiaCopperheads", bg("#4a2415", "#2b130a"), WHITE, "COPPERHEADS", "AMBROSIA", SNAKE, rim="#d98a4e", headfont=TALL, headsize=88, headink="#f0a566", footink="#f0a566", space=10)
road = '<path d="M0,470 L1200,470 L1200,600 L0,600Z" fill="#2c3035"/>' + "".join(f'<rect x="{x}" y="160" width="86" height="0" fill="#f3c93c"/>' for x in ()) + '<path d="M0,154 H1200 M0,470 H1200" stroke="#f3c93c" stroke-width="7"/>'
plate("StayInYourLane", bg("#4a5057", "#363b41"), WHITE, "STAY IN YOUR LANE", "LEONIDA", scene=road, headsize=74, space=8, headink="#f3c93c", footink="#f3c93c", heady=122)
plate("ViceCityFlamingos", bg("#12a3a4", "#0b6f7d"), WHITE, "FLAMINGOS", "VICE CITY", '<circle r="98" fill="#fff" opacity=".94"/><g transform="translate(-5 0) scale(.63)">' + flamingo("#f2578a", "#c9316a") + '</g>', headfont=TALL, headsize=92, headink="#ffc2d6", footink="#ffc2d6", space=12, rim="#ffc2d6")
plate("DownInTheFairway", bg("#f6fbf1", "#c9e6b9"), GREEN, "DOWN IN THE FAIRWAY", "LEONIDA", GOLF, scene=hills, headsize=66, space=5, heady=122)
plate("CapriCityJackals", bg("#5b2c86", "#371553"), WHITE, "JACKALS", "CAPRI CITY", JACKAL, rim="#e8b04a", headfont=TALL, headsize=96, headink="#f2c566", footink="#f2c566", space=14)
plate("ViceCityNarcos", bg("#fff3e6", "#ffb27a", "#ffd9b5"), BLACK, "NARCOS", "VICE CITY", NARCOS, headfont=TALL, headsize=98, headink="#d1401f", footink="#8f2412", space=16)
plate("GellhornInternationalRaceway", bg("#9c1c22", "#5c0e13"), WHITE, "GELLHORN", "INTERNATIONAL RACEWAY", RACE, scene=checks_(0, 0, 48, 1, 25) + checks_(0, 575, 48, 1, 25), headfont=TALL, headsize=88, footsize=44, space=14, heady=134)
beach = '<rect y="300" width="1200" height="120" fill="#8fd6e6"/><path d="M0,402 C300,380 700,430 1200,396 L1200,600 L0,600Z" fill="#f6e2b4"/><circle cx="960" cy="250" r="86" fill="#ffd257"/><rect x="0" y="300" width="1200" height="60" fill="#6cc4d8" opacity=".6"/>' + palm(84, 600, 380, "#2f7d5a", 30) + palm(1130, 600, 330, "#2f7d5a", -36)
plate("ExploreOurBeaches", bg("#eaf8fc", "#d7f0f5"), BLACK, "EXPLORE OUR BEACHES", "LEONIDA", scene=f'<g opacity=".62">{beach}</g>', headsize=66, space=5, headink="#0d6f86", footink="#7a5a1c", heady=122)
plate("WeGotGators", bg("#1f6b3c", "#0f4526"), WHITE, "WE GOT GATORS", "", scene=f'<path d="M0,512 C200,500 400,520 600,510 C800,500 1000,520 1200,508 L1200,600 L0,600Z" fill="#0b3a3c"/><g transform="translate(610 506) scale(.72)">{GATOR.format("#8fc04f", TEETH)}</g>', headsize=80, space=8, headink="#d9ec8c")
plate("ViceCityOceanarium", bg("#1477a8", "#083a63"), WHITE, "OCEANARIUM", "VICE CITY", FLUKE, scene=bubbles, headsize=80, space=10, headink="#aee4f5", footink="#aee4f5")
plate("ProtectLeonidasWaters", bg("#f0fafb", "#9fd6de", "#d3eef0"), BLACK, "PROTECT OUR WATERS", "LEONIDA", MANATEE, scene=water.format("#8bccd8", "#70bccb"), headsize=68, space=5, headink="#0d5f74", footink="#0d4656", heady=122)
plate("ImKeepingItEndangered", bg("#2e5a3b", "#173322"), WHITE, "KEEPING IT ENDANGERED", "LEONIDA PANTHER", PANTHER, headsize=60, footsize=46, space=4, headink="#f0d79c", footink="#f0d79c", heady=118)
comb = "".join(f'<path d="M0,-34 L30,-17 L30,17 L0,34 L-30,17 L-30,-17Z" transform="translate({x} {y})" fill="none" stroke="#eab02a" stroke-width="5"/>' for r in range(6) for x, y in ((40 + (r % 2) * 31, 330 + r * 53 - 40), (102 + (r % 2) * 31, 330 + r * 53 - 40), (1100 - (r % 2) * 31, 330 + r * 53 - 40), (1162 - (r % 2) * 31, 330 + r * 53 - 40)))
plate("KeepLeonidaPollinated", bg("#fff0a8", "#fbd14b"), BLACK, "KEEP IT POLLINATED", "LEONIDA", BEE, scene=f'<g opacity=".55">{comb}</g>', headsize=70, space=6, heady=122)
plate("ProtectMarineLife", bg("#1d86b4", "#0b4d7c"), WHITE, "PROTECT MARINE LIFE", "", scene=water.format("#1a78a6", "#0f5e8c") + f'<g transform="translate(600 522) scale(.52)">{TURTLE}</g>', headsize=70, space=6, headink="#c8f0f5", heady=122)
plate("GetYourRodOut", bg("#f5fbf6", "#b7dfe0", "#def1ea"), GREEN, "GET YOUR ROD OUT", "LEONIDA", ROD, scene=water.format("#a3d5da", "#8ac7cf"), headsize=72, space=6, heady=122)
swamp = '<g fill="#0b2b1f" opacity=".75">' + "".join(f'<path d="M{x},600 C{x + 6},420 {x + 4},300 {x + 14},170 L{x + 34},170 C{x + 44},300 {x + 44},420 {x + 60},600Z"/><ellipse cx="{x + 26}" cy="165" rx="96" ry="42"/>' for x in (30, 1090)) + '<path d="M0,520 C300,500 900,540 1200,516 L1200,600 L0,600Z"/></g>'
plate("DiscoverLeonidasSwamps", bg("#38684a", "#1a3d2c"), YEL, "DISCOVER OUR SWAMPS", "LEONIDA", HERON, scene=swamp, headsize=64, space=5, heady=120)
for n, word in (("CityYellow", "CITY"), ("CountyYellow", "COUNTY"), ("StateYellow", "STATE")):
    plate(n, bg("#f9d34a", "#f0bf2b"), BLACK, "LEONIDA", word, rim=BLACK, footsize=64, space=16)


def svg_plate(p):
    kind, top, mid, bottom = p["back"]
    stops = f'<stop offset="0" stop-color="{top}"/>' + (f'<stop offset=".55" stop-color="{mid}"/>' if mid else "") + f'<stop offset="1" stop-color="{bottom}"/>'
    t = lambda s, y, size, font, ink, w: (f'<text x="600" y="{y}" text-anchor="middle" font-family="{font}" font-weight="{400 if font == TALL else 700}" font-size="{size}" letter-spacing="{w}" fill="{ink}">{s}</text>') if s else ""
    rim = f'<rect x="24" y="24" width="1152" height="552" rx="30" fill="none" stroke="{p["rim"]}" stroke-width="9"/>' if p["rim"] else ""
    holes = "".join(f'<rect x="{x - 31}" y="{y - 13}" width="62" height="26" rx="13" fill="#8b9197"/><rect x="{x - 27}" y="{y - 9}" width="54" height="18" rx="9" fill="#23272b"/>' for x in (216, 984) for y in (54, 546))
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1200 600">'
            f'<defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1">{stops}</linearGradient><linearGradient id="sheen" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity=".22"/><stop offset=".4" stop-color="#fff" stop-opacity="0"/><stop offset="1" stop-color="#000" stop-opacity=".10"/></linearGradient><clipPath id="c"><rect width="1200" height="600" rx="42"/></clipPath></defs>'
            f'<g clip-path="url(#c)"><rect width="1200" height="600" fill="url(#g)"/>{p["scene"]}{rim}{t(p["head"], p["heady"], p["headsize"], p["headfont"], p["headink"], p["space"])}{t(p["foot"], 548, p["footsize"], p["footfont"], p["footink"], min(p["space"], 7))}'
            + (f'<g transform="translate(600 {p["my"]}) scale({p["scale"]})">{p["motif"]}</g>' if p["motif"] else "")
            + f'{holes}<rect width="1200" height="600" fill="url(#sheen)"/><rect x="4" y="4" width="1192" height="592" rx="38" fill="none" stroke="#000" stroke-opacity=".28" stroke-width="8"/><rect x="11" y="11" width="1178" height="578" rx="32" fill="none" stroke="#fff" stroke-opacity=".35" stroke-width="5"/></g></svg>')


# ---- The characters: 80 x 152 each, drawn as strokes like the dies that press them ----
GLYPHS = {
    "A": "M10,142 L40,10 L70,142 M20,98 L60,98", "B": "M12,10 V142 H46 C76,142 76,74 46,74 H12 M46,74 C70,74 70,10 44,10 H12", "C": "M68,44 C68,0 12,0 12,44 V108 C12,152 68,152 68,108",
    "D": "M12,10 V142 H38 C60,142 68,126 68,106 V46 C68,26 60,10 38,10Z", "E": "M68,10 H12 V142 H68 M12,74 H56", "F": "M68,10 H12 V142 M12,74 H56", "G": "M68,42 C66,0 12,0 12,44 V108 C12,152 68,152 68,108 V80 H44",
    "H": "M12,10 V142 M68,10 V142 M12,74 H68", "I": "M40,10 V142 M20,10 H60 M20,142 H60", "J": "M66,10 V108 C66,152 12,152 12,108", "K": "M12,10 V142 M68,10 L12,88 M32,62 L70,142", "L": "M14,10 V142 H68",
    "M": "M10,142 V10 L40,84 L70,10 V142", "N": "M12,142 V10 L68,142 V10", "O": "M12,44 C12,0 68,0 68,44 V108 C68,152 12,152 12,108Z", "P": "M12,142 V10 H42 C76,10 76,84 42,84 H12", "Q": "M12,44 C12,0 68,0 68,44 V108 C68,152 12,152 12,108Z M42,106 L70,144",
    "R": "M12,142 V10 H42 C74,10 74,78 42,78 H12 M40,78 L70,142", "S": "M67,42 C66,0 13,0 13,40 C13,80 68,70 68,110 C68,152 13,152 12,108", "T": "M10,10 H70 M40,10 V142", "U": "M12,10 V108 C12,152 68,152 68,108 V10", "V": "M10,10 L40,142 L70,10",
    "W": "M9,10 L22,142 L40,66 L58,142 L71,10", "X": "M11,10 L69,142 M69,10 L11,142", "Y": "M10,10 L40,78 L70,10 M40,78 V142", "Z": "M12,10 H68 L12,142 H68",
    "0": "M14,44 C14,0 66,0 66,44 V108 C66,152 14,152 14,108Z", "1": "M22,32 L42,10 V142 M22,142 H62", "2": "M13,42 C13,0 67,0 67,42 C67,74 16,104 12,142 H68", "3": "M13,34 C18,0 66,0 66,42 C66,74 46,74 34,74 C48,74 68,76 68,108 C68,152 14,152 12,112",
    "4": "M54,142 V10 L10,102 H70", "5": "M64,10 H18 L14,70 C34,54 68,60 68,102 C68,152 14,152 12,112", "6": "M64,32 C58,0 13,0 13,50 V106 C13,152 67,152 67,104 C67,60 13,60 13,104", "7": "M12,10 H68 L32,142",
    "8": "M40,74 C8,74 8,10 40,10 C72,10 72,74 40,74 C4,74 4,142 40,142 C76,142 76,74 40,74Z", "9": "M16,120 C22,152 67,152 67,102 V46 C67,0 13,0 13,48 C13,92 67,92 67,48", "-": "M20,76 H60"}
ORDER = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"
INKS = ["#1b1d20", "#0f6a3f", "#fbfbf7", "#b3202a", "#1c4c94", "#f3c93c"]


def svg_glyphs():
    out = []
    for r, ink in enumerate(INKS):
        for i, ch in enumerate(ORDER):
            d = f'd="{GLYPHS[ch]}" fill="none" stroke-width="14.5" stroke-linecap="round" stroke-linejoin="round"'
            at = lambda dx, dy: f'transform="translate({i * 80 + 5.6 + dx} {r * 152 + 5 + dy}) scale(.86 .934)"'
            out.append(f'<path {d} stroke="#000" stroke-opacity=".30" {at(2.4, 2.8)}/><path {d} stroke="#fff" stroke-opacity=".55" {at(-1.8, -2)}/><path {d} stroke="{ink}" {at(0, 0)}/>')
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {80 * len(ORDER)} {152 * len(INKS)}">{"".join(out)}</svg>'


# ---- The license and the ID card: 1012 x 638; where the details go is in cards::license ----
def person(woman, card):
    """Nobody in particular: the same for everyone, so without a face, and in the grey such a card is engraved in."""
    skin, hair, top = "#a7b0b4", "#4b5459", "#6c777d"
    back = '<rect width="298" height="394" fill="url(#p)"/>' if card else ""
    longhair = '<path d="M149,58 C74,58 66,130 70,196 C72,248 60,284 78,306 C112,322 188,322 222,306 C238,284 226,248 228,196 C232,130 224,58 149,58Z"/>' if woman else ""
    fringe = '<path d="M86,176 C82,110 112,80 152,80 C196,80 216,112 212,176 C206,142 190,126 170,118 C146,136 108,138 86,176Z"/>' if woman else '<path d="M84,168 C74,98 108,66 150,66 C194,66 226,98 214,168 C210,148 206,134 196,124 C168,130 128,128 102,122 C92,134 88,150 84,168Z"/>'
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 298 394"><defs><linearGradient id="p" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#cfe0e6"/><stop offset="1" stop-color="#a9c3cd"/></linearGradient></defs>'
            f'{back}<g fill="{hair}">{longhair}</g><path d="M10,394 C14,322 66,306 112,292 L186,292 C232,306 284,322 288,394Z" fill="{top}"/><path d="M116,240 L116,296 C130,322 168,322 182,296 L182,240Z" fill="{skin}" style="filter:brightness(.86)"/>'
            f'<ellipse cx="149" cy="186" rx="63" ry="80" fill="{skin}"/><path d="M149,106 C196,106 212,150 212,186 C212,230 184,266 149,266 C178,250 190,220 190,186 C190,150 180,116 149,106Z" fill="#000" opacity=".08"/><g fill="{hair}">{fringe}</g></svg>')


def svg_card(only):
    waves = "".join(f'<path d="M-20,{y} C120,{y - 34} 260,{y + 34} 400,{y} S680,{y + 34} 820,{y} S1040,{y - 20} 1060,{y}" fill="none" stroke="{c}" stroke-width="1.6" opacity=".5"/>' for k, y in enumerate(range(112, 660, 9)) for c in (("#7fb9b4", "#e7a98f", "#8fb4cf")[k % 3],))
    rose = "".join(f'<ellipse rx="168" ry="58" fill="none" stroke="#e08d70" stroke-width="1.4" opacity=".42" transform="translate(560 352) rotate({a})"/>' for a in range(0, 180, 9))
    lab = lambda x, y, n, s, size=17: f'<text x="{x}" y="{y}" font-family="Arial" font-size="{size}" fill="#1c4f66"><tspan font-weight="400">{n}</tspan><tspan dx="4" font-weight="700">{s}</tspan></text>'
    title = "IDENTIFICATION CARD" if only else "DRIVER LICENSE"
    fields = [lab(344, 171, "4d", "ID" if only else "DL", 21), lab(344, 210, "1", ""), lab(344, 238, "2", ""), lab(344, 266, "8", ""), lab(344, 326, "3", "DOB"), lab(612, 326, "15", "SEX"), lab(344, 358, "4b", "EXP"), lab(612, 358, "16", "HGT"), lab(612, 390, "18", "EYES"), lab(344, 480, "4a", "ISS"), lab(344, 511, "5", "DD")]
    if not only:
        fields += [lab(344, 390, "12", "REST"), lab(846, 150, "9", "CLASS")]
    band = "#0d5b78" if not only else "#7a3b5e"
    band2 = "#0a4059" if not only else "#552642"
    sun = "".join(f'<rect x="720" y="{y}" width="210" height="{h}" fill="{band2}"/>' for y, h in ((66, 4), (76, 6), (88, 8)))
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1012 638"><defs><linearGradient id="a" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#e4f2ee"/><stop offset=".5" stop-color="#fbf3e6"/><stop offset="1" stop-color="#f9ddcf"/></linearGradient>'
            f'<linearGradient id="h" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="{band}"/><stop offset="1" stop-color="{band2}"/></linearGradient><linearGradient id="s" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffd36b"/><stop offset="1" stop-color="#f4724a"/></linearGradient><clipPath id="c"><rect width="1012" height="638" rx="38"/></clipPath><clipPath id="t"><rect width="1012" height="104"/></clipPath></defs>'
            f'<g clip-path="url(#c)"><rect width="1012" height="638" fill="url(#a)"/>{waves}{rose}<g opacity=".16" transform="translate(862 330) scale(1.15)">{flamingo("#e0567f", "#b83a64")}</g>'
            f'<rect width="1012" height="104" fill="url(#h)"/><g clip-path="url(#t)"><circle cx="825" cy="80" r="62" fill="url(#s)"/>{sun}{palm(742, 112, 74, "#062c3d" if not only else "#33142a", 10, .5)}{palm(916, 112, 62, "#062c3d" if not only else "#33142a", -10, .46)}</g><rect y="104" width="1012" height="5" fill="#f0a04b"/>'
            f'<text x="42" y="74" font-family="Georgia" font-weight="700" font-size="64" letter-spacing="6" fill="#fff">LEONIDA</text><text x="446" y="50" font-family="Arial" font-weight="700" font-size="{21 if only else 25}" fill="#ffe0ae">{title}</text><text x="446" y="78" font-family="Arial" font-weight="700" font-size="20" fill="#fff" fill-opacity=".85">USA</text>'
            f'{"".join(fields)}<rect x="37" y="123" width="304" height="400" fill="#fff"/><path d="M48,590 H332" stroke="#1c4f66" stroke-width="1.6" opacity=".55"/>'
            f'<text x="344" y="604" font-family="Arial" font-size="15" fill="#1c4f66">{"Not a license to operate a motor vehicle." if only else "Operating a motor vehicle is consent to any sobriety test required by law."}</text>'
            '<rect x="3" y="3" width="1006" height="632" rx="36" fill="none" stroke="#0a2f3f" stroke-opacity=".45" stroke-width="5"/></g></svg>')


DONOR = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 150 30"><path d="M15,27 C-4,14 2,2 9,3 C13,3 15,7 15,9 C15,7 17,3 21,3 C28,2 34,14 15,27Z" fill="#c9252c"/><text x="37" y="22.5" font-family="Arial" font-weight="700" font-size="21" fill="#c9252c">DONOR</text></svg>'


def shoot(items, tmp):
    """items: (svg, w, h). Rendered at twice the size, side by side, and cut apart."""
    pos, x, y, row, W = [], 0, 0, 0, 2400
    for _, w, h in items:
        if x + w > max(W, w):
            x, y, row = 0, y + row + 8, 0
        pos.append((x, y))
        x, row = x + w + 8, max(row, h)
    H, W = y + row, max(W, max(w for _, w, _ in items))
    page = "".join(f'<img style="position:absolute;left:{a}px;top:{b}px;width:{w}px;height:{h}px" src="data:image/svg+xml;base64,{base64.b64encode(s.encode()).decode()}">' for (s, w, h), (a, b) in zip(items, pos))
    html, png = os.path.join(tmp, "p.html"), os.path.join(tmp, "p.png")
    with open(html, "w", encoding="utf8") as f:
        f.write(f'<!doctype html><meta charset="utf8"><body style="margin:0">{page}</body>')
    subprocess.run([EDGE, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--default-background-color=00000000", "--force-device-scale-factor=2", f"--user-data-dir={tmp}\\profile",
                    f"--window-size={W},{H}", f"--screenshot={png}", "file:///" + html.replace("\\", "/")], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=90)
    im = Image.open(png).convert("RGBA")
    return [im.crop((a * 2, b * 2, (a + w) * 2, (b + h) * 2)).resize((w, h), Image.LANCZOS) for (_, w, h), (a, b) in zip(items, pos)]


def main():
    want = sys.argv[1:]
    todo = [(f"plates/{n}", svg_plate(p), 768, 384) for n, p in P.items()]
    todo += [("glyphs", svg_glyphs(), 80 * len(ORDER), 152 * len(INKS)), ("license", svg_card(False), 1012, 638), ("idcard", svg_card(True), 1012, 638), ("donor", DONOR, 300, 60)]
    for n, w in (("man", False), ("woman", True)):
        todo += [(n, person(w, True), 298, 394), (n + "_cut", person(w, False), 184, 244)]
    todo = [t for t in todo if not want or t[0].split("/")[-1] in want]
    os.makedirs(os.path.join(OUT, "plates"), exist_ok=True)
    total = 0
    for i in range(0, len(todo), 12):
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
            for (name, *_), im in zip(todo[i:i + 12], shoot([t[1:] for t in todo[i:i + 12]], tmp)):
                buf = io.BytesIO()
                if not name.startswith("plates/"):  # (their colours run smoothly: 256 aren't enough)
                    im = im.quantize(256, method=Image.Quantize.FASTOCTREE)
                im.save(buf, "PNG", optimize=True)
                with open(os.path.join(OUT, name + ".png"), "wb") as f:
                    f.write(buf.getvalue())
                total += len(buf.getvalue())
    print(f"{len(todo)} pictures, {total // 1024} KB")


main()
