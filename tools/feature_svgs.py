# Writes the README's pictures of LPDFR's newer features (docs/ui/*.svg), with the drawing helpers of ui_svgs.py and
# the game's own sizes and colours (src/hud.cpp, src/ui.cpp): the screen is 1600 x 900, positions are the game's 0..1.
#   python tools/feature_svgs.py docs/ui
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ui_svgs import (F2, backdrop, blink, circle, key_cap, light_bar, rect, save, shield, text, timeline,  # noqa: E402
                     vgrad, X, Y)

# ---------------------------------------------------------------------------------------------------------------------
# Shared pieces: the menu card (as ui.cpp draws it) and the status bar (as hud.cpp draws it).


def menu_card(x, y, w, title, rows, sel, crumbs="Main  \u203a  "):
    """rows: (label, value or None, kind) with kind 'row', 'section' or 'go'; sel: the highlighted row index."""
    rowH, headH, subH = 0.034, 0.062, 0.034
    h = headH + subH + rowH * len(rows) + 0.040
    b = [rect(x + 0.004, y + 0.008, w, h, 0x00000070, 0.012), rect(x, y, w, h, 0x0A1122F2, 0.012)]
    b.append(vgrad("mh%d" % int(x * 1000), x, y, w, headH, 0x1A3A78F6, 0x0A1834F6, 0.012))
    b.append(shield(x + 0.012, y + 0.011, 0.040, 0xE8C25AFF, 0x0B1A38FF))
    b.append(text("LPDFR", x + 0.042, y + 0.010, 0.030, 0xFFFFFFFF, 0, F2, "700"))
    b.append(text("LEONIDA POLICE \u00b7 FIRST RESPONSE", x + 0.042, y + 0.041, 0.0115, 0x9FB6E8FF, 0, F2))
    b.append(light_bar(x, y + headH - 0.004, w, 0.004))
    b.append(text(crumbs, x + 0.012, y + headH + 0.009, 0.0165, 0x7F8DA3FF, 0, F2))
    b.append(text(title, x + 0.012 + len(crumbs) * 0.0062, y + headH + 0.009, 0.0165, 0xFFFFFFFF, 0, F2, "700"))
    ry = y + headH + subH
    for i, (label, value, kind) in enumerate(rows):
        if kind == "section":
            b.append(text(label.upper(), x + 0.014, ry + 0.013, 0.0118, 0x6FA8FFFF, 0, F2, "700"))
            b.append(rect(x + 0.014 + len(label) * 0.0072, ry + 0.020, w - 0.03 - len(label) * 0.0072, 0.0012, 0x6FA8FF40))
        else:
            if i == sel:
                b.append(rect(x + 0.006, ry + 0.002, w - 0.012, rowH - 0.004, 0x2D63D8FF, 0.006))
            c = 0x4BE38AFF if kind == "go" else 0xFFFFFFFF
            b.append(text(label, x + 0.016, ry + 0.008, 0.0162, c if i != sel else 0xFFFFFFFF))
            if value:
                b.append(text("\u2039  " + value + "  \u203a", x + w - 0.014, ry + 0.008, 0.0155,
                              0xFFFFFFFF if i == sel else 0xC8D2E0FF, 2))
        ry += rowH
    return b, h


def status_bar(x, y, w, state, colr, title, where, unit="VCPD", sign="1-ROBERT-27", blue_bar=False, gid="sb"):
    h = 0.050
    b = [rect(x + 0.003, y + 0.005, w, h, 0x00000060), vgrad(gid, x, y, w, h, 0x163266EE, 0x081530EE),
         rect(x, y, w, 0.0015, 0xFFFFFF2E)]
    lw = 0.112
    b.append(rect(x, y, lw, h, 0x0A1630F0))
    b.append(shield(x + 0.009, y + 0.009, 0.031, 0xE8C25AFF, 0x0B1A38FF))
    b.append(text(unit, x + 0.031, y + 0.006, 0.021, 0xFFFFFFFF, 0, F2, "700"))
    b.append(text(sign, x + 0.031, y + 0.030, 0.0125, 0xA9C1E6FF, 0, F2))
    pw, px, py = len(state) * 0.0085 + 0.020, x + lw + 0.010, y + 0.012
    b.append(rect(px, py, pw, 0.026, colr, 0.006))
    b.append(text(state, px + pw / 2, py + 0.0045, 0.0155, 0x08101FFF, 1, F2, "700"))
    tx = px + pw + 0.012
    b.append(text(title, tx, y + 0.008, 0.0165, 0xFFFFFFFF))
    b.append(text(where, tx, y + 0.0295, 0.0122, 0xA9B6C8FF))
    kx = x + w - 0.062
    b.append(circle(kx, y + h * 0.5, 0.0075, 0xA9C1E6FF) + circle(kx, y + h * 0.5, 0.0058, 0x0D1B36FF))
    b.append(text("2:08:41", kx + 0.008, y + 0.017, 0.0145, 0xE8EEF8FF, 0, F2))
    if blue_bar:
        b.append(light_bar(x, y + h - 0.004, w, 0.004))
    else:
        b.append(rect(x, y + h - 0.002, w, 0.002, (colr & 0xFFFFFF00) | 0xCC))
    return b


