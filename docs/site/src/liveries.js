// The patrol car's paint, department by department. Every stripe, badge and letter here is drawn by us, after what each department's cars
// look like in the game: nothing on it is a game file.
//
// The picture is 2048 x 2560: the left side, the right side, the top, then the back and the front next to each other. All sizes are
// metres on the car: x ahead of its middle, z above the road, and across the back and the top.
import WORDS from "./words.js";

export const WIDE = 2048, HIGH = 2560;
const U = 2048 / 5.36, X0 = 2.54, SIDE = 611, TOP = 1222, BACK = 1986;
const WHITE = "#d7d7d7", BLACK = "#0d0d0d", INK = "#1e1e1e", TAN = "#b5a879";
const paths = {}, path = d => paths[d] ||= new Path2D(d);

// a smooth line through points
function through(p, first) {
  let d = (first ? "M" : "L") + p[0].join(" ");
  for (let i = 0; i < p.length - 1; i++) { const a = p[i - 1] || p[i], b = p[i], c = p[i + 1], e = p[i + 2] || c; d += `C${b[0] + (c[0] - a[0]) / 6} ${b[1] + (c[1] - a[1]) / 6} ${c[0] - (e[0] - b[0]) / 6} ${c[1] - (e[1] - b[1]) / 6} ${c[0]} ${c[1]}`; }
  return d;
}
const band = (top, bottom) => through(top, true) + through(bottom, false) + "Z";
const poly = p => "M" + p.map(q => q.join(" ")).join("L") + "Z";

// A word fitted into left, top, right, bottom (picture dots)
function fitWord(c, name, l, t, r, b, color, o = {}) {
  const [x, y, w, h, d] = WORDS[name], sx = (r - l) / w, sy = (b - t) / h, p = path(d); c.save(); c.translate(l, t); c.scale(sx, sy); c.translate(-x, -y); if (o.slant) c.transform(1, 0, -o.slant * sy / sx, 1, o.slant * sy / sx * (y + h / 2), 0);
  if (o.shade) { c.save(); c.translate(o.shade[0] / sx, o.shade[1] / sy); c.fillStyle = c.strokeStyle = o.shade[2]; if (o.shade[3]) { c.lineWidth = o.shade[3] * 2 / sy; c.stroke(p); } c.fill(p); c.restore(); }
  for (const [col, wide] of o.line || []) { c.strokeStyle = col; c.lineWidth = wide * 2 / sy; c.stroke(p); }
  if (Array.isArray(color)) { const g = c.createLinearGradient(0, y, 0, y + h); color.forEach((q, i) => g.addColorStop(i / (color.length - 1), q)); c.fillStyle = g; } else c.fillStyle = color;
  c.fill(p); c.restore();
}

export function paintCar(c, key) {
  const D = CARS[key] || CARS.vcpd, fit = (...a) => fitWord(c, ...a); c.save(); c.setTransform(1, 0, 0, 1, 0, 0); c.fillStyle = D.body; c.fillRect(0, 0, WIDE, HIGH); c.lineJoin = "round"; c.textAlign = "center"; c.textBaseline = "alphabetic";

  const badge = (kind, x, y, size, o) => { c.save(); c.translate(x, y); c.scale(size / 200, size / 200); BADGE[kind](c, o || {}); c.restore(); };

  // the two sides
  for (const right of [false, true]) {
    const top = right ? SIDE : 0, X = m => right ? (m - X0) * U + WIDE : (X0 - m) * U, Z = z => (1.80 - z) * U + top; c.save(); c.beginPath(); c.rect(0, top, WIDE, SIDE); c.clip();
    const S = {
      right, X, Z, c,
      poly(p, color) { c.fillStyle = color; c.beginPath(); p.forEach(([x, z], i) => i ? c.lineTo(X(x), Z(z)) : c.moveTo(X(x), Z(z))); c.fill(); },
      word(name, x, z, w, h, color, o) { fit(name, X(x) - w * U / 2, Z(z) - h * U / 2, X(x) + w * U / 2, Z(z) + h * U / 2, color, o); },
      badge(kind, x, z, size, o) { badge(kind, X(x), Z(z), size * U, o); },
      // a frame of its own: vw by vh dots, w metres wide, its middle at x, z; the front of the car is on its left. tall: squeezed in height; tilt: rising to the back
      frame(vw, vh, w, x, z, fn, { tall = 1, tilt = 0 } = {}) {
        const k = w * U / vw, px = u => X(x + w / 2 - u * w / vw), py = v => Z(z) + (v - vh / 2) * k * tall; c.save(); c.translate(X(x), Z(z)); c.rotate(right ? tilt : -tilt); c.translate(-X(x), -Z(z));
        fn({ fill(d, color) { c.save(); c.translate(px(0), py(0)); c.scale(right ? -k : k, k * tall); c.fillStyle = color; c.fill(path(d)); c.restore(); },
          word(name, l, t, r, b, color, o = {}) { const p = px(l), q = px(r), s = { ...o }; if (o.line) s.line = o.line.map(([a, e]) => [a, e * k]); if (o.shade) s.shade = [o.shade[0] * k, o.shade[1] * k, o.shade[2], (o.shade[3] || 0) * k]; fit(name, Math.min(p, q), py(t), Math.max(p, q), py(b), color, s); },
          badge(kind, u, v, size, o) { badge(kind, px(u), py(v), size * k, o); } }); c.restore();
      },
    };
    D.side(S);
    // the gaps between the panels
    c.strokeStyle = "rgba(0,0,0,.72)"; c.lineWidth = 3; const line = (p, closed) => { c.beginPath(); p.forEach(([x, z], i) => i ? c.lineTo(X(x), Z(z)) : c.moveTo(X(x), Z(z))); if (closed) c.closePath(); c.stroke(); };
    line([[.80, 1.26], [.915, 1.16], [.94, 1.02], [.935, .60], [.86, .40], [.80, .385], [-.24, .385], [-.24, .80], [-.285, 1.24]]); line([[-.24, .385], [-.965, .385], [-1.0, .52]]); line([[-1.42, .86], [-1.42, 1.05], [-1.385, 1.24]]);
    line([[2.22, .90], [1.86, .86], [1.70, .77]]); line([[-1.93, .70], [-2.12, .76], [-2.5, .78]]); line([[.62, 1.30], [1.05, 1.235], [1.6, 1.21], [2.1, 1.12]]);
    if (!right) { c.beginPath(); c.roundRect(X(-1.80) - 30, Z(1.02) - 30, 60, 60, 12); c.stroke(); }
    c.restore();
  }

  // the top: seen from above, the front on the left, the car's left side down
  { const T = (x, y) => [(X0 - x) * U, 1604 + y * U]; c.save(); c.beginPath(); c.rect(0, TOP, WIDE, BACK - TOP); c.clip();
    const area = (p, color) => { c.fillStyle = color; c.beginPath(); p.forEach((q, i) => c[i ? "lineTo" : "moveTo"](...T(...q))); c.fill(); };
    if (D.roof) { const f = D.hood ? .95 : .42; area([[f, 1.05], [-2.13, 1.05], [-2.13, -1.05], [f, -1.05]], D.roof); if (D.hood) area([[-2.1, .74], [-2.9, .76], [-2.9, -.76], [-2.1, -.74]], D.roof); } if (D.hood) area([[2.6, .815], [1.0, .86], [1.0, -.86], [2.6, -.815]], D.hood);
    c.strokeStyle = "rgba(0,0,0,.6)"; c.lineWidth = 3; for (const s of [1, -1]) { c.beginPath(); [[2.30, .74 * s], [1.9, .815 * s], [1.05, .865 * s]].forEach((q, i) => c[i ? "lineTo" : "moveTo"](...T(...q))); c.stroke(); }
    c.beginPath(); c.moveTo(...T(2.30, .74)); c.lineTo(...T(2.30, -.74)); c.stroke();
    // lettering on the bonnet, to be read from the front
    if (D.bonnet) { const [u, v] = T(1.72, 0); c.translate(u, v); c.rotate(Math.PI / 2); D.bonnet((name, w, h, color, o) => fit(name, -w * U / 2, -h * U / 2, w * U / 2, h * U / 2, color, o)); } c.restore(); }

  // the back, as seen from behind, and the front
  for (const front of [false, true]) {
    const X = r => (front ? 1146 : 382) + r * U, Z = z => BACK + (1.70 - z) * U; c.save(); c.beginPath(); c.rect(front ? 764 : 0, BACK, 764, HIGH - BACK); c.clip();
    const S = { X, Z, c, fill(l, b, r, t, color) { c.fillStyle = color; c.fillRect(X(l), Z(t), (r - l) * U, (t - b) * U); }, word(name, r, z, w, h, color, o) { fit(name, X(r) - w * U / 2, Z(z) - h * U / 2, X(r) + w * U / 2, Z(z) + h * U / 2, color, o); }, badge(kind, r, z, size, o) { badge(kind, X(r), Z(z), size * U, o); } };
    if (front) { if (D.hood) S.fill(-1, 1.10, 1, 1.4, D.hood); D.front?.(S); }
    else { D.back?.(S); c.strokeStyle = "rgba(0,0,0,.72)"; c.lineWidth = 3; c.beginPath(); [[-.765, 1.24], [-.75, .92], [-.70, .74], [-.62, .715], [.62, .715], [.70, .74], [.75, .92], [.765, 1.24]].forEach(([r, z], i) => c[i ? "lineTo" : "moveTo"](X(r), Z(z))); c.stroke(); }
    c.restore();
  }
  c.restore();
}

