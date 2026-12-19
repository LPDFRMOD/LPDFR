# Writes docs/menu.svg: LPDFR's police menu as it looks in game, cycling through its pages.
import sys

out = sys.argv[1]
W, H = 1200, 780
MX, MY, MW = 48, 40, 450          # the menu
HEAD, SUB, ROW = 70, 34, 34       # header, page bar, row heights
TEXT = 19

PAGE_TIME = 4.0                   # seconds a page shows
FADE = 0.35

# Each page: title, rows, selected row index, description, footer extras.
# Row kinds: ("s", label) section, ("l", label) link (>), ("v", label, value), ("t", label, on) toggle.
PAGES = [
    ("Main", [
        ("s", "Callout"),
        ("v", "Possible DUI (Peacock Bay)", "Respond"),
        ("s", "Patrol"),
        ("l", "Interact: Marco Delgado"),
        ("l", "Traffic stop: Marco Delgado"),
        ("l", "In custody (1)"),
        ("l", "Radio"),
        ("l", "Police computer"),
        ("s", "Shift"),
        ("l", "Shift report"),
        ("l", "Controls"),
        ("l", "Settings"),
        ("v", "Go off duty", ""),
    ], 6, "Backup, pursuit units, radar, transport and the tow truck.", False),
    ("Radio", [
        ("s", "Request backup"),
        ("v", "Patrol unit (Code 2)", ""),
        ("v", "Patrol unit (Code 3)", ""),
        ("v", "SWAT team", ""),
        ("v", "Air unit", ""),
        ("v", "EMS", ""),
        ("s", "Traffic control"),
        ("v", "Radius", "< 50 m >"),
        ("v", "Stop all traffic", ""),
        ("s", "Services"),
        ("v", "Call a tow truck", ""),
        ("v", "Request a transport unit", ""),
        ("s", "Radar"),
        ("t", "Traffic radar", True),
    ], 2, "A patrol car with two officers, lights and siren.", False),
    ("Settings", [
        ("s", "Gameplay"),
        ("t", "Automatic callouts", True),
        ("v", "Callout distance", "< Medium >"),
        ("t", "No wanted level on duty", True),
        ("v", "Officer", "< Male >"),
        ("s", "Voice commands"),
        ("v", "Microphone", "< Windows default >"),
        ("v", "Free speech", "< On >"),
        ("s", "Screen"),
        ("t", "Button prompts", True),
        ("v", "Prompts show", "< Automatic >"),
        ("l", "Controls"),
        ("l", "Department vehicles"),
    ], 6, "The microphone your voice commands are heard on.", True),
    ("Shift report", [
        ("s", "This shift"),
        ("v", "Time on duty", "1:24:07"),
        ("v", "Arrests", "3"),
        ("v", "Citations", "5"),
        ("v", "Warnings", "2"),
        ("v", "Calls handled", "6"),
        ("v", "Pursuits", "2"),
        ("s", "Career"),
        ("v", "Shifts", "14"),
        ("v", "Arrests", "38"),
        ("v", "Citations", "61"),
        ("v", "Calls handled", "57"),
        ("v", "Pursuits", "19"),
    ], 2, "Arrests you made this shift.", False),
]

TOTAL = PAGE_TIME * len(PAGES)


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def opacity_anim(i, low=0):
    # Visible from i*T to (i+1)*T, fading in and out.
    t0, t1 = i * PAGE_TIME, (i + 1) * PAGE_TIME
    pts = []
    def k(t):
        return max(0.0, min(1.0, t / TOTAL))
    if i == 0:
        pts = [(0, 1), (t1 - FADE, 1), (t1, low), (TOTAL - FADE, low), (TOTAL, 1)]
    else:
        pts = [(0, low), (t0 - FADE, low), (t0, 1), (t1 - FADE, 1), (t1, low), (TOTAL, low)]
    pts = [(k(t), v) for t, v in pts]
    # keyTimes must rise
    cleaned = []
    for t, v in pts:
        if cleaned and t <= cleaned[-1][0]:
            t = min(1.0, cleaned[-1][0] + 0.0001)
        cleaned.append((t, v))
    cleaned[-1] = (1.0, cleaned[-1][1])
    return ('<animate attributeName="opacity" dur="%gs" repeatCount="indefinite" calcMode="linear" '
            'keyTimes="%s" values="%s"/>' % (TOTAL, ";".join("%.4f" % t for t, _ in cleaned),
                                             ";".join(str(v) for _, v in cleaned)))


