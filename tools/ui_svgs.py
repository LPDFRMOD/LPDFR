# Writes the README's pictures of LPDFR's in-game UI (docs/ui/*.svg), drawn from the same sizes and colours the
# game uses (src/hud.cpp, src/ui.cpp, src/radar.cpp): the screen is 1600 x 900, positions are the game's 0..1.
#   python tools/ui_svgs.py docs/ui
import os
import sys

OUT = sys.argv[1] if len(sys.argv) > 1 else "docs/ui"
SW, SH = 1600.0, 900.0
F0 = "'Segoe UI', Arial, sans-serif"
F1 = "Impact, 'Arial Black', sans-serif"
F2 = "Bahnschrift, 'Segoe UI', Arial, sans-serif"
F5 = "Georgia, serif"


def X(v):
    return v * SW


def Y(v):
    return v * SH


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def col(c):
    # 0xRRGGBBAA -> fill and opacity attributes
    return 'fill="#%06x" fill-opacity="%.3f"' % (c >> 8, (c & 0xFF) / 255.0)


def rect(x, y, w, h, c, r=0, extra=""):
    return '<rect x="%.1f" y="%.1f" width="%.1f" height="%.1f"%s %s %s/>' % (
        X(x), Y(y), X(w), Y(h), ' rx="%.1f"' % Y(r) if r else "", col(c), extra)


def text(s, x, y, size, c, align=0, font=F0, weight=None, extra=""):
    # The game's text: top-left at (x, y), size the height of a line as a part of the screen.
    anchor = ["start", "middle", "end"][align]
    fs = Y(size) * 0.98
    return '<text x="%.1f" y="%.1f" font-family="%s" font-size="%.1f"%s text-anchor="%s" %s %s>%s</text>' % (
        X(x), Y(y) + fs * 0.80, font, fs, ' font-weight="%s"' % weight if weight else "", anchor, col(c), extra, esc(s))


def circle(cx, cy, r, c, extra=""):
    return '<ellipse cx="%.1f" cy="%.1f" rx="%.1f" ry="%.1f" %s %s/>' % (X(cx), Y(cy), Y(r), Y(r), col(c), extra)


def poly(pts, c):
    return '<polygon points="%s" %s/>' % (" ".join("%.1f,%.1f" % (X(pts[i]), Y(pts[i + 1])) for i in range(0, len(pts), 2)), col(c))


def vgrad(gid, x, y, w, h, top, bottom, r=0):
    return ('<linearGradient id="%s" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#%06x" stop-opacity="%.3f"/>'
            '<stop offset="1" stop-color="#%06x" stop-opacity="%.3f"/></linearGradient>'
            '<rect x="%.1f" y="%.1f" width="%.1f" height="%.1f"%s fill="url(#%s)"/>'
            % (gid, top >> 8, (top & 0xFF) / 255.0, bottom >> 8, (bottom & 0xFF) / 255.0,
               X(x), Y(y), X(w), Y(h), ' rx="%.1f"' % Y(r) if r else "", gid))


def shield(x, y, h, c, inner):
    w = h * 0.8 * (SH / SW)
    m = h * 0.18
    return poly([x, y, x + w, y, x + w, y + h * 0.62, x + w * 0.5, y + h, x, y + h * 0.62], c) + \
        rect(x + m * SH / SW, y + m, w - 2 * m * SH / SW, h * 0.38, inner)


def blink(period, on_frac=0.5, values=("1", "0")):
    return ('<animate attributeName="opacity" values="%s;%s" keyTimes="0;%.3f" dur="%gs" repeatCount="indefinite" calcMode="discrete"/>'
            % (values[0], values[1], on_frac, period))


def timeline(total, spans):
    # opacity: visible within each (start, end) in seconds of a looping total, with short fades. A span that starts
    # at 0 or ends at the loop's end doesn't fade there (it carries on round the loop).
    f = 0.25

    def v(t):
        best = 0.0
        for st, en in spans:
            a = 1.0 if st <= 0 else min(1.0, max(0.0, (t - (st - f)) / f))
            b = 1.0 if en >= total else min(1.0, max(0.0, ((en + f) - t) / f))
            if st - (0 if st <= 0 else f) <= t <= en + (0 if en >= total else f):
                best = max(best, min(a, b))
        return best

    keys = {0.0, total}
    for st, en in spans:
        for t in (st - f, st, en, en + f):
            if 0 < t < total:
                keys.add(t)
    keys = sorted(keys)
    return ('<animate attributeName="opacity" dur="%gs" repeatCount="indefinite" keyTimes="%s" values="%s"/>'
            % (total, ";".join("%.4f" % (t / total) for t in keys), ";".join("%.3f" % v(t) for t in keys)))


def typed(cid, x, y, w, h, start, dur, total):
    # A clip that uncovers text left to right, as the game types it in.
    a, b = start / total, min(1.0, (start + dur) / total)
    return ('<clipPath id="%s"><rect x="%.1f" y="%.1f" width="0" height="%.1f">'
            '<animate attributeName="width" dur="%gs" repeatCount="indefinite" keyTimes="0;%.4f;%.4f;1" values="0;0;%.1f;%.1f"/>'
            '</rect></clipPath>' % (cid, X(x), Y(y), Y(h), total, a, b, X(w), X(w)))


def backdrop(w, h, street=True):
    # The game behind: dusk over Vice City.
    s = ['<defs><linearGradient id="sky" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1d1437"/>'
         '<stop offset="0.55" stop-color="#6b2f63"/><stop offset="0.85" stop-color="#d8607a"/><stop offset="1" stop-color="#f2a65e"/></linearGradient>'
         '<linearGradient id="road" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#2a2e3b"/><stop offset="1" stop-color="#0f1118"/></linearGradient>'
         '<clipPath id="frame"><rect width="%d" height="%d" rx="18"/></clipPath></defs><g clip-path="url(#frame)">' % (w, h),
         '<rect width="%d" height="%d" fill="url(#sky)"/>' % (w, h)]
    if street:
        hz = h * 0.62
        s.append('<circle cx="%d" cy="%d" r="%d" fill="#ffd27a" opacity="0.45"/>' % (w * 0.78, hz - 30, h * 0.12))
        bx = 0
        k = 0
        while bx < w:
            bw = 60 + (k * 37) % 70
            bh = 60 + (k * 53) % 150
            s.append('<rect x="%d" y="%d" width="%d" height="%d" fill="#1b1430" opacity="0.9"/>' % (bx, hz - bh, bw, bh))
            bx += bw + 6
            k += 1
        s.append('<rect x="0" y="%d" width="%d" height="%d" fill="url(#road)"/>' % (hz, w, h - hz))
    return s