def radio_card(x0, ry, frm, lines, accent=0x2FBF71FF):
    rw, size, lineH, headH = 0.29, 0.0158, 0.0215, 0.026
    bodyH = lineH * len(lines) + 0.026
    b = [rect(x0 + 0.003, ry + 0.005, rw, headH + bodyH, 0x00000070),
         rect(x0, ry, rw, headH, 0x0D1A14EE) + rect(x0, ry, rw, 0.0012, 0x9CF0B040)]
    ix = x0 + 0.009
    b.append(rect(ix, ry + 0.009, 0.009, 0.015, 0x9CF0B0FF) + rect(ix + 0.006, ry + 0.003, 0.0012, 0.007, 0x9CF0B0FF))
    b.append(text("CH 1  \u00b7  " + frm, ix + 0.016, ry + 0.0055, 0.0128, 0x9CF0B0FF, 0, F2))
    b.append(vgrad("rc%d" % int(ry * 1000), x0, ry + headH, rw, bodyH, 0x08130DE8, 0x050B08E8))
    b.append(rect(x0, ry + headH, 0.0028, bodyH, accent))
    ly = ry + headH + 0.006
    for l in lines:
        b.append(text(l, x0 + 0.012, ly, size, 0xC4F7D2FF, 0, F2))
        ly += lineH
    return b


def report(x, y, w, tag, title, lines, accent):
    # hud::report: a dark card, a header with a coloured tag and the title, the lines, a timer line.
    headH, lineH = 0.034, 0.0205
    bodyH = lineH * len(lines) + 0.020
    h = headH + bodyH
    b = [rect(x + 0.003, y + 0.006, w, h, 0x00000070, 0.008), rect(x, y, w, h, 0x0B1220F0, 0.008),
         vgrad("rp%d%d" % (int(x * 1000), int(y * 1000)), x, y, w, headH, 0x16294FF0, 0x0C1A36F0)]
    tw = len(tag) * 0.0072 + 0.014
    b.append(rect(x + 0.010, y + 0.0085, tw, 0.018, accent, 0.004))
    b.append(text(tag, x + 0.010 + tw / 2, y + 0.0095, 0.0118, 0x0B1220FF, 1, F2, "700"))
    b.append(text(title, x + 0.018 + tw, y + 0.0085, 0.0158, 0xFFFFFFFF, 0, F2, "700"))
    b.append(rect(x, y + headH, 0.0028, bodyH, accent))
    ly = y + headH + 0.010
    for l in lines:
        b.append(text(l, x + 0.014, ly, 0.0152, 0xE8EEF7FF))
        ly += lineH
    b.append(rect(x + 0.0028, y + h - 0.0022, (w - 0.0028) * 0.62, 0.0022, (accent & 0xFFFFFF00) | 0x90))
    return b, h


# ---------------------------------------------------------------------------------------------------------------------
# 1. Every agency: the go-on-duty page and the agencies with their cars.

AGENCIES = [
    ("Vice City PD", "Stanier \u00b7 Buffalo \u00b7 Lowline \u00b7 Montagne", 0x3D7BFFFF),
    ("Vice Beach PD", "Buffalo \u00b7 Bison 1800 \u00b7 Gauntlet", 0x3D7BFFFF),
    ("Vice-Dale PD", "Buffalo \u00b7 Bison \u00b7 Granger \u00b7 Landstalker", 0x3D7BFFFF),
    ("Hamlet PD", "Stanier \u00b7 Granger", 0x3D7BFFFF),
    ("Capri PD", "Buffalo \u00b7 Gauntlet \u00b7 Landstalker", 0x3D7BFFFF),
    ("Belville PD", "Buffalo \u00b7 Gauntlet \u00b7 Landstalker", 0x3D7BFFFF),
    ("Waning Sands PD", "Buffalo", 0x3D7BFFFF),
    ("Ambrosia PD", "Bison 1800 \u00b7 Lowline", 0x3D7BFFFF),
    ("Watson Bay PD", "Bison 900", 0x3D7BFFFF),
    ("Key Lento PD", "Lowline \u00b7 Montagne", 0x3D7BFFFF),
    ("Port Gellhorn PD", "Stanier \u00b7 Bison 1800", 0x3D7BFFFF),
    ("Leonard Co. Sheriff", "Stanier \u00b7 Bison \u00b7 Lowline \u00b7 Montagne", 0xE8C25AFF),
    ("Lummox Co. Sheriff", "Stanier \u00b7 Bison 1800 \u00b7 Granger", 0xE8C25AFF),
    ("Mariana Co. Sheriff", "Bison 1800 \u00b7 Granger \u00b7 Lowline", 0xE8C25AFF),
    ("Kelly Co. Sheriff", "Bison 1800 \u00b7 Montagne", 0xE8C25AFF),
    ("Highway Patrol", "Buffalo \u00b7 Montagne  (black, blue lights)", 0x6FA8FFFF),
]