def press_anim(i):
    # The selected row flashes just before the next page opens (as if pressed).
    tp = (i + 1) * PAGE_TIME - 0.6
    a, b = tp / TOTAL, (tp + 0.25) / TOTAL
    return ('<animate attributeName="opacity" dur="%gs" repeatCount="indefinite" '
            'keyTimes="0;%.4f;%.4f;%.4f;1" values="0;0;0.55;0;0"/>' % (TOTAL, a, (a + b) / 2, b))


p = []
p.append('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" font-family="Segoe UI, Arial, sans-serif">' % (W, H))
p.append('''<defs>
  <linearGradient id="dusk" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0" stop-color="#1d1437"/><stop offset="0.5" stop-color="#6b2f63"/><stop offset="0.8" stop-color="#d8607a"/><stop offset="1" stop-color="#f2a65e"/>
  </linearGradient>
  <linearGradient id="road" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#262a36"/><stop offset="1" stop-color="#101219"/></linearGradient>
  <linearGradient id="head" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1a3a78"/><stop offset="1" stop-color="#081530"/></linearGradient>
  <radialGradient id="glowR"><stop offset="0" stop-color="#ff3b3b" stop-opacity="0.8"/><stop offset="1" stop-color="#ff3b3b" stop-opacity="0"/></radialGradient>
  <radialGradient id="glowB"><stop offset="0" stop-color="#3d7bff" stop-opacity="0.8"/><stop offset="1" stop-color="#3d7bff" stop-opacity="0"/></radialGradient>
  <filter id="sh" x="-10%" y="-10%" width="130%" height="130%"><feDropShadow dx="5" dy="8" stdDeviation="6" flood-color="#000" flood-opacity="0.6"/></filter>
  <clipPath id="frame"><rect width="1200" height="780" rx="18"/></clipPath>
</defs>
<g clip-path="url(#frame)">''')

# The game behind the menu: dusk over Vice City, a patrol car with its lights going.
p.append('<rect width="1200" height="780" fill="url(#dusk)"/>')
p.append('<circle cx="930" cy="330" r="86" fill="#ffd27a" opacity="0.5"/>')
p.append('<g fill="#1b1430" opacity="0.92">'
         '<rect x="560" y="250" width="70" height="170"/><rect x="636" y="200" width="60" height="220"/>'
         '<rect x="702" y="280" width="100" height="140"/><rect x="1010" y="230" width="80" height="190"/>'
         '<rect x="1096" y="270" width="104" height="150"/><rect x="820" y="300" width="70" height="120"/></g>')
p.append('<g stroke="#2b6a4e" stroke-width="5" fill="none"><path d="M980 420 C982 350 978 320 992 285"/>'
         '<path d="M992 285 c-32 -6 -44 6 -56 20 M992 285 c30 -9 44 0 56 15 M992 285 c-10 -24 -2 -32 4 -42 M992 285 c15 -20 28 -20 36 -15"/></g>')
p.append('<path d="M0 420 H1200 V780 H0 Z" fill="url(#road)"/>')
p.append('<path d="M840 420 L790 700 M840 420 L890 700" stroke="#f2c14e" stroke-width="3" stroke-dasharray="24 18" opacity="0.6"/>')
# patrol car (white, VCPD stripe) with a flashing light bar
p.append('<g transform="translate(700,452)">'
         '<ellipse cx="80" cy="-6" rx="130" ry="60" fill="url(#glowR)"><animate attributeName="opacity" values="1;0.1;1;0.1" keyTimes="0;0.5;0.5001;1" dur="0.9s" repeatCount="indefinite" calcMode="discrete"/></ellipse>'
         '<ellipse cx="180" cy="-6" rx="130" ry="60" fill="url(#glowB)"><animate attributeName="opacity" values="0.1;1;0.1;1" keyTimes="0;0.5;0.5001;1" dur="0.9s" repeatCount="indefinite" calcMode="discrete"/></ellipse>'
         '<rect x="0" y="26" width="270" height="64" rx="16" fill="#eef1f5"/>'
         '<path d="M48 28 L86 -10 L190 -10 L232 28 Z" fill="#e2e6ec"/>'
         '<path d="M96 -3 L182 -3 L204 22 L78 22 Z" fill="#7fa6c4" opacity="0.75"/>'
         '<rect x="0" y="52" width="270" height="12" fill="#1a3a78"/>'
         '<text x="135" y="62" font-size="11" font-weight="700" fill="#fff" text-anchor="middle" letter-spacing="2">VICE CITY POLICE</text>'
         '<rect x="98" y="-20" width="40" height="10" rx="3" fill="#ff3b3b"><animate attributeName="fill" values="#ff3b3b;#5a1414" dur="0.9s" repeatCount="indefinite" calcMode="discrete"/></rect>'
         '<rect x="140" y="-20" width="40" height="10" rx="3" fill="#24408c"><animate attributeName="fill" values="#24408c;#3d7bff" dur="0.9s" repeatCount="indefinite" calcMode="discrete"/></rect>'
         '<circle cx="58" cy="92" r="22" fill="#0c0e13"/><circle cx="214" cy="92" r="22" fill="#0c0e13"/>'
         '<circle cx="58" cy="92" r="9" fill="#9aa3b2"/><circle cx="214" cy="92" r="9" fill="#9aa3b2"/></g>')