def save(name, w, h, body):
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name)
    with open(path, "w", encoding="utf-8") as f:
        f.write('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" font-family="%s">\n' % (w, h, F0))
        f.write("\n".join(body))
        f.write("\n</g></svg>\n")
    print("written", path)


def light_bar(x, y, w, h, period=0.9):
    half = '<rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" fill="%s"><animate attributeName="fill" values="%s;%s" dur="%gs" repeatCount="indefinite" calcMode="discrete"/></rect>'
    return ('<g>' + half % (X(x), Y(y), X(w / 2), Y(h), "#ff3b3b", "#ff3b3b", "#7a1c1c", period)
            + half % (X(x + w / 2), Y(y), X(w / 2), Y(h), "#24408c", "#24408c", "#3d7bff", period) + '</g>')


def key_cap(x, y, h, label):
    # A keyboard key (as buttonIcons draws one on keyboard and mouse).
    w = max(h * SH / SW, (len(label) * 0.55 + 0.6) * h * 0.62 * SH / SW)
    return rect(x, y, w, h, 0xE6ECF5FF, 0.004) + rect(x, y + h * 0.82, w, h * 0.18, 0xA9B6C8FF, 0.002) + \
        text(label, x + w / 2, y + h * 0.18, h * 0.62, 0x0A1224FF, 1, F2, "700"), w


def xbox(x, y, h, letter):
    c = {"A": 0x5DC24BFF, "B": 0xE5483DFF, "X": 0x3D7BFFFF, "Y": 0xFFC43DFF}[letter]
    r = h / 2
    return circle(x + r * SH / SW * SW / SH * (SH / SW) + r * SH / SW, y + r, r, 0x141A26FF) + \
        '<ellipse cx="%.1f" cy="%.1f" rx="%.1f" ry="%.1f" fill="none" stroke="#%06x" stroke-width="2"/>' % (
            X(x) + Y(r), Y(y + r), Y(r) - 1.5, Y(r) - 1.5, c >> 8) + \
        text(letter, x + Y(r) / SW, y + h * 0.2, h * 0.58, c, 1, F2, "700"), Y(h) / SW


