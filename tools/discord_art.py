"""The pictures Discord Rich Presence shows (src/discord.cpp loads them by URL from docs/discord/).

python tools/discord_art.py docs/discord   writes one SVG per picture; render each to a 512x512 PNG of the
same name (any browser's screenshot at 512x512, e.g. Edge --headless --screenshot) and commit both.
lpdfr: the big picture (the menu's gold shield on the header's navy). The others are the small round badge in its
corner, one per state: patrol, call, scene, pursuit, stop, custody, badge (off duty).
"""
import os
import sys

FONT = "Bahnschrift, 'Segoe UI', Arial, sans-serif"


def svg(body):
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">'
            '<defs><linearGradient id="nav" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1f4590"/>'
            '<stop offset="1" stop-color="#081530"/></linearGradient>'
            '<linearGradient id="gold" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#f6dc86"/>'
            '<stop offset="1" stop-color="#d4a437"/></linearGradient></defs>' + body + '</svg>')


def shield(cx, top, h):
    # The five-point badge of the menu header, with a navy panel and a star.
    w = h * 0.8
    x = cx - w / 2
    star = []
    import math
    sx, sy, r = cx, top + h * 0.40, h * 0.17
    for i in range(10):
        a = -math.pi / 2 + i * math.pi / 5
        rr = r if i % 2 == 0 else r * 0.42
        star.append('%.1f,%.1f' % (sx + rr * math.cos(a), sy + rr * math.sin(a)))
    return ('<path d="M%g %g H%g V%g L%g %g L%g %g Z" fill="url(#gold)" stroke="#8a6a1c" stroke-width="%g"/>'
            '<path d="M%g %g H%g V%g L%g %g L%g %g Z" fill="#0b1a38"/>'
            '<polygon points="%s" fill="url(#gold)"/>'
            % (x, top, x + w, top + h * 0.62, cx, top + h, x, top + h * 0.62, h * 0.02,
               x + h * 0.09, top + h * 0.09, x + w - h * 0.09, top + h * 0.58, cx, top + h * 0.88, x + h * 0.09,
               top + h * 0.58, ' '.join(star)))


def big():
    return svg('<clipPath id="card"><rect width="512" height="512" rx="96"/></clipPath><g clip-path="url(#card)">'
               '<rect width="512" height="512" fill="url(#nav)"/>'
               '<rect x="0" y="0" width="256" height="26" fill="#ff3b3b"/><rect x="256" y="0" width="256" height="26" fill="#3d7bff"/></g>'
               + shield(256, 70, 250) +
               '<text x="256" y="420" font-family="%s" font-weight="700" font-size="104" fill="#fff" '
               'text-anchor="middle" letter-spacing="6">LPDFR</text>'
               '<text x="256" y="466" font-family="%s" font-size="28" fill="#9fb6e8" text-anchor="middle" '
               'letter-spacing="3">LEONIDA POLICE</text>' % (FONT, FONT))


def badge(color, glyph):
    return svg('<circle cx="256" cy="256" r="250" fill="%s"/><circle cx="256" cy="256" r="226" fill="none" '
               'stroke="#fff" stroke-opacity="0.35" stroke-width="12"/>%s' % (color, glyph))


W = 'fill="none" stroke="#fff" stroke-width="34" stroke-linecap="round" stroke-linejoin="round"'
PICTURES = {
    'lpdfr': big(),
    # off duty: the gold shield alone
    'badge': badge('#0b1a38', shield(256, 96, 330).replace('stroke-width="6.6"', 'stroke-width="0"')),
    # patrol: a light bar (red, blue)
    'patrol': badge('#2d63d8', '<rect x="106" y="206" width="150" height="100" rx="26" fill="#ff4a4a"/>'
                    '<rect x="256" y="206" width="150" height="100" rx="26" fill="#9cc2ff"/>'
                    '<rect x="106" y="206" width="300" height="100" rx="26" fill="none" stroke="#fff" stroke-width="18"/>'),
    # a call: a radio with its signal
    'call': badge('#2fbf71', '<rect x="186" y="170" width="140" height="230" rx="26" fill="#fff"/>'
                  '<rect x="214" y="206" width="84" height="64" rx="10" fill="#2fbf71"/>'
                  '<path d="M228 170 V110" %s/><path d="M352 160 a90 90 0 0 1 0 120" %s/>' % (W, W)),
    # on scene: a map pin
    'scene': badge('#3d7bff', '<path d="M256 412 C206 340 156 290 156 226 a100 100 0 0 1 200 0 C356 290 306 340 256 412 Z" '
                   'fill="#fff"/><circle cx="256" cy="228" r="40" fill="#3d7bff"/>'),
    # pursuit: a siren
    'pursuit': badge('#e03a3a', '<path d="M166 360 V270 a90 90 0 0 1 180 0 V360 Z" fill="#fff"/>'
                     '<rect x="136" y="356" width="240" height="44" rx="12" fill="#fff"/>'
                     '<path d="M256 120 V146 M140 170 L158 188 M372 170 L354 188" %s/>' % W),
    # traffic stop: a car
    'stop': badge('#e8a23a', '<path d="M140 320 L170 230 Q178 210 200 210 H312 Q334 210 342 230 L372 320 Z" fill="#fff"/>'
                  '<rect x="120" y="300" width="272" height="70" rx="20" fill="#fff"/>'
                  '<circle cx="180" cy="372" r="30" fill="#0b1a38"/><circle cx="332" cy="372" r="30" fill="#0b1a38"/>'
                  '<path d="M196 300 L212 244 H300 L316 300 Z" fill="#e8a23a"/>'),
    # custody: handcuffs
    'custody': badge('#7a4fd0', '<circle cx="186" cy="296" r="70" %s/><circle cx="326" cy="296" r="70" %s/>'
                     '<path d="M226 200 Q256 170 286 200" %s/>' % (W, W, W)),
}

if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else 'docs/discord'
    os.makedirs(out, exist_ok=True)
    for name, body in PICTURES.items():
        with open(os.path.join(out, name + '.svg'), 'w', encoding='utf-8') as f:
            f.write(body)
    print('wrote', len(PICTURES), 'pictures to', out)