// Lettering on the back window, for the two sheriffs that have it: true if there is any
export function paintWindow(c, key) { const [name, color] = CARS[key]?.window || [], { width: w, height: h } = c.canvas; c.clearRect(0, 0, w, h); if (name) fitWord(c, name, 6, 6, w - 6, h - 6, color); return !!name; }

// ---- badges: each about 200 across, round 0, 0 ----
const disc = (c, r, color) => { c.fillStyle = color; c.beginPath(); c.arc(0, 0, r, 0, 7); c.fill(); }, hoop = (c, r, w, color) => { c.strokeStyle = color; c.lineWidth = w; c.beginPath(); c.arc(0, 0, r, 0, 7); c.stroke(); };
function round(c, text, r, size, color, low) { // letters round a circle, along the top or along the bottom
  c.save(); c.font = `700 ${size}px Barlow, Arial, sans-serif`; c.fillStyle = color; c.textBaseline = "middle"; const ws = [...text].map(t => c.measureText(t).width + size * .10), all = ws.reduce((a, b) => a + b, 0) / r; let a = low ? all / 2 : -all / 2;
  [...text].forEach((t, i) => { const w = ws[i] / r, m = low ? a - w / 2 : a + w / 2; c.save(); c.rotate(low ? m + 0 : m); c.translate(0, low ? r : -r); if (low) c.rotate(0); c.fillText(t, 0, 0); c.restore(); a += low ? -w : w; }); c.restore();
}
function burst(c, n, R, r, color) { c.fillStyle = color; c.beginPath(); for (let i = 0; i < n * 2; i++) { const a = Math.PI * i / n - Math.PI / 2, q = i % 2 ? r : R; c.lineTo(Math.cos(a) * q, Math.sin(a) * q); } c.closePath(); c.fill(); }
function palm(c, x, y, s, trunk, leaf) { c.save(); c.translate(x, y); c.scale(s, s); c.strokeStyle = trunk; c.lineWidth = 7; c.lineCap = "round"; c.beginPath(); c.moveTo(2, 40); c.quadraticCurveTo(-5, 10, 0, -18); c.stroke(); c.strokeStyle = leaf; c.lineWidth = 7; for (const [a, b, e, f] of [[-20, -36, -34, -14], [-12, -44, -30, -32], [14, -44, 32, -30], [20, -36, 34, -12], [-10, -22, -20, 0], [12, -22, 20, 2]]) { c.beginPath(); c.moveTo(0, -20); c.quadraticCurveTo(a, b, e, f); c.stroke(); } c.restore(); }
function scene(c, r) { // the state's picture: sun, sea, sand and a palm
  c.save(); c.beginPath(); c.arc(0, 0, r, 0, 7); c.clip(); c.fillStyle = "#ffe14a"; c.fillRect(-r, -r, 2 * r, 2 * r); c.fillStyle = "#fff6c8"; for (let i = 0; i < 9; i++) { c.save(); c.rotate(-1.5 + i * .37); c.fillRect(-r * .04, -r * 1.2, r * .08, r * 1.2); c.restore(); } c.fillStyle = "#3fa9d8"; c.fillRect(-r, r * .05, 2 * r, r * .5); c.fillStyle = "#e8b06a"; c.beginPath(); c.ellipse(r * .2, r * .75, r * 1.1, r * .42, 0, 0, 7); c.fill(); c.fillStyle = "#d3221f"; c.fillRect(-r * .28, -r * .28, r * .20, r * .72); palm(c, r * .38, r * .18, r / 62, "#6a4a1e", "#0f7a3e"); c.fillStyle = "#0c6a3c"; c.beginPath(); c.arc(-r * .5, r * .75, r * .34, 0, 7); c.fill(); c.restore(); }