# =====================================================================================================================
# 1. The HUD: the status bar going through a call, radio traffic typed in, a notification.
def hud():
    W, H = 1600, 330
    T = 15.0
    b = backdrop(W, H, street=False)
    # the status bar, one version per state
    states = [
        ("ON PATROL", 0x2FBF71FF, "Available for calls", "Vice-Dale  ·  Little Havana", "", (0, 2.5)),
        ("DISPATCH", 0xFFB020FF, "Possible DUI", "respond  ·  Peacock Bay  ·  0.8 mi", "T", (2.5, 6.5)),
        ("EN ROUTE", 0x3D7BFFFF, "CODE 3  ·  Possible DUI", "Peacock Bay  ·  0.6 mi", "", (6.5, 10.5)),
        ("ON SCENE", 0xFF4B4BFF, "CODE 3  ·  Possible DUI", "Peacock Bay  ·  Ocean Dr", "", (10.5, 15)),
    ]
    w, h, x, y = 0.50, 0.050, 0.25, 0.010
    b.append(rect(x + 0.003, y + 0.005, w, h, 0x00000060))
    b.append(vgrad("bar", x, y, w, h, 0x163266EE, 0x081530EE))
    b.append(rect(x, y, w, 0.0015, 0xFFFFFF2E))
    lw = 0.112
    b.append(rect(x, y, lw, h, 0x0A1630F0))
    b.append(shield(x + 0.009, y + 0.009, 0.031, 0xE8C25AFF, 0x0B1A38FF))
    b.append(text("VCPD", x + 0.031, y + 0.006, 0.021, 0xFFFFFFFF, 0, F2, "700"))
    b.append(text("1-ROBERT-27", x + 0.031, y + 0.030, 0.0125, 0xA9C1E6FF, 0, F2))
    # clock
    kx, ky = x + w - 0.010 - 0.062 + 0.008, y + h * 0.5
    b.append(circle(kx, ky, 0.0075, 0xA9C1E6FF) + circle(kx, ky, 0.0058, 0x0D1B36FF))
    b.append(text("1:24:07", kx + 0.008, y + 0.017, 0.0145, 0xE8EEF8FF, 0, F2))
    for name, c, title, where, key, span in states:
        g = ['<g opacity="0">' + timeline(T, [span])]
        pw, px, py = len(name) * 0.0085 + 0.020, x + lw + 0.010, y + 0.012
        pill = rect(px, py, pw, 0.026, c, 0.006)
        if name == "DISPATCH":
            pill = '<g>%s<animate attributeName="opacity" values="1;0.65;1" dur="1.05s" repeatCount="indefinite"/></g>' % pill
        g.append(pill)
        g.append(text(name, px + pw / 2, py + 0.0045, 0.0155, 0x08101FFF, 1, F2, "700"))
        tx = px + pw + 0.012
        g.append(text(title, tx, y + 0.008, 0.0165, 0xFFFFFFFF))
        wx = tx
        if key:
            cap, kw = key_cap(tx, y + 0.029, 0.015, key)
            g.append(cap)
            wx += kw + 0.004
        g.append(text(where, wx, y + 0.0295, 0.0122, 0xA9B6C8FF))
        if name in ("EN ROUTE", "ON SCENE"):
            g.append(light_bar(x, y + h - 0.004, w, 0.004))
            chips = [("UNITS 2", 0x6FA8FFFF)] if name == "ON SCENE" else []
            cx = x + w - 0.010 - 0.062 - 0.06
            for t, cc in chips:
                g.append(rect(cx, y + 0.016, 0.052, 0.018, (cc & 0xFFFFFF00) | 0x38, 0.004))
                g.append(text(t, cx + 0.026, y + 0.0195, 0.0105, cc, 1))
        else:
            g.append(rect(x, y + h - 0.002, w, 0.002, (c & 0xFFFFFF00) | 0xCC))
        # the hint under the bar
        hint = {"ON PATROL": ("Drive around: dispatch will send you calls", 0xA9B6C8FF),
                "DISPATCH": ("Press T to respond to the call", 0xFFC43DFF),
                "EN ROUTE": ("Follow the waypoint to the call  ·  0.6 mi", 0x6FA8FFFF),
                "ON SCENE": ("Find the driver: the marker shows who you're looking for", 0x4BE38AFF)}[name]
        hw = len(hint[0]) * 0.0062 + 0.030
        hx = 0.5 - hw / 2
        g.append(rect(hx, y + h + 0.004, hw, 0.024, 0x0B1220E6) + rect(hx, y + h + 0.004, 0.0028, 0.024, hint[1]))
        g.append(text(hint[0], hx + 0.016, y + h + 0.009, 0.0135, hint[1]))
        g.append('</g>')
        b.append("\n".join(g))

    # radio transmissions on the left, typed as they come in
    def radio_card(cid, frm, lines, ry, start, span):
        x0, rw, size, lineH, headH = 0.012, 0.255, 0.0158, 0.0215, 0.026
        bodyH = lineH * len(lines) + 0.026
        hh = headH + bodyH
        g = ['<g opacity="0">' + timeline(T, [span])]
        g.append(rect(x0 + 0.003, ry + 0.005, rw, hh, 0x00000070))
        g.append(rect(x0, ry, rw, headH, 0x0D1A14EE) + rect(x0, ry, rw, 0.0012, 0x9CF0B040))
        ix, iy = x0 + 0.009, ry + 0.005
        g.append(rect(ix, iy + 0.004, 0.009, 0.015, 0x9CF0B0FF) + rect(ix + 0.0015, iy + 0.006, 0.006, 0.005, 0x0D1A14FF) +
                 rect(ix + 0.006, iy - 0.002, 0.0012, 0.007, 0x9CF0B0FF))
        g.append(text("CH 1  ·  " + frm, ix + 0.016, ry + 0.0055, 0.0128, 0x9CF0B0FF, 0, F2))
        for k in range(4):
            bh = 0.004 + 0.0025 * k
            g.append(rect(x0 + rw - 0.038 + k * 0.0045, ry + 0.019 - bh, 0.003, bh, 0x9CF0B0FF))
        g.append('<g>%s%s</g>' % (circle(x0 + rw - 0.046, ry + 0.013, 0.0032, 0xFF4B4BFF), blink(0.5, 0.6)))
        g.append(vgrad(cid + "g", x0, ry + headH, rw, bodyH, 0x08130DE8, 0x050B08E8))
        g.append(rect(x0, ry + headH, 0.0028, bodyH, 0x2FBF71FF if frm == "DISPATCH" else 0x3D7BFFFF))
        ly = ry + headH + 0.006
        for i, l in enumerate(lines):
            st = start + sum(len(z) for z in lines[:i]) / 55.0
            g.append(typed("%s%d" % (cid, i), x0 + 0.012, ly, rw - 0.02, lineH, st, len(l) / 55.0, T))
            g.append('<g clip-path="url(#%s%d)">%s</g>' % (cid, i, text(l, x0 + 0.012, ly, size, 0xC4F7D2FF, 0, F2)))
            ly += lineH
        wy = ry + headH + bodyH - 0.010
        for k in range(26):
            bh = 0.002 + 0.006 * abs(((k * 7) % 11) / 10.0)
            g.append('<rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" fill="#2fbf71" fill-opacity="0.75">'
                     '<animate attributeName="height" values="%.1f;%.1f;%.1f" dur="%.2fs" repeatCount="indefinite"/></rect>'
                     % (X(x0 + 0.012 + k * 0.0088), Y(wy - bh / 2), X(0.0042), Y(bh), Y(bh), Y(bh * 0.3), Y(bh), 0.3 + (k % 5) * 0.07))
        g.append('</g>')
        return "\n".join(g)

    b.append(radio_card("r1", "DISPATCH", ["1-Robert-27, possible DUI, Peacock Bay.", "Silver sedan swerving across lanes,",
                                            "northbound on Ocean Drive."], 0.085, 2.6, (2.6, 8.0)))
    b.append(radio_card("r2", "1-ROBERT-27", ["1-Robert-27, en route, code 3."], 0.085, 6.9, (6.9, 15)))
    b.append(radio_card("r3", "DISPATCH", ["Copy 1-Robert-27. Backup en route, two units."], 0.185, 10.7, (10.7, 15)))
    # a notification card on the right
    g = ['<g opacity="0">' + timeline(T, [(0.3, 2.6)])]
    nx, nw = 0.988 - 0.235, 0.235
    g.append(rect(nx + 0.003, 0.089, nw, 0.0335, 0x00000060) + rect(nx, 0.085, nw, 0.0335, 0x0B1220EA) + rect(nx, 0.085, 0.0028, 0.0335, 0x3D7BFFFF))
    g.append(circle(nx + 0.011, 0.085 + 0.007 + 0.00975, 0.0028, 0x3D7BFFFF))
    g.append(text("You're on duty with the VCPD.", nx + 0.019, 0.092, 0.0148, 0xFFFFFFFF))
    g.append('</g>')
    g2 = ['<g opacity="0">' + timeline(T, [(11.4, 14.8)])]
    g2.append(rect(nx + 0.003, 0.089, nw, 0.0335, 0x00000060) + rect(nx, 0.085, nw, 0.0335, 0x0B1220EA) + rect(nx, 0.085, 0.0028, 0.0335, 0x3D7BFFFF))
    g2.append(circle(nx + 0.011, 0.085 + 0.007 + 0.00975, 0.0028, 0x3D7BFFFF))
    g2.append(text("Backup is on scene: 2 units.", nx + 0.019, 0.092, 0.0148, 0xFFFFFFFF))
    g2.append('</g>')
    b.append("\n".join(g2))
    save("hud.svg", W, H, b)