def light_bar(x, y, w, h):
    return ('<rect x="%g" y="%g" width="%g" height="%g" fill="#ff3b3b"><animate attributeName="fill" values="#ff3b3b;#7a1c1c" dur="0.9s" repeatCount="indefinite" calcMode="discrete"/></rect>'
            '<rect x="%g" y="%g" width="%g" height="%g" fill="#24408c"><animate attributeName="fill" values="#24408c;#3d7bff" dur="0.9s" repeatCount="indefinite" calcMode="discrete"/></rect>'
            % (x, y, w / 2, h, x + w / 2, y, w / 2, h))


def shield(x, y, h):
    # The gold shield left of the title, as the game draws it: a five-point badge with a navy panel.
    w = h * 0.8
    return ('<path d="M%g %g H%g V%g L%g %g L%g %g Z" fill="#e8c25a"/>'
            '<rect x="%g" y="%g" width="%g" height="%g" fill="#0b1a38"/>'
            % (x, y, x + w, y + h * 0.62, x + w / 2, y + h, x, y + h * 0.62,
               x + h * 0.2, y + h * 0.2, w - h * 0.4, h * 0.36))


def eased_move(attr, frm, to, t0, t1):
    # Animate one attribute from frm to to between t0 and t1 seconds of the cycle (eased), holding either side.
    a, b = t0 / TOTAL, t1 / TOTAL
    return ('<animate attributeName="%s" dur="%gs" repeatCount="indefinite" calcMode="spline" '
            'keyTimes="0;%.4f;%.4f;1" values="%g;%g;%g;%g" keySplines="0 0 1 1;0.25 0.8 0.3 1;0 0 1 1"/>'
            % (attr, TOTAL, a, b, frm, frm, to, to))


def xbox(cx, cy, letter, color):
    return ('<circle cx="%g" cy="%g" r="10.5" fill="#141a26"/><circle cx="%g" cy="%g" r="9.5" fill="none" stroke="%s" stroke-width="2"/>'
            '<text x="%g" y="%g" font-size="12" font-weight="700" fill="%s" text-anchor="middle">%s</text>'
            % (cx, cy, cx, cy, color, cx, cy + 4.5, color, letter))


CR = 14  # corner radius
NROWS = max(len(pg[1]) for pg in PAGES)
rows_h = SUB + ROW * NROWS
foot_h = 34
card_h = HEAD + rows_h + 6 + foot_h
FONT_B = "Bahnschrift, 'Segoe UI', Arial, sans-serif"

# The card and its shadow, then the header (the same on every page).
p.append('<rect x="%d" y="%d" width="%d" height="%d" rx="%d" fill="#000" opacity="0.44"/>' % (MX + 6, MY + 9, MW, card_h, CR))
p.append('<rect x="%d" y="%d" width="%d" height="%d" rx="%d" fill="#0a1122" opacity="0.95"/>' % (MX, MY, MW, card_h, CR))
p.append('<linearGradient id="hd2" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1a3a78"/><stop offset="0.45" stop-color="#1a3a78"/><stop offset="1" stop-color="#0a1834"/></linearGradient>')
p.append('<path d="M%d %d a%d %d 0 0 1 %d -%d H%d a%d %d 0 0 1 %d %d V%d H%d Z" fill="url(#hd2)"/>'
         % (MX, MY + CR, CR, CR, CR, CR, MX + MW - CR, CR, CR, CR, CR, MY + HEAD, MX))