function shield(c, w, h, color) { c.fillStyle = color; c.beginPath(); c.moveTo(0, -h); c.bezierCurveTo(w * .5, -h * .82, w * .8, -h * .95, w, -h * .80); c.bezierCurveTo(w * 1.02, h * .15, w * .72, h * .70, 0, h); c.bezierCurveTo(-w * .72, h * .70, -w * 1.02, h * .15, -w, -h * .80); c.bezierCurveTo(-w * .8, -h * .95, -w * .5, -h * .82, 0, -h); c.fill(); }
function oval(c, w, h, color) { // an officer's badge: a tall oval with a crest on top
  c.fillStyle = color; c.beginPath(); c.moveTo(0, -h); c.bezierCurveTo(w * .28, -h * .98, w * .42, -h * .80, w * .72, -h * .76); c.bezierCurveTo(w * 1.12, -h * .40, w * 1.12, h * .34, w * .60, h * .74); c.bezierCurveTo(w * .36, h * .84, w * .2, h * .92, 0, h); c.bezierCurveTo(-w * .2, h * .92, -w * .36, h * .84, -w * .60, h * .74); c.bezierCurveTo(-w * 1.12, h * .34, -w * 1.12, -h * .40, -w * .72, -h * .76); c.bezierCurveTo(-w * .42, -h * .80, -w * .28, -h * .98, 0, -h); c.fill(); }
const plaque = (c, y, w, h, color, text, size, ink) => { c.fillStyle = color; c.beginPath(); c.roundRect(-w / 2, y - h / 2, w, h, h * .3); c.fill(); c.font = `700 ${size}px Barlow, Arial, sans-serif`; c.fillStyle = ink; c.textBaseline = "middle"; c.fillText(text, 0, y + size * .06); };
const officer = (gold, dark, a, b, picture) => c => { oval(c, 74, 104, dark); oval(c, 70, 100, gold); c.strokeStyle = dark; c.lineWidth = 2.4; for (let i = 0; i < 36; i++) { const q = i / 36 * Math.PI * 2; c.beginPath(); c.moveTo(Math.cos(q) * 38, 22 + Math.sin(q) * 38); c.lineTo(Math.cos(q) * 62, 14 + Math.sin(q) * 74); c.stroke(); } c.beginPath(); c.moveTo(-26, -78); c.quadraticCurveTo(0, -98, 26, -78); c.stroke(); plaque(c, -58, 112, 21, gold, a, 15, dark); c.strokeRect(-56, -68, 112, 21); plaque(c, -33, 104, 20, gold, b, 14, dark); c.strokeRect(-52, -43, 104, 20); c.save(); c.translate(0, 22); disc(c, 38, dark); disc(c, 35, gold); if (picture) scene(c, 27); else { hoop(c, 27, 2, dark); palm(c, 0, 2, .55, dark, dark); } c.restore(); };
function star(c, gold, dark, name, o) { // five points with balls on them
  const P = [0, 1, 2, 3, 4].map(i => [Math.sin(i * Math.PI * .4), -Math.cos(i * Math.PI * .4)]); if (o.edge) { c.strokeStyle = o.edge; c.lineWidth = o.wide || 14; burst5(c, 92, 40); c.stroke(); for (const p of P) { c.fillStyle = o.edge; c.beginPath(); c.arc(p[0] * 92, p[1] * 92, 16, 0, 7); c.fill(); } }
  c.fillStyle = dark; burst5(c, 97, 42); c.fill(); c.fillStyle = gold; burst5(c, 90, 38); c.fill(); c.strokeStyle = dark; c.lineWidth = 2.2; for (const p of P) { c.beginPath(); c.moveTo(p[0] * 44, p[1] * 44); c.lineTo(p[0] * 84, p[1] * 84); c.stroke(); for (let k = 0; k < 4; k++) for (const s of [1, -1]) { const q = 50 + k * 8; c.beginPath(); c.moveTo(p[0] * q, p[1] * q); c.lineTo(p[0] * (q + 6) - p[1] * s * (9 - k * 1.6), p[1] * (q + 6) + p[0] * s * (9 - k * 1.6)); c.stroke(); } c.fillStyle = dark; c.beginPath(); c.arc(p[0] * 92, p[1] * 92, 11, 0, 7); c.fill(); c.fillStyle = gold; c.beginPath(); c.arc(p[0] * 92, p[1] * 92, 8.6, 0, 7); c.fill(); }
  disc(c, 48, dark); disc(c, 45.5, o.plain ? gold : "#f1e6c4"); round(c, name, 37.5, 11, dark); round(c, "SHERIFF", 37.5, 11, dark, true); if (o.plain) { hoop(c, 29, 2, dark); palm(c, 0, 2, .5, dark, dark); } else { disc(c, 30, dark); scene(c, 28.5); } }
function burst5(c, R, r) { c.beginPath(); for (let i = 0; i < 10; i++) { const a = Math.PI * i / 5 - Math.PI / 2, q = i % 2 ? r : R; c.lineTo(Math.cos(a) * q, Math.sin(a) * q); } c.closePath(); }