# =====================================================================================================================
# 2. On a traffic stop: name plates over people, push to talk, the conversation as subtitles, the prompts.
def person(cx, feet, height, colr):
    # A figure standing in the street.
    hd = height * 0.13
    return ('<g fill="%s"><ellipse cx="%.1f" cy="%.1f" rx="%.1f" ry="%.1f"/>'
            '<path d="M%.1f %.1f q%.1f -%.1f %.1f 0 l%.1f %.1f h-%.1f l-%.1f -%.1f h-%.1f l-%.1f %.1f h-%.1f Z"/></g>'
            % (colr, cx, feet - height + hd, hd * 0.8, hd,
               cx - height * 0.16, feet - height + hd * 2.1, height * 0.16, height * 0.05, height * 0.32,
               height * 0.02, height * 0.76, height * 0.1, height * 0.04, height * 0.42, height * 0.04, height * 0.04, height * 0.42, height * 0.1))


def nameplate(x, y, name, tag, sub, accent, key=None, focus=False, scale=1.0):
    nameSize, subSize, tagSize = 0.019 * scale, 0.0138 * scale, 0.0112 * scale
    pad, gap = 0.008 * scale, 0.006 * scale
    nameW = len(name) * nameSize * 0.30
    tagW = len(tag) * tagSize * 0.36 + 0.011 * scale if tag else 0
    keyW = (subSize * 1.3 * SH / SW + 0.005) if key else 0
    subW = len(sub) * subSize * 0.29 + keyW
    w = pad * 2 + 0.003 + max(nameW + (gap + tagW if tag else 0), subW)
    hh = pad * 1.5 + nameSize * 1.08 + subSize * 1.35
    ph = 0.010 * scale
    left, top = x - w / 2, y - ph - hh
    r = 0.007 * scale
    g = []
    if focus:
        g.append('<g>%s<animate attributeName="opacity" values="0.55;1;0.55" dur="1.6s" repeatCount="indefinite"/></g>'
                 % rect(left - 0.006 * SH / SW * 1.6, top - 0.006, w + 0.012 * SH / SW * 1.6, hh + 0.012, (accent & 0xFFFFFF00) | 0x50, r + 0.006))
    g.append(rect(left + 0.002, top + 0.004, w, hh, 0x00000070, r) + rect(left, top, w, hh, 0x0A1224EC, r) +
             rect(left + 0.0015, top + 0.0015, w - 0.003, hh * 0.46, 0xFFFFFF0C, r) + rect(left, top + r * 0.6, 0.0028 * scale, hh - r * 1.2, accent))
    tx, ny = left + pad + 0.003, top + pad * 0.7
    g.append(text(name, tx, ny, nameSize, 0xFFFFFFFF, 0, F2, "700"))
    if tag:
        px, phh = tx + nameW + gap, tagSize * 1.45
        py = ny + (nameSize - phh) / 2 + 0.0012
        g.append(rect(px, py, tagW, phh, accent, phh / 2) + text(tag, px + tagW / 2, py + (phh - tagSize) / 2 - 0.0004, tagSize, 0x08101FFF, 1, F2, "700"))
    ly, lx = ny + nameSize * 1.08, tx
    if key:
        cap, kw = key_cap(lx, ly - subSize * 0.12, subSize * 1.3, key)
        g.append(cap)
        lx += kw + 0.005
    g.append(text(sub, lx, ly, subSize, 0xB8C4D6FF, 0, F2))
    pw = 0.011 * scale
    g.append(poly([x - pw / 2, top + hh - 0.0005, x + pw / 2, top + hh - 0.0005, x, top + hh + ph], 0xFFFFFFFF if focus else accent))
    return "\n".join(g)


