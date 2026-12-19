# Writes docs/menu.svg: LPDFR's police menu as it looks in game, cycling through its pages.
import sys

out = sys.argv[1]
W, H = 1200, 700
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
    ], 6, "Backup, pursuit units, transport.", False),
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
        ("l", "Police computer"),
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
  <clipPath id="frame"><rect width="1200" height="700" rx="18"/></clipPath>
</defs>
<g clip-path="url(#frame)">''')

# The game behind the menu: dusk over Vice City, a patrol car with its lights going.
p.append('<rect width="1200" height="700" fill="url(#dusk)"/>')
p.append('<circle cx="930" cy="330" r="86" fill="#ffd27a" opacity="0.5"/>')
p.append('<g fill="#1b1430" opacity="0.92">'
         '<rect x="560" y="250" width="70" height="170"/><rect x="636" y="200" width="60" height="220"/>'
         '<rect x="702" y="280" width="100" height="140"/><rect x="1010" y="230" width="80" height="190"/>'
         '<rect x="1096" y="270" width="104" height="150"/><rect x="820" y="300" width="70" height="120"/></g>')
p.append('<g stroke="#2b6a4e" stroke-width="5" fill="none"><path d="M980 420 C982 350 978 320 992 285"/>'
         '<path d="M992 285 c-32 -6 -44 6 -56 20 M992 285 c30 -9 44 0 56 15 M992 285 c-10 -24 -2 -32 4 -42 M992 285 c15 -20 28 -20 36 -15"/></g>')
p.append('<path d="M0 420 H1200 V700 H0 Z" fill="url(#road)"/>')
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


def badge(x, y, s):
    # The gold shield left of the title (as the game draws it, rounded a little).
    return ('<path d="M%g %g h%g v%g q0 %g %g %g q%g %g %g %g Z" fill="#e8c25a"/>'
            '<rect x="%g" y="%g" width="%g" height="%g" rx="2" fill="#0b1a38"/>'
            % (x, y, 24 * s, 26 * s, 9 * s, -12 * s, 14 * s, -12 * s, -5 * s, -12 * s, -14 * s,
               x + 5 * s, y + 5 * s, 14 * s, 14 * s))


# The menu: one shadow, then the header (static across pages), then each page.
rows_h = SUB + ROW * 13
foot_h = 34
p.append('<g filter="url(#sh)">')
p.append('<rect x="%d" y="%d" width="%d" height="%d" fill="#000" opacity="0.01"/>' % (MX, MY, MW, HEAD + rows_h + foot_h))
p.append('<rect x="%d" y="%d" width="%d" height="%d" fill="url(#head)"/>' % (MX, MY, MW, HEAD))
p.append('<rect x="%d" y="%d" width="%d" height="2" fill="#fff" opacity="0.19"/>' % (MX, MY, MW))
p.append(badge(MX + 28, MY + 14, 1.1))
p.append('<text x="%d" y="%d" font-size="34" font-weight="700" fill="#fff" letter-spacing="1">LPDFR</text>' % (MX + 70, MY + 42))
p.append('<text x="%d" y="%d" font-size="13" fill="#c9d6ea" letter-spacing="2">LEONIDA POLICE  -  FIRST RESPONSE</text>' % (MX + 72, MY + 60))
p.append(light_bar(MX, MY + HEAD - 5, MW, 5))
p.append('</g>')

for i, (title, rows, sel, desc, change) in enumerate(PAGES):
    g = ['<g opacity="%d">' % (1 if i == 0 else 0), opacity_anim(i)]
    y = MY + HEAD
    selectable = [k for k, r in enumerate(rows) if r[0] != "s"]
    g.append('<rect x="%d" y="%d" width="%d" height="%d" fill="#070b16" opacity="0.95"/>' % (MX, y, MW, SUB))
    g.append('<text x="%d" y="%d" font-size="%d" fill="#b8c2d0">%s</text>' % (MX + 14, y + 23, TEXT - 1, esc(title)))
    g.append('<text x="%d" y="%d" font-size="%d" fill="#b8c2d0" text-anchor="end">%d / %d</text>'
             % (MX + MW - 14, y + 23, TEXT - 1, selectable.index(sel) + 1, len(selectable)))
    y += SUB
    for k, r in enumerate(rows):
        if r[0] == "s":
            g.append('<rect x="%d" y="%d" width="%d" height="%d" fill="#0e1a33" opacity="0.92"/>' % (MX, y, MW, ROW))
            g.append('<rect x="%d" y="%d" width="16" height="2" fill="#3d7bff"/>' % (MX + 14, y + ROW // 2))
            g.append('<text x="%d" y="%d" font-size="%d" fill="#7fa8ff">%s</text>' % (MX + 40, y + 23, TEXT - 1, esc(r[1])))
        else:
            on = k == sel
            g.append('<rect x="%d" y="%d" width="%d" height="%d" fill="%s" opacity="%s"/>'
                     % (MX, y, MW, ROW, "#eef3fa" if on else "#0b1220", "0.97" if on else "0.85"))
            if on:
                g.append('<rect x="%d" y="%d" width="7" height="%d" fill="#3d7bff"/>' % (MX, y, ROW))
                g.append('<rect x="%d" y="%d" width="%d" height="%d" fill="#3d7bff" opacity="0">%s</rect>'
                         % (MX, y, MW, ROW, press_anim(i)))
            else:
                g.append('<rect x="%d" y="%d" width="%d" height="1" fill="#fff" opacity="0.06"/>' % (MX + 14, y + ROW - 1, MW - 28))
            col = "#0a1a3f" if on else "#ffffff"
            label = r[1]
            if r[0] == "v" and label == "Go off duty":
                col = col
            g.append('<text x="%d" y="%d" font-size="%d" fill="%s">%s</text>' % (MX + 14, y + 23, TEXT, col, esc(label)))
            value = ">" if r[0] == "l" else ("ON" if r[0] == "t" and r[2] else "OFF" if r[0] == "t" else r[2])
            if value:
                vcol = "#0a1a3f" if on else "#b8c2d0"
                if r[0] == "v" and value == "Respond":
                    vcol = "#0a1a3f" if on else "#4be38a"
                g.append('<text x="%d" y="%d" font-size="%d" fill="%s" text-anchor="end">%s</text>'
                         % (MX + MW - 14, y + 23, TEXT, vcol, esc(value)))
        y += ROW
    # footer: button help (Xbox buttons)
    g.append('<rect x="%d" y="%d" width="%d" height="%d" fill="#070b16" opacity="0.95"/>' % (MX, y, MW, foot_h))
    g.append('<rect x="%d" y="%d" width="%d" height="1" fill="#fff" opacity="0.08"/>' % (MX, y, MW))
    fx = MX + (110 if change else 150)
    cy = y + foot_h / 2
    g.append('<circle cx="%g" cy="%g" r="11" fill="#1a1f2b"/><circle cx="%g" cy="%g" r="10" fill="none" stroke="#5dc24b" stroke-width="2"/>'
             '<text x="%g" y="%g" font-size="13" font-weight="700" fill="#5dc24b" text-anchor="middle">A</text>'
             '<text x="%g" y="%g" font-size="15" fill="#9fb0c8">select</text>' % (fx, cy, fx, cy, fx, cy + 5, fx + 16, cy + 5))
    fx += 82
    g.append('<circle cx="%g" cy="%g" r="11" fill="#1a1f2b"/><circle cx="%g" cy="%g" r="10" fill="none" stroke="#e5483d" stroke-width="2"/>'
             '<text x="%g" y="%g" font-size="13" font-weight="700" fill="#e5483d" text-anchor="middle">B</text>'
             '<text x="%g" y="%g" font-size="15" fill="#9fb0c8">back</text>' % (fx, cy, fx, cy, fx, cy + 5, fx + 16, cy + 5))
    if change:
        fx += 74
        g.append('<rect x="%g" y="%g" width="22" height="22" fill="none"/>'
                 '<rect x="%g" y="%g" width="8" height="22" fill="#5b6478"/><rect x="%g" y="%g" width="22" height="8" fill="#5b6478"/>'
                 '<rect x="%g" y="%g" width="7" height="8" fill="#fff"/><rect x="%g" y="%g" width="7" height="8" fill="#fff"/>'
                 '<text x="%g" y="%g" font-size="15" fill="#9fb0c8">change</text>'
                 % (fx - 11, cy - 11, fx - 4, cy - 11, fx - 11, cy - 4, fx - 11, cy - 4, fx + 4, cy - 4, fx + 18, cy + 5))
    y += foot_h
    # description box
    y += 6
    g.append('<rect x="%d" y="%d" width="%d" height="40" fill="#0b1220" opacity="0.9"/>' % (MX, y, MW))
    g.append('<rect x="%d" y="%d" width="4" height="40" fill="#3d7bff"/>' % (MX, y))
    g.append('<text x="%d" y="%d" font-size="16" fill="#ffffff">%s</text>' % (MX + 16, y + 26, esc(desc)))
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