const BADGE = {
  vcpd(c) { const B = "#003cd7"; disc(c, 100, B); hoop(c, 95, 4, WHITE); round(c, "VICE CITY", 76, 25, WHITE); round(c, "POLICE DEPT", 76, 25, WHITE, true); for (const s of [-1, 1]) { c.save(); c.translate(76 * s, -10); c.scale(.10, .10); c.fillStyle = WHITE; burst5(c, 96, 40); c.fill(); c.restore(); } hoop(c, 58, 3, WHITE); hoop(c, 52, 1.6, WHITE); hoop(c, 40, 1.6, WHITE); palm(c, 0, 4, .74, WHITE, WHITE); },
  approved(c) { c.fillStyle = "#c98f35"; c.beginPath(); c.moveTo(-78, 96); c.lineTo(-78, -50); c.quadraticCurveTo(0, -140, 78, -50); c.lineTo(78, 96); c.closePath(); c.fill(); c.fillStyle = "#2f3192"; c.beginPath(); c.moveTo(-71, 89); c.lineTo(-71, -46); c.quadraticCurveTo(0, -128, 71, -46); c.lineTo(71, 89); c.closePath(); c.fill(); c.fillStyle = "#e0a040"; c.beginPath(); c.moveTo(0, -62); c.quadraticCurveTo(14, -58, 10, -36); c.quadraticCurveTo(46, -44, 60, -20); c.quadraticCurveTo(48, 30, 16, 36); c.lineTo(20, 60); c.lineTo(-20, 60); c.lineTo(-16, 36); c.quadraticCurveTo(-48, 30, -60, -20); c.quadraticCurveTo(-46, -44, -10, -36); c.quadraticCurveTo(-14, -58, 0, -62); c.fill(); },
  flag(c, o) { const w = 200, h = 108; c.save(); if (o.flip) c.scale(-1, 1); c.translate(-w / 2, -h / 2); for (let i = 0; i < 13; i++) { c.fillStyle = i % 2 ? "#f4f4f4" : "#d2282e"; c.fillRect(0, i * h / 13, w, h / 13 + .3); } c.fillStyle = "#39439b"; c.fillRect(0, 0, 90, h * 7 / 13); c.fillStyle = "#fff"; for (let j = 0; j < 9; j++) for (let i = 0; i < (j % 2 ? 5 : 6); i++) c.fillRect(6 + i * 15 + (j % 2 ? 7.5 : 0), 4 + j * 6, 3.4, 3.4); c.restore(); },
  dale: officer("#d7a53a", INK, "VICE-DALE", "POLICE DEPT"),
  gellhorn: officer("#c9ccd1", "#1f1f1f", "PORT GELLHORN", "POLICE", true),
  lento(c) { disc(c, 100, "#c98f2a"); disc(c, 97, "#fff"); hoop(c, 93, 3, "#0f2f63"); round(c, "STATE OF LEONIDA", 81, 17, "#0f2f63"); round(c, "KEY LENTO POLICE", 81, 17, "#0f2f63", true); disc(c, 66, "#c98f2a"); disc(c, 63, "#12315f"); c.save(); c.translate(0, 2); shield(c, 38, 48, "#e8edf4"); shield(c, 33, 42, "#12315f"); plaque(c, -20, 60, 15, "#e8edf4", "POLICE", 13, "#12315f"); c.translate(0, 12); scene(c, 17); c.restore(); },
  leonard(c, o) { star(c, "#d9b45a", "#241c0c", "LEONARD COUNTY", o); }, kelly(c, o) { star(c, "#d9b45a", "#241c0c", "KELLY COUNTY", o); }, mariana(c, o) { star(c, "#d9b45a", "#241c0c", "MARIANA COUNTY", o); },
  lummox(c) { const G = "#c7a34b", K = "#3d3d3d"; disc(c, 100, K); disc(c, 95, G); round(c, "OFFICE OF THE SHERIFF", 85, 16, K); disc(c, 75, K); c.save(); c.scale(.76, .76); star(c, G, K, "LUMMOX COUNTY", { plain: 1 }); c.restore(); c.strokeStyle = K; c.lineWidth = 3; for (const s of [1, -1]) for (let i = 0; i < 6; i++) { const a = Math.PI / 2 + s * (.28 + i * .15); c.beginPath(); c.moveTo(Math.cos(a) * 79, Math.sin(a) * 79); c.lineTo(Math.cos(a + s * .08) * 92, Math.sin(a + s * .08) * 92); c.stroke(); } },
  lumstar(c) { star(c, "#c6a24a", "#414042", "LUMMOX COUNTY", { plain: 1 }); },
  lhp(c) { disc(c, 100, "#10131f"); disc(c, 97, "#2f3f8f"); hoop(c, 95, 3, "#e8a92c"); round(c, "LEONIDA", 78, 27, "#f0b030"); round(c, "HIGHWAY PATROL", 78, 23, "#f0b030", true); hoop(c, 60, 4, "#e8a92c"); disc(c, 58, "#7ecf86"); c.save(); c.rotate(-.05); c.fillStyle = "#f6efe2"; c.fillRect(-44, -27, 88, 54); c.fillStyle = "#c81414"; c.fillRect(-44, -27, 21, 54); c.fillRect(23, -27, 21, 54); scene(c, 17); c.restore(); },
  capri(c) { const s = (w, h, q) => { c.fillStyle = q; c.beginPath(); c.moveTo(-w, -h * .92); c.quadraticCurveTo(0, -h * 1.06, w, -h * .92); c.bezierCurveTo(w * 1.02, h * .1, w * .8, h * .62, 0, h); c.bezierCurveTo(-w * .8, h * .62, -w * 1.02, h * .1, -w, -h * .92); c.fill(); }; s(76, 100, INK); s(71, 94, WHITE); s(67, 89, INK); s(63, 85, WHITE); c.fillStyle = INK; c.fillRect(-63, -84, 126, 30); c.font = "700 27px Barlow, Arial, sans-serif"; c.textBaseline = "middle"; c.fillStyle = WHITE; c.fillText("POLICE", 0, -67); c.fillStyle = INK; c.font = "700 17px Barlow, Arial, sans-serif"; c.fillText("CAPRI", 0, -42); c.fillRect(-56, -29, 112, 5); c.fillRect(-46, 6, 58, 20); c.beginPath(); c.moveTo(-34, -24); c.lineTo(-44, 8); c.lineTo(-22, 8); c.fill(); c.fillRect(-50, 29, 100, 4); c.fillRect(-42, 36, 84, 3); c.fillRect(34, -10, 4, 36); c.beginPath(); c.arc(36, -10, 7, 0, 7); c.fill(); for (const x of [-16, 0, 16]) { c.save(); c.translate(x, 54); c.scale(.06, .06); burst5(c, 96, 40); c.fill(); c.restore(); } },
  belville(c) { const G = "#1f5646"; disc(c, 100, WHITE); disc(c, 95, G); hoop(c, 88, 1.8, WHITE); round(c, "PROTECT", 75, 18, WHITE); for (const [t, a] of [["ORDER", 2.25], ["SERVE", -2.25]]) { c.save(); c.rotate(a); round(c, t, 75, 18, WHITE); c.restore(); } hoop(c, 60, 1.8, WHITE); c.save(); shield(c, 42, 52, WHITE); shield(c, 38, 48, G); c.fillStyle = WHITE; c.font = "700 19px Barlow, Arial, sans-serif"; c.textBaseline = "middle"; c.fillText("POLICE", 0, -24); c.translate(0, 14); hoop(c, 24, 2, WHITE); palm(c, -6, 0, .38, WHITE, WHITE); palm(c, 9, 4, .30, WHITE, WHITE); c.restore(); },
  sands(c) { const G = "#c9a655", B = "#1a4f8c"; burst(c, 8, 100, 80, "#a37a2a"); burst(c, 40, 92, 74, G); burst(c, 8, 97, 78, "rgba(201,166,85,.9)"); disc(c, 66, "#a37a2a"); disc(c, 64, G); round(c, "WANING SANDS", 53, 14, B); round(c, "POLICE DEPARTMENT", 53, 12, B, true); disc(c, 42, B); disc(c, 27, G); c.save(); c.beginPath(); c.arc(0, 0, 27, 0, 7); c.clip(); c.fillStyle = "#8a6420"; c.beginPath(); c.ellipse(-4, 24, 34, 16, .3, 0, 7); c.fill(); palm(c, -9, -1, .42, "#7a5618", "#7a5618"); palm(c, 10, 4, .42, "#7a5618", "#7a5618"); c.restore(); },
  hamlet(c) { disc(c, 97, "#f4b62e"); disc(c, 93, "#fff"); round(c, "CITY OF HAMLET, LEONIDA", 82, 18, "#16161a"); round(c, "1916", 82, 18, "#16161a", true); disc(c, 67, "#f4b62e"); c.save(); c.beginPath(); c.arc(0, 0, 64, 0, 7); c.clip(); c.fillStyle = "#6bb6df"; c.fillRect(-64, -64, 128, 128); c.fillStyle = "#ffe14a"; for (let i = 0; i < 9; i++) { c.save(); c.translate(0, 4); c.rotate(-1.5 + i * .375); c.beginPath(); c.moveTo(0, 0); c.lineTo(-9, -90); c.lineTo(9, -90); c.fill(); c.restore(); } c.fillStyle = "#ffb327"; c.beginPath(); c.arc(0, 2, 32, 0, 7); c.fill(); c.fillStyle = "#4cab12"; c.fillRect(-64, 14, 128, 60); c.fillStyle = "#2f7a0c"; for (let i = -3; i < 4; i++) { c.beginPath(); c.moveTo(i * 6 - 2, 14); c.lineTo(i * 6 + 2, 14); c.lineTo(i * 24 + 9, 70); c.lineTo(i * 24 - 9, 70); c.fill(); } palm(c, -38, -8, .8, "#6a4a1e", "#1f7a1a"); palm(c, 38, -8, .8, "#6a4a1e", "#1f7a1a"); c.restore();
    c.save(); c.lineCap = "butt"; for (const [q, w] of [["#f4b62e", 40], ["#fff", 34]]) { c.strokeStyle = q; c.lineWidth = w; c.beginPath(); c.arc(0, 0, 112, -Math.PI / 2 - .74, -Math.PI / 2 + .74); c.stroke(); } round(c, "POLICE", 111, 30, "#2b3990"); c.restore(); },
  watson(c) { const B = "#16306a"; shield(c, 74, 100, B); shield(c, 68, 93, "#f1f3f7"); shield(c, 62, 85, B); plaque(c, -56, 96, 18, "#f1f3f7", "WATSON BAY", 14, B); plaque(c, -28, 104, 24, "#f1f3f7", "POLICE", 21, B); c.save(); c.translate(0, 26); disc(c, 36, "#f1f3f7"); disc(c, 33, "#e2b13c"); scene(c, 27); c.restore(); },
};