def stop():
    W, H = 1600, 900
    T = 14.0
    b = backdrop(W, H)
    # the stopped car and the patrol car behind it (the scene sits a little up, clear of the subtitles)
    b.append('<g transform="translate(0,-75)">')
    b.append('<g transform="translate(380,560)"><rect x="0" y="40" width="330" height="80" rx="20" fill="#7d8796"/>'
             '<path d="M60 42 L110 0 L240 0 L290 42 Z" fill="#6d7686"/><path d="M118 8 L232 8 L262 38 L92 38 Z" fill="#9bb6cc" opacity="0.7"/>'
             '<rect x="300" y="64" width="26" height="12" rx="3" fill="#ff5a4b"/>'
             '<circle cx="74" cy="122" r="27" fill="#0c0e13"/><circle cx="260" cy="122" r="27" fill="#0c0e13"/></g>')
    b.append('<g transform="translate(1080,600)"><ellipse cx="160" cy="10" rx="220" ry="90" fill="#3d7bff" opacity="0.25"><animate attributeName="opacity" values="0.3;0.06" keyTimes="0;0.5" dur="0.9s" repeatCount="indefinite" calcMode="discrete"/></ellipse>'
             '<rect x="0" y="30" width="330" height="80" rx="20" fill="#eef1f5"/><path d="M50 32 L100 -8 L230 -8 L280 32 Z" fill="#e2e6ec"/>'
             '<rect x="0" y="60" width="330" height="13" fill="#1a3a78"/><rect x="120" y="-20" width="44" height="11" rx="3" fill="#ff3b3b">'
             '<animate attributeName="fill" values="#ff3b3b;#5a1414" dur="0.9s" repeatCount="indefinite" calcMode="discrete"/></rect>'
             '<rect x="166" y="-20" width="44" height="11" rx="3" fill="#24408c"><animate attributeName="fill" values="#24408c;#3d7bff" dur="0.9s" repeatCount="indefinite" calcMode="discrete"/></rect>'
             '<circle cx="66" cy="112" r="27" fill="#0c0e13"/><circle cx="262" cy="112" r="27" fill="#0c0e13"/></g>')
    b.append(person(800, 720, 230, "#151018"))
    b.append(person(1000, 690, 170, "#1a1420"))
    b.append(nameplate(800 / SW, (720 - 240) / SH, "Marco Delgado", "SUSPECT", "Driver  ·  nervous", 0xFF4B4BFF, key="Y", focus=True))
    b.append(nameplate(1000 / SW, (690 - 180) / SH, "Ana Ruiz", "PASSENGER", "Calm", 0x6FA8FFFF, scale=0.9))
    b.append('</g>')
    # an edge marker for someone off screen
    b.append('<g transform="translate(70,430)"><rect x="0" y="0" width="190" height="27" rx="13.5" fill="#0a1224" fill-opacity="0.92"/>'
             '<circle cx="13.5" cy="13.5" r="13.5" fill="#ffc43d"/><path d="M8 13.5 L18 7 L18 20 Z" fill="#0a1224">'
             '<animateTransform attributeName="transform" type="rotate" values="0 13.5 13.5;-12 13.5 13.5;0 13.5 13.5" dur="2s" repeatCount="indefinite"/></path>'
             '<text x="34" y="18.5" font-family="%s" font-size="13" font-weight="700" fill="#fff">WITNESS</text>'
             '<text x="178" y="18.5" font-family="%s" font-size="13" fill="#b8c4d6" text-anchor="end">48 m</text></g>' % (F2, F2))
    # push to talk at the top
    pw_, ph_ = 0.26, 0.050
    px_, py_ = 0.5 - pw_ / 2, 0.098
    g = ['<g opacity="0">' + timeline(T, [(0.5, 4.2)])]
    g.append(rect(px_ + 0.003, py_ + 0.005, pw_, ph_, 0x00000070, ph_ / 2) + rect(px_, py_, pw_, ph_, 0x0A1224F0, ph_ / 2))
    cx, cy = px_ + ph_ * 0.5 * SH / SW + 0.006, py_ + ph_ / 2
    g.append('<g>%s<animate attributeName="opacity" values="0.4;1;0.6;0.9;0.4" dur="0.8s" repeatCount="indefinite"/></g>' % circle(cx, cy, ph_ * 0.46, 0x3D7BFF40))
    g.append(circle(cx, cy, ph_ * 0.36, 0x3D7BFFFF))
    g.append('<rect x="%.1f" y="%.1f" width="9" height="14" rx="4.5" fill="#0a1224"/>' % (X(cx) - 4.5, Y(cy) - 10))
    g.append('<path d="M%.1f %.1f v3 a6 6 0 0 0 12 0 v-3 M%.1f %.1f v5" stroke="#0a1224" stroke-width="2" fill="none"/>' % (X(cx) - 6, Y(cy) + 1, X(cx), Y(cy) + 10))
    tx = cx + ph_ * 0.42 * SH / SW + 0.010
    g.append(text("TALKING TO MARCO DELGADO", tx, py_ + 0.008, 0.0155, 0xA9C8FFFF, 0, F2, "700"))
    g.append(text("Speak now: ask, order or just talk", tx, py_ + 0.027, 0.0128, 0xB8C4D6FF, 0, F2))
    bx = px_ + pw_ - 0.050 - 0.016
    for i in range(12):
        hgt = 0.006 + 0.016 * abs(((i * 5) % 9) / 8.0)
        g.append('<rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" fill="#3d7bff"><animate attributeName="height" values="%.1f;%.1f;%.1f" dur="%.2fs" repeatCount="indefinite"/>'
                 '<animate attributeName="y" values="%.1f;%.1f;%.1f" dur="%.2fs" repeatCount="indefinite"/></rect>'
                 % (X(bx + i * 0.0042), Y(cy - hgt / 2), X(0.0026), Y(hgt), Y(hgt), Y(hgt * 0.25), Y(hgt), 0.35 + (i % 4) * 0.08,
                    Y(cy - hgt / 2), Y(cy - hgt * 0.125), Y(cy - hgt / 2), 0.35 + (i % 4) * 0.08))
    g.append('</g>')
    b.append("\n".join(g))
    g = ['<g opacity="0">' + timeline(T, [(4.2, 6.2)])]
    g.append(rect(px_ + 0.003, py_ + 0.005, pw_, ph_, 0x00000070, ph_ / 2) + rect(px_, py_, pw_, ph_, 0x0A1224F0, ph_ / 2))
    g.append(circle(cx, cy, ph_ * 0.36, 0x2FBF71FF))
    g.append('<path d="M%.1f %.1f l5 6 l10 -12" stroke="#0a1224" stroke-width="3.5" fill="none" stroke-linecap="round"/>' % (X(cx) - 7, Y(cy)))
    g.append(text("HEARD", tx, py_ + 0.008, 0.0155, 0x4BE38AFF, 0, F2, "700"))
    g.append(text("“Have you had anything to drink tonight?”", tx, py_ + 0.027, 0.0128, 0xB8C4D6FF, 0, F2))
    g.append('</g>')
    b.append("\n".join(g))
    # the conversation, as subtitles
    dw = 0.46
    dx = 0.5 - dw / 2
    line = "Just one beer, officer, I swear. I'm fine to drive."
    note = "Smells of alcohol  ·  eyes are glassy"
    dh = 0.012 + 0.024 + 0.026 + 0.026 + 0.018 + 0.010
    dy = 0.865 - dh
    g = ['<g opacity="0">' + timeline(T, [(5.0, 13.6)])]
    g.append(rect(dx + 0.003, dy + 0.005, dw, dh, 0x00000060) + vgrad("dlg", dx, dy, dw, dh, 0x0E1628E8, 0x060A14E8) +
             rect(dx, dy, 0.0035, dh, 0xFFC43DFF) + rect(dx, dy, dw, 0.0012, 0xFFFFFF1C))
    ty = dy + 0.008
    g.append(text("YOU", dx + 0.016, ty + 0.002, 0.0115, 0x6FA8FFFF, 0, F2, "700"))
    g.append(text("“Have you had anything to drink tonight?”", dx + 0.040, ty, 0.0148, 0xA9B6C8FF, 0, F2, "300"))
    ty += 0.024
    g.append(circle(dx + 0.020, ty + 0.010, 0.0045, 0xFFC43DFF))
    g.append(text("Marco Delgado", dx + 0.030, ty, 0.0195, 0xFFC43DFF, 0, F2, "700"))
    tgx = dx + 0.036 + len("Marco Delgado") * 0.0195 * 0.30
    g.append(rect(tgx, ty + 0.003, 0.050, 0.016, 0xFFC43D40, 0.004) + text("NERVOUS", tgx + 0.025, ty + 0.0045, 0.0105, 0xFFC43DFF, 1))
    ty += 0.026
    g.append(typed("dl", dx + 0.020, ty, dw - 0.03, 0.026, 5.4, len(line) / 48.0, T))
    g.append('<g clip-path="url(#dl)">%s</g>' % text(line, dx + 0.020, ty, 0.0195, 0xFFFFFFFF))
    ty += 0.026
    g.append('<g opacity="0">%s%s</g>' % (timeline(T, [(5.4 + len(line) / 48.0, 13.6)]), text(note, dx + 0.020, ty, 0.0145, 0xFFC43DFF)))
    g.append('</g>')
    b.append("\n".join(g))
    # the prompts along the bottom
    # as the game prompts on foot by a stopped driver (keyboard and mouse)
    hints = [("Hold right mouse", "Commands: Marco Delgado"), ("M", "Police menu")]
    size, icon, hh, pad, gap = 0.0168, 0.025, 0.042, 0.012, 0.007
    def icon_w(k):
        return (icon * SH / SW * 0.95 + 0.004 + len(k) * size * 0.27) if len(k) > 1 else icon * SH / SW * 1.15
    widths = [icon_w(k) + gap + len(t) * size * 0.30 + pad * 2 for k, t in hints]
    total = sum(widths) - pad
    x0, y0 = 0.5 - total / 2, 0.902
    b.append(rect(x0 + 0.003, y0 + 0.005, total, hh, 0x00000070, 0.012) + rect(x0, y0, total, hh, 0x0A1122E8, 0.012) +
             rect(x0 + 0.002, y0 + 0.002, total - 0.004, hh * 0.48, 0xFFFFFF0A, 0.010))
    xx = x0 + pad
    for i, ((k, t), wd) in enumerate(zip(hints, widths)):
        if i:
            b.append(rect(xx - pad, y0 + hh * 0.24, 0.0011, hh * 0.52, 0xFFFFFF26))
        if len(k) > 1:
            # the mouse, its right button lit, and the words
            mx, my = X(xx), Y(y0 + (hh - icon) / 2)
            mw, mh = Y(icon) * 0.68, Y(icon)
            cap = ('<rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" rx="%.1f" fill="#e6ecf5"/>'
                   '<path d="M%.1f %.1f h%.1f a%.1f %.1f 0 0 1 %.1f %.1f v%.1f h-%.1f Z" fill="#3d7bff"/>'
                   '<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f" stroke="#0a1224" stroke-width="1.2"/>'
                   % (mx, my, mw, mh, mw / 2, mx + mw / 2, my, 0, mw / 2, mw / 2, mw / 2, mw / 2, mh * 0.42 - mw / 2, mw / 2,
                      mx + mw / 2, my, mx + mw / 2, my + mh * 0.42))
            cap += text(k, xx + mw / SW + 0.004, y0 + (hh - size) / 2 - 0.001, size * 0.82, 0xA9B6C8FF, 0, F2)
            kw = mw / SW + 0.004 + len(k) * size * 0.27
        else:
            cap, kw = key_cap(xx, y0 + (hh - icon) / 2, icon, k)
        b.append(cap)
        b.append(text(t, xx + kw + gap, y0 + (hh - size) / 2 - 0.001, size, 0xE6ECF5FF, 0, F2))
        xx += wd
    save("traffic-stop.svg", W, H, b)