p.append('<path d="M%d %d a%d %d 0 0 1 %d -%d H%d a%d %d 0 0 1 %d %d V%d H%d Z" fill="#fff" opacity="0.06"/>'
         % (MX + 3, MY + CR + 2, CR - 2, CR - 2, CR - 2, CR - 2, MX + MW - CR, CR - 2, CR - 2, CR - 2, CR - 2, MY + HEAD * 0.42, MX + 3))
p.append(shield(MX + 18, MY + 13, 40))
p.append('<text x="%d" y="%d" font-family="%s" font-size="40" font-weight="700" font-stretch="condensed" fill="#fff">LPDFR</text>' % (MX + 62, MY + 44, FONT_B))
p.append('<text x="%d" y="%d" font-family="%s" font-size="12.5" fill="#c9d6ea" letter-spacing="1.5">LEONIDA POLICE  ·  FIRST RESPONSE</text>' % (MX + 63, MY + 61, FONT_B))
p.append(light_bar(MX, MY + HEAD - 4, MW, 4))

BREAD = {"Main": "", "Radio": "Main  ›  ", "Settings": "Main  ›  ", "Shift report": "Main  ›  "}

for i, (title, rows, sel, desc, change) in enumerate(PAGES):
    g = ['<g opacity="%d">' % (1 if i == 0 else 0), opacity_anim(i)]
    y = MY + HEAD
    selectable = [k for k, r in enumerate(rows) if r[0] != "s"]
    # Where you are: breadcrumb, and the count as a pill.
    g.append('<rect x="%d" y="%d" width="%d" height="%d" fill="#070c18" opacity="0.96"/>' % (MX, y, MW, SUB))
    trail = BREAD.get(title, "")
    g.append('<text x="%d" y="%d" font-family="%s" font-size="17"><tspan fill="#7f8da3">%s</tspan><tspan fill="#fff" font-weight="700">%s</tspan></text>'
             % (MX + 14, y + 23, FONT_B, esc(trail), esc(title)))
    count = "%d / %d" % (selectable.index(sel) + 1, len(selectable))
    cw = 12 + 7.2 * len(count)
    g.append('<rect x="%g" y="%g" width="%g" height="20" rx="10" fill="#1c2a44"/>' % (MX + MW - cw - 12, y + 7, cw))
    g.append('<text x="%g" y="%g" font-size="12.5" fill="#a9b6c8" text-anchor="middle">%s</text>' % (MX + MW - 12 - cw / 2, y + 21.5, count))
    y += SUB
    rows_top = y
    # The highlight glides from the first row to the one picked, then flashes as it's pressed.
    first = selectable[0]
    t0 = i * PAGE_TIME
    y_from, y_to = rows_top + ROW * first + 3, rows_top + ROW * sel + 3
    g.append('<g>'
             '<rect x="%d" y="%g" width="%d" height="%d" rx="9" fill="#2d63d8" opacity="0.96">%s</rect>'
             '<rect x="%d" y="%g" width="%d" height="%g" rx="9" fill="#fff" opacity="0.09">%s</rect>'
             '<rect x="%d" y="%g" width="%d" height="%d" rx="9" fill="#9fc0ff" opacity="0">%s%s</rect></g>'
             % (MX + 7, y_from, MW - 14, ROW - 6, eased_move("y", y_from, y_to, t0 + 0.7, t0 + 1.6),
                MX + 7, y_from, MW - 14, (ROW - 6) * 0.48, eased_move("y", y_from, y_to, t0 + 0.7, t0 + 1.6),
                MX + 7, y_from, MW - 14, ROW - 6, eased_move("y", y_from, y_to, t0 + 0.7, t0 + 1.6), press_anim(i)))
    for k, r in enumerate(rows):
        cy = y + ROW / 2
        if r[0] == "s":
            caps = r[1].upper()
            g.append('<text x="%d" y="%g" font-family="%s" font-size="12.5" font-weight="700" letter-spacing="1.2" fill="#6f9cff">%s</text>'
                     % (MX + 15, cy + 5.5, FONT_B, esc(caps)))
            lx = MX + 24 + 8.4 * len(caps)
            g.append('<rect x="%g" y="%g" width="%g" height="1" fill="#6f9cff" opacity="0.19"/>' % (lx, cy + 1, MX + MW - 15 - lx))
        else:
            g.append('<text x="%d" y="%g" font-size="%d" fill="%s">%s</text>'
                     % (MX + 15, cy + 6.5, TEXT, "#d6deea" if k != sel else "#ffffff", esc(r[1])))
            right = MX + MW - 14
            if r[0] == "t":
                on = r[2]
                g.append('<rect x="%g" y="%g" width="42" height="21" rx="10.5" fill="%s"/>'
                         '<text x="%g" y="%g" font-family="%s" font-size="11.5" font-weight="700" fill="%s" text-anchor="middle">%s</text>'
                         % (right - 42, cy - 10.5, "#2fbf71" if on else "#3a4456", right - 21, cy + 4,
                            FONT_B, "#06140c" if on else "#b8c4d6", "ON" if on else "OFF"))
            elif r[0] == "l":
                g.append('<path d="M%g %g L%g %g L%g %g" fill="none" stroke="%s" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"/>'
                         % (right - 7, cy - 6, right - 1, cy, right - 7, cy + 6, "#ffffff" if k == sel else "#7f8da3"))
            elif r[2]:
                v = r[2]
                if v.startswith("< ") and v.endswith(" >"):
                    v = "‹ " + v[2:-2] + " ›"
                col = "#4be38a" if v == "Respond" else ("#e6ecf5" if k == sel else "#9fb0c8")
                g.append('<text x="%d" y="%g" font-size="%d" fill="%s" text-anchor="end">%s</text>' % (right, cy + 6.5, TEXT, col, esc(v)))
        y += ROW
    # Button help, centred, under a fine rule.
    y += 6
    g.append('<rect x="%d" y="%d" width="%d" height="1" fill="#fff" opacity="0.08"/>' % (MX + 12, y, MW - 24))
    items = [("A", "#5dc24b", "select"), ("B", "#e5483d", "back")]
    widths = [26 + 7.6 * len(t) + 18 for _, _, t in items]
    if change:
        widths.append(26 + 7.6 * len("change") + 18)
    fx = MX + (MW - (sum(widths) - 18)) / 2
    cy = y + foot_h / 2
    for (letter, color, word), w in zip(items, widths):
        g.append(xbox(fx + 10.5, cy, letter, color))
        g.append('<text x="%g" y="%g" font-family="%s" font-size="14.5" fill="#9fb0c8">%s</text>' % (fx + 26, cy + 5, FONT_B, word))
        fx += w
    if change:
        # the d-pad, left and right lit
        cx = fx + 10.5
        g.append('<rect x="%g" y="%g" width="7" height="21" rx="1.5" fill="#3a4456"/><rect x="%g" y="%g" width="21" height="7" rx="1.5" fill="#3a4456"/>'
                 '<rect x="%g" y="%g" width="7" height="7" fill="#fff"/><rect x="%g" y="%g" width="7" height="7" fill="#fff"/>'
                 '<text x="%g" y="%g" font-family="%s" font-size="14.5" fill="#9fb0c8">change</text>'
                 % (cx - 3.5, cy - 10.5, cx - 10.5, cy - 3.5, cx - 10.5, cy - 3.5, cx + 3.5, cy - 3.5, fx + 26, cy + 5, FONT_B))
    y += foot_h
    # What the selected row does, on a card below.
    y += 10
    g.append('<rect x="%d" y="%d" width="%d" height="38" rx="11" fill="#000" opacity="0.38"/>' % (MX + 4, y + 6, MW))
    g.append('<rect x="%d" y="%d" width="%d" height="38" rx="11" fill="#0a1122" opacity="0.93"/>' % (MX, y, MW))
    g.append('<circle cx="%d" cy="%d" r="9" fill="#3d7bff"/><text x="%d" y="%d" font-family="Georgia, serif" font-size="13" font-weight="700" fill="#fff" text-anchor="middle">i</text>'
             % (MX + 20, y + 19, MX + 20, y + 23.5))
    g.append('<text x="%d" y="%d" font-size="15.5" fill="#b8c4d6">%s</text>' % (MX + 38, y + 24.5, esc(desc)))
    g.append('</g>')
    p.append("\n".join(g))

# page tabs: which page is showing
tx = MX + MW + 46
p.append('<g font-size="15" font-weight="600">')
for i, (title, *_rest) in enumerate(PAGES):
    ty = 92 + i * 40
    p.append('<g opacity="%s">%s<rect x="%d" y="%d" width="8" height="24" fill="#3d7bff"/>'
             '<text x="%d" y="%d" fill="#fff">%s</text></g>'
             % ("1" if i == 0 else "0.4", opacity_anim(i, 0.4), tx, ty - 17, tx + 16, ty, esc(title)))
p.append('</g>')
p.append('</g></svg>')

with open(out, "w", encoding="utf-8") as f:
    f.write("\n".join(p))
print("written", out)