// ---- the departments ----
const DOORS = [[.94, 1.02], [.935, .60], [.86, .39], [-.965, .39], [-1.02, .52], [-1.09, .66], [-1.22, .80], [-1.42, .866], [-1.42, 1.05], [-1.385, 1.245], [.80, 1.245], [.915, 1.16]];
const inDoors = (S, fn) => { const { c, X, Z } = S; c.save(); c.beginPath(); DOORS.forEach(([x, z], i) => i ? c.lineTo(X(x), Z(z)) : c.moveTo(X(x), Z(z))); c.clip(); fn(); c.restore(); };

const CARS = {
  vcpd: { body: WHITE,
    side(S) { const B = "#003cd7"; S.frame(1900, 237.5, 4.17, -.20, .95, f => {
        f.fill(band([[69, 64], [285, 50], [570, 39], [760, 34], [1140, 26], [1497, 21]], [[1497, 55], [1140, 60], [760, 67], [380, 81], [190, 90], [27, 101]]), B); f.fill(band([[14, 113], [190, 100], [380, 92], [700, 79], [1140, 71], [1497, 66]], [[1497, 74], [1140, 79], [760, 87], [285, 105], [7, 119]]), B);
        f.fill(poly([[1793, 19], [1845, 19], [1876, 52], [1793, 54]]) + poly([[1793, 64], [1888, 63], [1893, 71], [1793, 73]]), B); f.word("vcpd_side", 1518, 18, 1773, 75, B); f.badge("vcpd", 628, 124, 178); });
      S.badge("approved", .885, .90, .11); },
    back(S) { S.word("vcpd_back", 0, .860, .56, .038, "#003cd7"); S.badge("flag", .59, 1.02, .15); for (const x of [-.565, -.19, .19, .565]) S.fill(x - .125, .655, x + .125, .688, "#d70000"); } },

  dale: { body: WHITE,
    side(S) { const G = "#006837", Y = "#d7a53a"; S.frame(1900, 237.5, 4.19, -.20, .97, f => {
        f.fill(band([[88, 76], [500, 68], [950, 61], [1400, 57], [1840, 55]], [[1850, 66], [1400, 68], [950, 73], [500, 80], [74, 88]]), Y); f.fill(band([[52, 104], [500, 95], [950, 88], [1400, 82], [1861, 79]], [[1895, 115], [1400, 119], [950, 125], [500, 133], [9, 143]]), G);
        f.word("dale", 996, 31, 1161, 54, G); f.word("e911", 1555, 27, 1798, 50, G); f.word("dale_police", 960, 143, 1201, 209, G, { line: [[Y, 4]] }); });
      S.badge("dale", .37, .875, .50); S.badge("approved", 1.06, .84, .11); },
    back(S) { S.fill(-.755, .765, .755, .845, "#006837"); S.fill(-.72, .725, .72, .746, "#d7a53a"); S.word("dale_back", 0, .806, 1.06, .054, "#d7a53a"); S.badge("flag", -.59, 1.02, .15); } },

  lento: { body: WHITE,
    side(S) { const B = "#2b3990", O = "#efa436"; S.frame(1900, 475, 4.11, -.60, .862, f => {
        f.fill("M197 329L858 329C820 338 790 342 740 343L205 343Z", O); f.fill("M1270 138L1896 138L1896 152L1205 152C1222 144 1240 139 1270 138Z", O);
        f.fill("M205 343L740 343C850 341 950 318 1010 237C1040 196 1060 150 1100 122C1140 96 1190 92 1290 92L1896 92L1896 137L1290 137C1235 139 1200 150 1180 176L1140 237L1085 318C1050 362 1000 384 900 384L221 384Z", B);
        // the dolphin leaping out of it
        f.fill("M1206 196C1190 182 1165 172 1138 173C1120 174 1112 177 1100 184C1088 184 1072 183 1058 181C1070 190 1070 198 1064 208C1044 234 1036 266 1041 296C1044 308 1048 316 1050 320C1046 326 1042 334 1041 341C1050 330 1058 322 1071 317C1062 315 1057 312 1054 308C1053 282 1062 258 1098 236C1112 228 1122 222 1132 214C1133 220 1131 226 1128 231C1142 226 1148 216 1154 206C1172 202 1190 200 1206 196Z", WHITE); });
      S.frame(1900, 475, 1.68, .05, .907, f => { const sun = "M452 233A132 132 0 1 1 188 233A132 132 0 1 1 452 233Z"; f.fill(sun, O); f.fill("M511 233A191 191 0 1 1 129 233A191 191 0 1 1 511 233ZM498 233A178 178 0 1 0 142 233A178 178 0 1 0 498 233Z", O); f.fill("M399 8L406 62L362 46ZM96 155L150 148L134 192ZM242 458L236 404L282 422Z", O);
        f.word("kl_police", 330, 184, 1766, 468, B); f.word("kl_police", 322, 161, 1758, 445, B, { line: [[WHITE, 9]] }); f.word("kl", 1226, 28, 1808, 113, B); });
      S.word("protect", -1.88, 1.127, .72, .080, WHITE); S.badge("lento", 1.04, 1.043, .15); },
    back(S) { S.word("kl_back", 0, 1.195, .86, .055, "#2b3990"); S.badge("flag", .59, 1.02, .15); } },

  leonard: { body: "#002622", window: ["sheriff_back", "#c19e48"],
    side(S) { const Y = "#c6a24a", D = "#002622"; inDoors(S, () => S.frame(1900, 475, 2.56, -.15, .872, f => {
        f.fill(poly([[0, 139], [1900, 139], [1900, 205], [0, 205]]), Y); f.fill("M0 215L1900 215C1800 232 1722 282 1668 358L0 358Z", "#0b463c");
        f.word("leonard", 520, 141, 1473, 203, "#050505", { line: [[D, 12], [Y, 4.5]] }); f.word("sheriff_i", 489, 217, 1473, 353, "#050505", { line: [[D, 15], [Y, 5.5]] }); f.badge("leonard", 365, 243, 262, { edge: D, wide: 12 }); }, { tilt: .012 })); } },

  kelly: { body: WHITE, window: ["sheriff_wide", "#c6a24a"],
    side(S) { const G = "#074238", Y = "#c6a24a"; S.frame(1624, 203, 4.23, -.615, .885, f => {
        f.fill("M67 5L1250 2C1370 3 1445 72 1500 130L1548 180L1432 181C1402 88 1315 24 1225 22L97 25Z", G); f.fill("M108 33L1225 29C1318 32 1398 100 1425 181L1361 181C1345 108 1290 46 1215 38L118 40Z", Y);
        f.word("kelly", 438, 75, 960, 116, "#080808", { line: [[Y, 3]] }); f.word("sheriff_i", 420, 123, 955, 199, "#080808", { line: [[Y, 3]] }); }, { tilt: .010 });
      S.badge("kelly", .66, .79, .39); } },

  lhp: { body: BLACK, roof: TAN,
    side(S) { const A = "#d79f00"; S.poly([[1.2, 1.655], [1.2, 1.9], [-2.9, 1.9], [-2.9, 1.655]], TAN); S.poly([[1.06, .15], [1.06, .515], [-1.06, .53], [-1.06, .15]], TAN);
      S.badge("lhp", .385, .94, .38); S.word("trooper", 1.27, 1.06, .68, .078, A); const s = S.right ? -1 : 1, { c, X, Z } = S; S.word("lhp", -1.955 - s * .09, 1.06, .36, .235, A);
      c.save(); c.translate(X(-1.955 + s * .205), Z(1.06)); c.strokeStyle = A; c.lineWidth = 15; for (let i = 0; i < 5; i++) { c.rotate(Math.PI * .4); c.beginPath(); c.moveTo(0, 0); c.lineTo(0, -29); c.stroke(); } c.restore(); },
    back(S) { S.fill(-1, 1.68, 1, 1.9, TAN); S.badge("lhp", -.585, 1.02, .14); S.badge("approved", .585, 1.02, .13); const { c, X, Z } = S, q = .068; // slanted tape, red and yellow, up to the handle
      for (const s of [-1, 1]) { c.save(); c.beginPath(); c.moveTo(X(s * .755), Z(.846)); c.lineTo(X(s * .125), Z(.846)); c.lineTo(X(s * .19), Z(.778)); c.lineTo(X(s * .755), Z(.778)); c.clip(); for (let i = 0; i < 14; i++) { c.fillStyle = i % 2 ? "#e21313" : "#ffb820"; const x = .02 + i * .058; c.beginPath(); c.moveTo(X(s * x), Z(.846)); c.lineTo(X(s * (x + .06)), Z(.846)); c.lineTo(X(s * (x + .06 + q)), Z(.778)); c.lineTo(X(s * (x + q)), Z(.778)); c.fill(); } c.restore(); } } },

  beach: { body: BLACK,
    side(S) { S.poly(DOORS, WHITE); inDoors(S, () => S.frame(1624, 203, 2.72, -.22, .84, f => {
        const { c } = S, g = c.createLinearGradient(0, 72, 0, 193); g.addColorStop(0, "#b4b4b4"); g.addColorStop(1, INK); f.fill(poly([[-100, 72], [454, 72], [454, 193], [-100, 193]]), g); f.fill(poly([[1171, 72], [1750, 72], [1750, 193], [1171, 193]]), g);
        f.word("vb_police", 473, 74, 1155, 192, ["#b4b4b4", INK], { line: [[INK, 3.2]] }); if (S.right) { f.word("vb1", 661, 8, 765, 51, INK); f.word("vb2", 472, 8, 654, 51, INK); } else { f.word("vb1", 472, 8, 576, 51, INK); f.word("vb2", 583, 8, 765, 51, INK); } }));
      S.word("vb_call", -1.98, 1.115, .44, .032, WHITE); S.word("n911", -1.98, 1.02, .30, .105, WHITE); S.badge("approved", 1.08, .98, .11); },
    back(S) { S.word("vb1", -.135, 1.20, .16, .045, WHITE); S.word("vb2", .095, 1.20, .27, .045, WHITE); S.word("vb_police", 0, .685, .44, .085, WHITE); S.word("vb_at", .58, .86, .26, .024, "#e2e2e2"); } },

  hamlet: { body: WHITE,
    side(S) { const B = "#005fe8", R = "#d61a1a"; S.frame(1900, 475, 3.30, -.02, .925, f => {
        f.fill(poly([[330, 231], [495, 65], [569, 65], [466, 188], [842, 188], [842, 231]]) + poly([[1411, 188], [1506, 188], [1506, 231], [1411, 231]]), R);
        for (let i = 0; i < 27; i++) for (let j = 0; j < 3; j++) if ((i + j) % 2) f.fill(poly([[1506 + i * 14.3, 188 + j * 14.3], [1520.5 + i * 14.3, 188 + j * 14.3], [1520.5 + i * 14.3, 202.5 + j * 14.3], [1506 + i * 14.3, 202.5 + j * 14.3]]), `rgba(214,26,26,${(1 - i / 27).toFixed(2)})`);
        f.fill(poly([[205, 245], [1660, 245], [1660, 384], [205, 384]]), B); f.badge("hamlet", 444, 314, 202); f.word("ham", 857, 182, 1390, 229, B, { shade: [4, 4, "#0a0a0a"] }); f.word("ham_police", 570, 267, 1388, 350, "#fff", { shade: [9, 7, "#0a0a0a"] }); });
      S.word("ham_unit", -1.94, 1.135, .58, .082, B); S.word("ham_ex", -1.94, 1.058, .54, .036, R); },
    back(S) { S.word("ham_back", 0, 1.20, .78, .062, "#005fe8", { shade: [2, 2, "#0a0a0a"], line: [["#fff", 1.4]] }); } },

  capri: { body: WHITE,
    side(S) { S.frame(1624, 406, 3.30, -.06, .835, f => {
        f.fill(band([[8, 137], [243, 114], [570, 88], [890, 67], [1137, 53], [1618, 37]], [[1618, 37], [1050, 83], [640, 137], [325, 193], [165, 232], [60, 268], [10, 292]]), INK);
        f.fill(band([[16, 307], [90, 267], [243, 222], [480, 172], [812, 122], [1285, 96]], [[1285, 96], [890, 137], [570, 187], [325, 247], [165, 292], [80, 337], [28, 369]]), INK); });
      S.frame(1624, 406, 2.26, -.12, .827, f => { f.badge("capri", 111, 153, 250); f.word("capri", 288, 70, 1588, 246, ["#b2b2b2", "#8a8a8a"], { line: [[WHITE, 26], [INK, 13]] }); f.word("capri_city", 537, 250, 1386, 352, WHITE, { shade: [15, 8, INK, 5], line: [[INK, 6]] }); });
      S.word("capri_ex", 1.46, 1.11, .70, .085, "#080808"); S.word("call911", -1.99, 1.09, .46, .060, INK); },
    back(S) { S.word("capri_city", 0, .680, .52, .085, "#c8c8c8", { shade: [5, 3, INK, 2], line: [[INK, 2]] }); S.badge("approved", .58, .87, .13); } },

  belville: { body: "#61815e", roof: WHITE, hood: WHITE, bonnet(word) { word("dale_police", 1.18, .33, "#1f5646"); },
    side(S) { S.poly([[1.6, 1.24], [.70, 1.24], [.13, 1.655], [-2.9, 1.655], [-2.9, 1.95], [1.6, 1.95]], WHITE); S.poly([[2.6, 1.10], [2.2, 1.13], [1.6, 1.215], [1.0, 1.25], [1.0, 1.4], [2.6, 1.4]], WHITE); S.frame(1900, 475, 3.72, -.74, .795, f => { const two = (a, b) => f.fill(a + b, WHITE);
        two(band([[7, 366], [500, 366], [900, 365], [965, 356], [1010, 322], [1190, 146], [1235, 118], [1290, 112], [1620, 96], [1750, 84], [1874, 67]], [[1876, 81], [1750, 98], [1620, 110], [1290, 126], [1240, 133], [1200, 158], [1020, 334], [970, 371], [900, 380], [500, 381], [7, 381]]),
          band([[25, 395], [500, 395], [920, 394], [985, 386], [1030, 352], [1210, 176], [1255, 148], [1310, 141], [1640, 125], [1770, 112], [1892, 96]], [[1894, 110], [1770, 127], [1640, 139], [1310, 155], [1260, 163], [1220, 188], [1040, 364], [990, 401], [920, 409], [500, 410], [25, 410]])); });
      S.badge("belville", -.62, .88, .40); S.word("belville", .28, .935, 1.22, .135, WHITE); S.word("bel_by", .28, .79, .50, .050, "#b9c6b6"); S.word("dial", -2.04, 1.0, .16, .05, WHITE); S.word("bel911", -2.04, .905, .17, .10, WHITE); },
    back(S) { S.fill(-.775, .70, .775, 1.9, WHITE); S.word("dale_police", 0, .86, .40, .045, "#1f5646"); S.word("belville", 0, .650, .56, .055, WHITE); } },

  sands: { body: WHITE,
    side(S) { const B = "#14579f"; S.frame(1900, 237.5, 4.66, -.14, .93, f => { const top = [[8, 127], [95, 100], [190, 83], [380, 66], [665, 55], [950, 44], [1330, 31], [1615, 22], [1750, 25], [1895, 41]];
        f.fill(through(top, true) + "L1886 50L1864 91" + through([[1864, 91], [1800, 68], [1710, 54], [1615, 50], [1330, 58], [950, 74], [665, 84], [520, 90], [420, 108], [360, 135], [310, 163]], false) + through([[310, 163], [285, 150], [235, 145], [190, 150], [120, 180], [80, 216]], false) + "C60 190 30 186 4 186Z", INK); f.fill(band(top, top.map(([a, b]) => [a, b + 11]).reverse()), B); });
      S.frame(1900, 475, 1.80, -.06, .872, f => { f.badge("sands", 153, 241, 282); f.word("ws", 612, 62, 1741, 136, "#080808"); f.word("ws_police", 372, 184, 1876, 402, "#144a86", { shade: [10, 11, "#050505", 3], line: [[ "#050505", 4]] }); });
      S.badge("flag", -2.36, 1.42, .16, { flip: S.right }); S.word("ws_call", -2.03, .985, .20, .058, B); S.word("ws_911", -2.03, .895, .22, .095, B); },
    back(S) { S.word("ws", 0, 1.20, .46, .036, INK); S.word("ws_back", 0, .680, .52, .085, "#14579f", { shade: [3, 3, INK, 1] }); } },

  ambrosia: { body: WHITE,
    side(S) { const N = "#212556", Y = "#f7c847", top = [[10, 198], [80, 150], [155, 118], [310, 80], [465, 60], [775, 40], [1085, 24], [1240, 19], [1395, 28], [1500, 38]], mid = [[1528, 82], [1395, 60], [1240, 45], [1085, 44], [930, 47], [775, 57], [542, 78], [465, 92], [387, 115], [310, 152], [232, 205], [165, 270], [118, 320]];
      S.frame(1549, 387, 3.90, -.58, .925, f => { f.fill(through(mid, true) + through([[163, 371], [190, 320], [232, 262], [310, 187], [387, 140], [465, 112], [542, 97], [775, 76], [1085, 56], [1240, 58], [1395, 76], [1543, 108]], false) + "Z", N); f.fill(band(top, mid), Y); f.fill(band(top, top.map(([a, b], i) => [a, b + (i ? 10 : 4)]).reverse()), N); }, { tall: .55 });
      S.frame(1549, 387, 1.52, -.07, .872, f => { f.word("amb", 884, 46, 1531, 105, N, { line: [["#e6e6e6", 7]] }); f.word("amb_police", 46, 122, 1522, 312, Y, { shade: [-7, 9, N, 9], line: [["#cfcfcf", 21], [N, 14], ["#cfcfcf", 3]] }); });
      S.word("amb_e", -2.03, .985, .43, .042, N); S.word("amb_911", -2.03, .920, .42, .055, N); },
    back(S) { S.word("amb_back", 0, .862, .74, .046, "#212556"); } },

  watson: { body: WHITE,
    side(S) { const { c } = S, g = c.createLinearGradient(0, 40, 0, 171); g.addColorStop(0, "#0a0a12"); g.addColorStop(.35, "#2a2942"); g.addColorStop(1, "#160b94"); S.frame(1549, 193.6, 4.50, -.55, .986, f => {
        f.fill(band([[1545, 18], [900, 18], [659, 19], [464, 29], [309, 47], [154, 82], [60, 125], [18, 160], [4, 186]], [[10, 186], [24, 162], [66, 130], [158, 88], [312, 53], [466, 35], [660, 25], [900, 24], [1545, 24]]), g);
        f.fill(through([[1545, 33], [900, 33], [619, 34], [464, 42], [309, 60], [154, 95], [69, 128], [16, 170]], true) + through([[229, 171], [309, 108], [399, 76], [489, 56], [589, 47], [900, 46], [1545, 46]], false) + "Z", g); }, { tall: .63 });
      S.word("wat", .15, .86, .84, .205, ["#1a1a26", "#2417c8", "#1400ff"], { shade: [4, 5, "#080808", 9], line: [["#080808", 9], ["#fff", 6], ["#1a18a0", 1.5]] }); S.word("wat_name", .25, .66, .62, .062, "#160b94"); },
    back(S) { S.word("wat", 0, .682, .44, .09, ["#1a1a26", "#1400ff"], { line: [["#080808", 5], ["#fff", 3]] }); S.badge("watson", .585, .98, .20); S.word("wat_name", 0, 1.20, .46, .042, "#160b94"); } },

  gellhorn: { body: WHITE,
    side(S) { const K = "#1f1f1f", B = "#1c75bb"; S.frame(1900, 237.5, 4.0, -.50, .815, f => {
        f.fill(poly([[85, 45], [439, 45], [424, 105], [85, 105]]) + poly([[1125, 45], [1894, 45], [1878, 105], [1110, 105]]), K); f.fill(poly([[85, 105], [424, 105], [409, 165], [85, 165]]) + poly([[1110, 105], [1878, 105], [1862, 165], [1093, 165]]), B); f.fill(poly([[1560, 129], [1880, 129], [1878, 139], [1560, 139]]), WHITE);
        f.word("pg", 440, 44, 1100, 166, K); f.word("pg_name", 424, 184, 1068, 217, K); });
      S.badge("gellhorn", .755, .815, .36);
      const at = S.right ? -2.14 : -1.96, { c, X, Z } = S, L = (n, r, z, w, h, first) => { const x = at - (S.right ? -1 : 1) * r; S.word(n, x, z, w, h, K); c.save(); c.beginPath(); c.rect(X(x) - w * U / 2 - 4, Z(z) - h * U, w * U * first + 4, h * U * 2); c.clip(); S.word(n, x, z, w, h, B); c.restore(); }; L("pg_j", 0, 1.165, .19, .058, .26); L("pg_w", .055, 1.100, .21, .052, .30); L("pg_h", .125, 1.034, .26, .055, .16); },
    back(S) { S.word("pg_backn", 0, 1.20, .56, .034, "#1f1f1f"); S.word("pg_back", 0, .682, .50, .092, "#1f1f1f"); S.badge("gellhorn", .585, .98, .21); } },

  lummox: { body: "#262626",
    side(S) { const Y = "#c7a34b", K = "#3d3d3d"; S.frame(1549, 193.6, 4.34, -1.13, .955, f => { f.fill(band([[135, 44], [310, 37], [620, 31], [930, 30], [1240, 31], [1533, 35]], [[1530, 46], [1085, 43], [620, 47], [387, 57], [232, 72], [158, 86]]), Y); f.badge("lummox", 82, 97, 142); });
      S.frame(1549, 387, 1.38, -.33, .800, f => { f.word("lum", 104, 20, 1450, 214, Y, { line: [[K, 12]], slant: .22 }); f.word("lum_co", 267, 299, 1283, 374, Y, { line: [[K, 8]], slant: .22 }); });
      const s = S.right ? -1 : 1, { c, X, Z } = S; S.word("lum_dial", -2.02 - s * .05, 1.015, .18, .055, Y, { slant: .18 }); S.word("lum_911", -2.02 - s * .05, .930, .20, .080, Y, { slant: .18 }); c.save(); c.translate(X(-2.02 + s * .13), Z(.970)); c.rotate(.32); c.strokeStyle = Y; c.lineCap = "round"; c.lineWidth = 9; c.beginPath(); c.arc(17, 0, 27, 2.1, 4.18); c.stroke(); c.lineWidth = 15; c.beginPath(); c.moveTo(6, -24); c.lineTo(12, -27); c.moveTo(6, 24); c.lineTo(12, 27); c.stroke(); c.restore(); },
    back(S) { S.word("lum_back", 0, 1.20, .80, .052, "#c7a34b", { line: [["#3d3d3d", 4]] }); S.word("lum", 0, .682, .52, .088, "#c7a34b", { line: [["#3d3d3d", 4]], slant: .22 }); S.badge("lumstar", .585, 1.0, .20); } },

  mariana: { body: WHITE,
    side(S) { S.frame(1549, 387, 3.77, -.42, .81, f => {
        f.fill(band([[13, 135], [155, 115], [310, 101], [542, 85], [775, 75], [1085, 62], [1480, 50]], [[1480, 50], [1085, 69], [775, 94], [542, 119], [310, 157], [155, 190], [90, 208]]), INK); f.fill(band([[92, 211], [155, 193], [310, 161], [542, 123], [775, 98], [1085, 73], [1240, 64], [1541, 52]], [[1541, 66], [1240, 80], [1050, 99], [930, 110], [775, 137], [542, 180], [387, 221], [270, 267], [192, 306]]), "#58aa83");
        f.fill(band([[196, 309], [310, 254], [465, 201], [620, 165], [775, 140], [930, 114], [1055, 100]], [[1055, 100], [930, 122], [775, 158], [620, 200], [465, 254], [420, 290], [408, 310], [407, 333]]).replace("Z", "L225 336Z"), "#fbb040"); }, { tall: .86 });
      S.frame(1549, 387, 1.88, -.07, .822, f => { f.word("mar", 325, 75, 1470, 230, "#1a1a1a", { line: [["#f4f4f4", 11]] }); f.word("mar_co", 800, 276, 1530, 322, "#1a1a1a", { line: [["#f4f4f4", 8]] }); f.badge("mariana", 138, 210, 268, { edge: "#f4f4f4", wide: 10 }); });
      S.word("mar_dial", -2.05, 1.0, .17, .045, "#44494d"); S.word("n911", -2.05, .918, .24, .080, "#44494d"); },
    back(S) { S.word("mar_co", 0, 1.20, .64, .048, "#1a1a1a"); S.word("mar", 0, .682, .58, .095, "#1a1a1a"); } },
};