# =====================================================================================================================
# 3. Papers: the Leonida licence someone hands you, and the plate as you run it.
def papers():
    W, H = 1600, 560
    b = backdrop(W, H, street=False)
    b.append('<rect width="%d" height="%d" fill="#0a0d18" opacity="0.35"/>' % (W, H))
    # licence, left (game: 0.275 wide, 1.586:1)
    w = 0.275 * 1.55
    Hh = w / (1.586 * SH / SW)
    x, y = 0.05, 0.08
    g = []
    g.append(rect(x + 0.004, y + 0.007, w, Hh, 0x00000070, 0.018) + rect(x, y, w, Hh, 0xE3EFF4FF, 0.018))
    for i in range(9):
        yy = y + 0.11 + i * 0.045
        if yy > y + Hh - 0.02:
            break
        g.append('<path d="M%.1f %.1f %s" stroke="#9cc6d6" stroke-opacity="0.35" stroke-width="2" fill="none"/>'
                 % (X(x + 0.012), Y(yy), " ".join("Q%.1f %.1f %.1f %.1f" % (X(x + 0.012 + (k + 0.5) * w / 12), Y(yy) + (6 if k % 2 else -6), X(x + 0.012 + (k + 1) * (w - 0.024) / 12), Y(yy)) for k in range(12))))
    hh = 0.09
    g.append('<clipPath id="cardtop"><rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" rx="%.1f"/></clipPath>' % (X(x), Y(y), X(w), Y(Hh), Y(0.018)))
    g.append('<g clip-path="url(#cardtop)">' + vgrad("idh", x, y, w, hh, 0x0F6E8CFF, 0x0A4A6EFF) + '</g>')
    g.append(circle(x + 0.052, y + 0.062, 0.034, 0xFF9A3CFF))
    for i in range(4):
        g.append(rect(x + 0.024, y + 0.059 + i * 0.007, 0.056, 0.0028, 0x0B5578FF))
    px, py = x + 0.087, y + hh
    g.append(poly([px, py, px + 0.003, py, px + 0.011, py - 0.062, px + 0.008, py - 0.062], 0x0B3A2EFF))
    tx_, ty_ = px + 0.009, py - 0.062
    for dx_, dy_ in ((-0.028, 0.016), (0.028, 0.016), (-0.019, -0.012), (0.019, -0.012)):
        g.append(poly([tx_, ty_, tx_ + dx_, ty_ + dy_, tx_ + dx_ * 0.85, ty_ + dy_ * 0.4], 0x0B3A2EFF))
    g.append(text("LEONIDA", x + 0.124, y + 0.012, 0.050, 0xFFFFFFFF, 0, F1))
    g.append(text("DRIVER LICENSE", x + w - 0.016, y + 0.019, 0.019, 0xFFE2B0FF, 2, F2, "700"))
    g.append(text("USA", x + w - 0.016, y + 0.050, 0.018, 0xFFFFFFC0, 2, F2, "700"))
    phx, phy, pw, ph = x + 0.016, y + hh + 0.016, 0.105, Hh - hh - 0.096
    g.append(vgrad("ph", phx, phy, pw, ph, 0x9DB3C2FF, 0x7F97A8FF))
    g.append(circle(phx + pw / 2, phy + ph * 0.36, ph * 0.17, 0x34485AFF))
    g.append(poly([phx + pw * 0.12, phy + ph, phx + pw * 0.2, phy + ph * 0.66, phx + pw * 0.8, phy + ph * 0.66, phx + pw * 0.88, phy + ph], 0x34485AFF))
    g.append(text("Marco Delgado", phx, phy + ph + 0.012, 0.031, 0x1C2E5AFF, 0, F5, extra='font-style="italic"'))
    fx, fy = phx + pw + 0.018, phy - 0.003
    k = 1.55

    def field(num, label, value, vx, vy, vsize, vcol):
        return text("%s %s" % (num, label), vx, vy, 0.0095 * k, 0xB3261EFF, 0, F2, "700") + text(value, vx, vy + 0.011 * k, vsize * k, vcol, 0, F2, "700")

    g.append(field("4d", "DL", "D412-873-56-219-0", fx, fy, 0.0175, 0xB3261EFF))
    fy += 0.034 * k
    g.append(text("DELGADO", fx, fy, 0.0175 * k, 0x0B1A38FF, 0, F2, "700") + text("MARCO ANTONIO", fx, fy + 0.019 * k, 0.0165 * k, 0x0B1A38FF, 0, F2, "700"))
    fy += 0.042 * k
    g.append(text("1187 NW 22ND AVE", fx, fy, 0.0125 * k, 0x0B1A38FF, 0, F2, "700") + text("VICE CITY, LE 33125", fx, fy + 0.015 * k, 0.0125 * k, 0x0B1A38FF, 0, F2, "700"))
    fy += 0.036 * k
    g.append(field("3", "DOB", "04/17/1991", fx, fy, 0.0145, 0xB3261EFF) + field("4b", "EXP", "04/17/2029", fx + 0.068 * k, fy, 0.0145, 0x0B1A38FF))
    fy += 0.032 * k
    g.append(field("15", "SEX", "M", fx, fy, 0.0135, 0x0B1A38FF) + field("16", "HGT", "5-10", fx + 0.030 * k, fy, 0.0135, 0x0B1A38FF) +
             field("18", "EYES", "BRO", fx + 0.068 * k, fy, 0.0135, 0x0B1A38FF) + field("9", "CLASS", "E", fx + 0.110 * k, fy, 0.0135, 0x0B1A38FF))
    gx, gy = x + w - 0.046, y + Hh - 0.078
    g.append(circle(gx + 0.015, gy + 0.018, 0.012, 0x34485A50) + poly([gx, gy + 0.062, gx + 0.005, gy + 0.037, gx + 0.026, gy + 0.037, gx + 0.031, gy + 0.062], 0x34485A50))
    # hologram sheen
    g.append('<g clip-path="url(#cardtop)"><rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" fill="#fff" fill-opacity="0.14">'
             '<animate attributeName="x" values="%.1f;%.1f" dur="3s" repeatCount="indefinite"/></rect></g>'
             % (X(x - 0.06), Y(y), X(0.02), Y(Hh), X(x - 0.06), X(x + w + 0.06)))
    b.append("\n".join(g))
    # plate, right (game: 0.235 wide, 2:1 on screen)
    w = 0.235 * 1.55
    Hp = w / (2.0 * SH / SW)
    x, y = 0.53, 0.19
    g = []
    g.append(rect(x + 0.004, y + 0.007, w, Hp, 0x00000070, 0.016) + rect(x, y, w, Hp, 0x9AA3ADFF, 0.016) +
             rect(x + 0.0045, y + 0.007, w - 0.009, Hp - 0.014, 0xF7F8F4FF, 0.013))
    for i in range(10):
        c = 0xFFD9A8 if i < 5 else 0xFFE9C8
        g.append(rect(x + 0.018, y + Hp * 0.28 + i * Hp * 0.045, w - 0.036, Hp * 0.045, (c << 8) | (60 - 5 * i)))
    for bx in (x + 0.046, x + w - 0.046):
        g.append(circle(bx, y + Hp * 0.12, 0.006, 0x8A939CFF))
    g.append(text("LEONIDA", x + w / 2, y + Hp * 0.06, Hp * 0.20, 0x0B6B45FF, 1, F1))
    g.append(text("VICE-DALE COUNTY", x + w / 2, y + Hp * 0.79, Hp * 0.11, 0x0B6B45FF, 1, F1))
    g.append(text("THE VICE STATE", x + 0.025, y + Hp * 0.205, Hp * 0.068, 0xD9692AFF, 0, F2, "700"))
    cs, cy = Hp * 0.44, y + Hp * 0.30
    g.append(text("QWE", x + w / 2 - 0.026, cy, cs, 0x0B4F33FF, 2, F1))
    g.append(circle(x + w / 2, cy + cs * 0.52, Hp * 0.075, 0xF08A24FF))
    g.append(poly([x + w / 2 - 0.002, cy + cs * 0.52 - Hp * 0.075, x + w / 2 + 0.006, cy + cs * 0.52 - Hp * 0.13, x + w / 2 + 0.007, cy + cs * 0.52 - Hp * 0.075], 0x2E8B3CFF))
    g.append(text("4RT", x + w / 2 + 0.026, cy, cs, 0x0B4F33FF, 0, F1))
    sw_, sh_ = 0.052, Hp * 0.22
    sx_, sy_ = x + w - sw_ - 0.020, y + Hp * 0.05
    g.append(rect(sx_, sy_, sw_, sh_, 0x2F6FD6FF, 0.005) + text("DEC", sx_ + sw_ / 2, sy_ + sh_ * 0.08, sh_ * 0.40, 0xFFFFFFFF, 1, F2, "700") +
             text("27", sx_ + sw_ / 2, sy_ + sh_ * 0.48, sh_ * 0.44, 0xFFFFFFFF, 1, F2, "700"))
    g.append('<clipPath id="plateclip"><rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" rx="%.1f"/></clipPath>' % (X(x), Y(y), X(w), Y(Hp), Y(0.016)))
    g.append('<g clip-path="url(#plateclip)"><rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" fill="#fff" fill-opacity="0.2">'
             '<animate attributeName="x" values="%.1f;%.1f" dur="3.2s" repeatCount="indefinite"/></rect></g>'
             % (X(x - 0.05), Y(y), X(0.02), Y(Hp), X(x - 0.05), X(x + w + 0.05)))
    b.append("\n".join(g))
    save("papers.svg", W, H, b)