def agencies():
    W, H = 1600, 560
    b = backdrop(W, H, street=False)
    rows = [("Agency", "Capri PD", "row"), ("Uniform", "Patrol officer (male)", "row"),
            ("Stay here", "OFF", "row"), ("Park a patrol car for me", "ON", "row"),
            ("Patrol car", "Police Buffalo", "row"), ("", None, "section"), ("Start shift: Capri PD", None, "go")]
    card, ch = menu_card(0.03, 0.05, 0.33, "Go on duty", rows, 0)
    b += card
    b.append(text("Left / right: any of Leonida's 16 agencies", 0.03 + 0.012, 0.05 + ch + 0.012, 0.0135, 0xC8D2E0FF))
    # the agencies, two columns of chips
    x0, y0, cw, chh = 0.40, 0.06, 0.285, 0.050
    b.append(text("EVERY AGENCY, ITS OWN UNIFORM AND CARS", x0, 0.018, 0.0150, 0x9FB6E8FF, 0, F2, "700"))
    for i, (name, cars, acc) in enumerate(AGENCIES):
        cx = x0 + (i // 8) * (cw + 0.012)
        cy = y0 + (i % 8) * (chh + 0.008)
        b.append(rect(cx + 0.002, cy + 0.004, cw, chh, 0x00000060, 0.006) + rect(cx, cy, cw, chh, 0x0B1220E8, 0.006))
        b.append(rect(cx, cy, 0.004, chh, acc))
        b.append(shield(cx + 0.010, cy + 0.009, 0.032, acc, 0x0B1A38FF))
        b.append(text(name, cx + 0.034, cy + 0.006, 0.0165, 0xFFFFFFFF, 0, F2, "700"))
        b.append(text(cars, cx + 0.034, cy + 0.028, 0.0122, 0xA9B6C8FF))
    save("agencies.svg", W, H, b)


# ---------------------------------------------------------------------------------------------------------------------
# 2. A pursuit: the status bar, Air One on the radio, the tactics in the menu, a spike strip across the road.


def pursuit():
    W, H = 1600, 560
    b = backdrop(W, H, street=True)
    # the road (the bottom of this picture is 0.62 of the screen): a patrol car on the shoulder, lights going, the
    # suspect's car coming, the spike strip across the road in front of it
    sy = 0.565
    b.append('<polygon points="%.1f,%.1f %.1f,%.1f %.1f,%.1f %.1f,%.1f" fill="#151515" opacity="0.95"/>'
             % (X(0.30), Y(sy + 0.012), X(0.66), Y(sy - 0.006), X(0.66), Y(sy + 0.004), X(0.30), Y(sy + 0.024)))
    for k in range(22):
        t = k / 21.0
        b.append(rect(0.305 + t * 0.35, sy + 0.010 - t * 0.018 - 0.003, 0.0035, 0.006, 0xF2C230FF))
    b.append(text("SPIKES", 0.48, sy + 0.022, 0.016, 0xF2C230FF, 1, F2, "700"))
    # the suspect's car (coming at you) and a patrol car on the shoulder with its light bar going
    b.append(rect(0.42, 0.455, 0.085, 0.060, 0x2A2D36FF, 0.008) + rect(0.432, 0.44, 0.061, 0.026, 0x3A3F4CFF, 0.006))
    b.append(rect(0.426, 0.495, 0.014, 0.008, 0xFFF1C0FF, 0.002) + rect(0.487, 0.495, 0.014, 0.008, 0xFFF1C0FF, 0.002))
    b.append(rect(0.70, 0.47, 0.10, 0.060, 0x0F1218FF, 0.008) + rect(0.712, 0.455, 0.076, 0.024, 0x1C2230FF, 0.006))
    b.append(light_bar(0.715, 0.448, 0.07, 0.008))
    # the status bar
    b += status_bar(0.25, 0.010, 0.50, "PURSUIT", 0xFF2D2DFF, "Vehicle pursuit  \u00b7  85 km/h  \u00b7  Little Havana",
                    "Suspect in sight, 64 m ahead  \u00b7  2 units with you", blue_bar=True, gid="sbp")
    # Air One on the radio
    b += radio_card(0.012, 0.085, "AIR ONE", ["Air One to all units, suspect vehicle", "northbound in Little Havana, speed 85."],
                    0x3D7BFFFF)
    b += radio_card(0.012, 0.205, "DISPATCH", ["1 Robert 27, unit is deploying spikes", "ahead of the suspect in Little Havana."])
    # the pursuit section of the police menu
    rows = [("Pursuit", None, "section"), ("Spike strip ahead", None, "row"),
            ("Roadblock ahead", None, "row"), ("Request PIT authorization", None, "row"),
            ("Request pursuit units (2 with you)", None, "row"), ("Unknown male", "in vehicle  64 m", "row"),
            ("Call off the pursuit", None, "row")]
    card, _ = menu_card(0.80, 0.07, 0.19, "Backup and units", rows, 1, crumbs="")
    b += card
    save("pursuit.svg", W, H, b)


# ---------------------------------------------------------------------------------------------------------------------
# 3. The status bar in its states: traffic stop, felony stop, custody, a crime on patrol.


def states():
    W, H = 1600, 380
    b = backdrop(W, H, street=False)
    bars = [
        ("10-11", 0xFFB020FF, "Traffic stop: Marco Delgado", "Ocean Beach  \u00b7  calls held"),
        ("10-11", 0xFFB020FF, "Code 5 stop: Unknown male", "Little Havana  \u00b7  calls held"),
        ("10-15", 0xB07CFFFF, "2 prisoners in custody", "Vice-Dale  \u00b7  calls held"),
        ("ON PATROL", 0x2FBF71FF, "Patrolling Washington Beach", "Available for calls"),
    ]
    for i, (st, c, t, w) in enumerate(bars):
        b += status_bar(0.04 + (i % 2) * 0.47, 0.05 + (i // 2) * 0.17, 0.45, st, c, t, w,
                        unit="HP" if i == 3 else ("CAPRI" if i == 1 else "VCPD"), gid="st%d" % i)
    # the patrol crime hint under the last one
    hx, hy, hw = 0.51 + 0.05, 0.05 + 0.17 + 0.054, 0.30
    b.append(rect(hx, hy, hw, 0.024, 0x0B1220E6) + rect(hx, hy, 0.0028, 0.024, 0xFFC43DFF))
    b.append(text("A fight nearby: break it up", hx + 0.016, hy + 0.005, 0.0135, 0xFFC43DFF))
    save("states.svg", W, H, b)


# ---------------------------------------------------------------------------------------------------------------------
# 4. Report cards and the partner: a K9 alert, a court result, the partner's word at the car.


def reports():
    W, H = 1600, 420
    b = backdrop(W, H, street=True)
    r1, h1 = report(0.04, 0.10, 0.30, "K9", "Positive alert",
                    ["The dog sat down by the car: it smells", "drugs or contraband inside.", "Probable cause: search the vehicle."],
                    0xFF5A4AFF)
    r2, _ = report(0.36, 0.10, 0.30, "COURT", "Ana Ruiz",
                   ["18 months in state prison.", "Pleaded guilty to the main charge,", "the rest dropped."], 0xE8C25AFF)
    r3, _ = report(0.68, 0.10, 0.28, "ON PATROL", "Bag snatch",
                   ["Someone just snatched a bag and ran!", "Chase them down."], 0xFFB23DFF)
    b += r1 + r2 + r3
    # the partner's subtitle at the bottom (an officer: blue)
    sx, sy, sw = 0.22, 0.33, 0.56
    b.append(rect(sx, sy, sw, 0.075, 0x0B1220E0, 0.008) + rect(sx, sy, 0.004, 0.075, 0x3D7BFFFF))
    b.append(text("OFFICER CODY ARCENEAUX", sx + 0.016, sy + 0.010, 0.0125, 0x6FA8FFFF, 0, F2, "700"))
    b.append(text("Heads up, I think they're carrying. Watch the waistband.", sx + 0.016, sy + 0.033, 0.0185, 0xFFFFFFFF))
    save("reports.svg", W, H, b)


if __name__ == "__main__":
    agencies()
    pursuit()
    states()
    reports()