# =====================================================================================================================
# 4. Traffic radar: the panel, the road's limit sign, and a speeder marked.
def radar():
    W, H = 1600, 640
    T = 8.0
    b = backdrop(W, H)
    # the speeder on the road, with its marker
    b.append('<g transform="translate(420,400)"><rect x="0" y="34" width="240" height="64" rx="16" fill="#c43b3b"/>'
             '<path d="M44 36 L84 2 L180 2 L214 36 Z" fill="#a83232"/><path d="M90 8 L176 8 L200 32 L70 32 Z" fill="#9bb6cc" opacity="0.7"/>'
             '<circle cx="54" cy="100" r="22" fill="#0c0e13"/><circle cx="188" cy="100" r="22" fill="#0c0e13"/>'
             '<animateTransform attributeName="transform" type="translate" values="380,400;470,400" dur="8s" repeatCount="indefinite"/></g>')
    g = ['<g><animateTransform attributeName="transform" type="translate" values="-40,0;50,0" dur="8s" repeatCount="indefinite"/>']
    g.append('<g>%s%s</g>' % (nameplate(0.33, 0.43, "72 mph", "SPEEDING", "in a 45  ·  27 over", 0xFF4B4BFF, focus=True), blink(0.5, 0.5, ("1", "0.75"))))
    g.append('</g>')
    b.append("\n".join(g))
    # panel, bottom right (game: x 0.75, w 0.235; drawn larger here)
    k = 1.5
    w, headH, winH, lockH = 0.235 * k, 0.030 * k, 0.082 * k, 0.030 * k
    x, y = 0.97 - w, 0.33
    hh = headH + winH + lockH
    b.append(rect(x + 0.003, y + 0.005, w, hh, 0x00000060))
    # limit sign
    sw, sh = 0.046 * k, hh - 0.010 * k
    sx, sy = x - sw - 0.012, y + 0.007
    b.append(rect(sx + 0.002, sy + 0.004, sw, sh, 0x00000060) + rect(sx, sy, sw, sh, 0x111111FF, 0.004) +
             rect(sx + 0.003, sy + 0.005, sw - 0.006, sh - 0.010, 0xF4F4F0FF, 0.003))
    b.append(text("SPEED", sx + sw / 2, sy + 0.010 * k, 0.0115 * k, 0x111111FF, 1, F2, "700") + text("LIMIT", sx + sw / 2, sy + 0.025 * k, 0.0115 * k, 0x111111FF, 1, F2, "700"))
    b.append(text("45", sx + sw / 2, sy + 0.045 * k, 0.052 * k, 0x111111FF, 1, F2, "700"))
    b.append(vgrad("rh", x, y, w, headH, 0x1A3A78F0, 0x081530F0))
    b.append('<g>%s%s</g>' % (rect(x, y, w, headH - 0.003, 0xC8202AE0), blink(0.5)))
    b.append(text("RADAR  ·  SPEEDING", x + 0.010 * k, y + 0.006 * k, 0.017 * k, 0xFFFFFFFF))
    b.append(text("MPH  ·  MOVING", x + w - 0.010 * k, y + 0.0085 * k, 0.0125 * k, 0xC9D6EAFF, 2))
    b.append(light_bar(x, y + headH - 0.003 * k, w, 0.003 * k))
    wy, cw = y + headH, w / 3
    b.append(rect(x, wy, w, winH, 0x070B16F0))
    wins = [("FRONT", "72", 0xFF4B4BFF, "+27 OVER", "^", True), ("PATROL", "51", 0x4BE38AFF, "", None, False), ("REAR", "38", 0xFF6A4DFF, "", "v", False)]
    for i, (label, big, c, small, arrow, hot) in enumerate(wins):
        cx = x + cw * (i + 0.5)
        win = rect(x + cw * i + 0.004 * k, wy + 0.022 * k, cw - 0.008 * k, 0.042 * k, 0x000000C0)
        if hot:
            win += '<g>%s%s</g>' % (rect(x + cw * i + 0.004 * k, wy + 0.022 * k, cw - 0.008 * k, 0.042 * k, 0x8A1018E0), blink(0.5))
        b.append(win)
        b.append(text(label, cx, wy + 0.004 * k, 0.012 * k, 0x9FB0C8FF, 1))
        b.append(text(big, cx, wy + 0.020 * k, 0.040 * k, c, 1, F2, "700"))
        if small:
            b.append(text(small, cx, wy + 0.066 * k, 0.0115 * k, 0xFFC43DFF, 1))
        if arrow:
            b.append(text(arrow, x + cw * i + 0.010 * k, wy + 0.004 * k, 0.012 * k, 0x9FB0C8FF))
    ly = wy + winH
    b.append(rect(x, ly, w, lockH, 0x0B1220F0) + rect(x, ly, w, 0.0012, 0xFFFFFF14))
    cap, kw = key_cap(x + 0.010 * k, ly + 0.006 * k, 0.018 * k, "L")
    b.append(cap + text("Lock the front target", x + 0.010 * k + kw + 0.006, ly + 0.008 * k, 0.0135 * k, 0xFFFFFFFF))
    save("radar.svg", W, H, b)


if __name__ == "__main__":
    hud()
    stop()
    papers()
    radar()
