// Every word on the patrol cars, as outlines: node words.mjs node_modules words.js
// The faces are open ones (SIL Open Font License) picked to sit close to what each department uses.
import * as fontkit from "fontkit"; import wawoff from "wawoff2"; import fs from "fs";
const [, , dir, out] = process.argv, F = n => `${dir}/${n}`;
const file = { archivo: ["@fontsource-variable/archivo/files/archivo-latin-standard-normal.woff2", "@fontsource-variable/archivo/files/archivo-latin-standard-italic.woff2"], saira: ["@fontsource-variable/saira/files/saira-latin-standard-normal.woff2", "@fontsource-variable/saira/files/saira-latin-standard-italic.woff2"],
  jost: ["@fontsource-variable/jost/files/jost-latin-wght-normal.woff2", "@fontsource-variable/jost/files/jost-latin-wght-italic.woff2"], lora: ["@fontsource-variable/lora/files/lora-latin-wght-normal.woff2", "@fontsource-variable/lora/files/lora-latin-wght-italic.woff2"], bodoni: ["@fontsource-variable/libre-bodoni/files/libre-bodoni-latin-wght-normal.woff2", "@fontsource-variable/libre-bodoni/files/libre-bodoni-latin-wght-italic.woff2"],
  arvo: ["@fontsource/arvo/files/arvo-latin-700-normal.woff2", "@fontsource/arvo/files/arvo-latin-700-italic.woff2"], barlow: ["@fontsource/barlow/files/barlow-latin-700-normal.woff2"], barlows: ["@fontsource/barlow-semi-condensed/files/barlow-semi-condensed-latin-600-normal.woff2"], kaushan: ["@fontsource/kaushan-script/files/kaushan-script-latin-400-normal.woff2"], chakra: ["@fontsource/chakra-petch/files/chakra-petch-latin-700-normal.woff2", "@fontsource/chakra-petch/files/chakra-petch-latin-700-italic.woff2"], courgette: ["@fontsource/courgette/files/courgette-latin-400-normal.woff2"] };
const open = {}, base = async (n, it) => open[n + it] ||= fontkit.create(Buffer.from(await wawoff.decompress(fs.readFileSync(F(file[n][it])))));
// name: [text, face, italic, axes, extra letter spacing in thousandths, slant]
const W = {
  vcpd_side: ["POLICE", "jost", 0, { wght: 760 }, 10], vcpd_back: ["VICE  CITY  POLICE", "jost", 0, { wght: 760 }, 20],
  dale_police: ["POLICE", "archivo", 0, { wght: 720, wdth: 80 }, 0], dale: ["VICE-DALE", "archivo", 0, { wght: 560, wdth: 100 }, 10], e911: ["EMERGENCY 911", "archivo", 0, { wght: 560, wdth: 100 }, 10], dale_back: ["VICE-DALE      POLICE 911", "archivo", 0, { wght: 560, wdth: 100 }, 10], dale_ne: ["Non-Emergency", "archivo", 0, { wght: 500, wdth: 100 }, 0],
  kl: ["KEY LENTO", "archivo", 0, { wght: 640, wdth: 100 }, 0], kl_police: ["POLICE", "archivo", 1, { wght: 560, wdth: 104 }, 20, .16], kl_back: ["KEY LENTO     POLICE", "archivo", 1, { wght: 640, wdth: 96 }, 20], protect: ["To Protect and Serve", "kaushan", 0, 0, 0],
  leonard: ["LEONARD COUNTY", "archivo", 1, { wght: 900, wdth: 108 }, 0], kelly: ["KELLY COUNTY", "archivo", 1, { wght: 900, wdth: 108 }, 0], sheriff_i: ["SHERIFF", "archivo", 1, { wght: 900, wdth: 118 }, 0], sheriff_back: ["SHERIFF", "archivo", 0, { wght: 900, wdth: 108 }, 10], sheriff_wide: ["SHERIFF", "archivo", 0, { wght: 900, wdth: 108 }, 90],
  trooper: ["STATE TROOPER", "barlow", 0, 0, 60], lhp: ["LHP", "barlow", 0, 0, 10],
  vb1: ["VICE", "jost", 0, { wght: 430 }, 0], vb2: ["BEACH", "jost", 0, { wght: 760 }, 0], vb_police: ["POLICE", "jost", 0, { wght: 760 }, 0], vb_call: ["EMERGENCY CALL", "jost", 0, { wght: 680 }, 10], n911: ["911", "jost", 0, { wght: 700 }, 10], vb_at: ["@VICEBEACHPD", "jost", 0, { wght: 680 }, 0],
  capri: ["POLICE", "chakra", 1, 0, -10, .08], capri_city: ["City of Capri", "chakra", 1, 0, -20, .06], capri_ex: ["Committed to Excellence", "courgette", 0, 0, 0], call911: ["CALL  911", "saira", 0, { wght: 800, wdth: 118 }, 10],
  belville: ["BELVILLE POLICE", "barlows", 0, 0, 60], bel_by: ["provided by CELLERICA", "barlows", 0, 0, 20], bel1: ["MANIFESTING", "bodoni", 1, { wght: 560 }, 10], bel2: ["ORDER & PEACE", "bodoni", 1, { wght: 560 }, 10], bel_back: ["POLICE", "barlows", 0, 0, 90], dial: ["DIAL", "barlows", 0, 0, 20], bel911: ["911", "barlows", 0, 0, 10],
  ws: ["WANING SANDS", "saira", 1, { wght: 760, wdth: 125 }, 20], ws_police: ["POLICE", "saira", 1, { wght: 860, wdth: 125 }, 0, .04], ws_back: ["POLICE", "saira", 0, { wght: 860, wdth: 125 }, 0], ws_call: ["CALL", "saira", 1, { wght: 860, wdth: 100 }, 0], ws_911: ["911", "saira", 1, { wght: 860, wdth: 110 }, 0],
  ham: ["CITY OF HAMLET", "chakra", 1, 0, -10, .06], ham_police: ["POLICE", "saira", 1, { wght: 880, wdth: 125 }, 20, .04], ham_unit: ["PATROL UNIT", "jost", 1, { wght: 760 }, 0], ham_ex: ["Committed to Community Crackdown", "jost", 0, { wght: 660 }, 0], ham_back: ["HAMLET      POLICE", "chakra", 1, 0, 0, .06],
  pg: ["POLICE", "arvo", 0, 0, 0, .2], pg_name: ["PORT GELLHORN", "saira", 1, { wght: 560, wdth: 125 }, 40], pg_back: ["POLICE", "arvo", 0, 0, 20], pg_backn: ["PORT GELLHORN", "saira", 0, { wght: 560, wdth: 125 }, 90], pg_j: ["Justice", "kaushan", 0, 0, 0], pg_w: ["Without", "kaushan", 0, 0, 0], pg_h: ["Hesitation", "kaushan", 0, 0, 0],
  lum: ["SHERIFF", "lora", 1, { wght: 700 }, 10], lum_co: ["LUMMOX COUNTY", "lora", 1, { wght: 700 }, 10], lum_back: ["LUMMOX        COUNTY", "lora", 1, { wght: 700 }, 10], lum_dial: ["DIAL", "lora", 1, { wght: 500 }, 40], lum_911: ["911", "lora", 1, { wght: 500 }, 120],
  amb: ["AMBROSIA", "saira", 1, { wght: 640, wdth: 125 }, 20], amb_police: ["POLICE", "saira", 1, { wght: 880, wdth: 125 }, 40, .04], amb_e: ["EMERGENCY", "saira", 1, { wght: 640, wdth: 125 }, 10], amb_911: ["DIAL 911", "saira", 1, { wght: 640, wdth: 125 }, 10], amb_back: ["AMBROSIA POLICE", "saira", 1, { wght: 640, wdth: 125 }, 60],
  mar: ["SHERIFF", "archivo", 1, { wght: 820, wdth: 125 }, 0], mar_co: ["MARIANA COUNTY", "archivo", 1, { wght: 760, wdth: 120 }, 0], mar_dial: ["DIAL", "archivo", 0, { wght: 720, wdth: 125 }, 10],
  wat: ["POLICE", "chakra", 1, 0, 30, .06], wat_name: ["WATSON BAY", "archivo", 0, { wght: 900, wdth: 108 }, 160],
};
const res = {};
for (const [k, [text, face, it, axes, space = 0, slant = 0]] of Object.entries(W)) {
  let f = await base(face, it ? 1 : 0); if (axes) f = f.getVariation(axes);
  // 400 units to the em, each point given from the one before it
  const run = f.layout(text), u = 400 / f.unitsPerEm, R = Math.round; let x = 0, d = "", x0 = 1e9, x1 = -1e9, y1 = -1e9, y0 = 1e9, px = 0, py = 0, sx = 0, sy = 0;
  const num = l => l.map((n, i) => (i && n >= 0 ? " " : "") + n).join("");
  run.glyphs.forEach((g, i) => { const p = run.positions[i], pt = (a, b) => [R((x + p.xOffset + a) * u + b * u * slant), R(-b * u)], see = q => { x0 = Math.min(x0, q[0]); x1 = Math.max(x1, q[0]); y0 = Math.min(y0, q[1]); y1 = Math.max(y1, q[1]); };
    for (const c of g.path.commands) { const a = c.args, P = []; for (let j = 0; j < a.length; j += 2) P.push(pt(a[j], a[j + 1])); P.forEach(see); const last = P.at(-1), rel = P.flatMap(q => [q[0] - px, q[1] - py]);
      if (c.command === "closePath") { d += "z"; px = sx; py = sy; continue; } if (c.command === "lineTo" && !rel[0] && !rel[1]) continue;
      d += c.command === "lineTo" && !rel[1] ? "h" + rel[0] : c.command === "lineTo" && !rel[0] ? "v" + rel[1] : ({ moveTo: d ? "m" : "M", lineTo: "l", quadraticCurveTo: "q", bezierCurveTo: "c" })[c.command] + num(rel); [px, py] = last; if (c.command === "moveTo") [sx, sy] = last; }
    x += p.xAdvance + space / 1000 * f.unitsPerEm; });
  res[k] = [x0, y0, x1 - x0, y1 - y0, d];
}
fs.writeFileSync(out, "// Made by words.mjs from open fonts (SIL Open Font License): [left, top, width, height, outline]\nexport default " + JSON.stringify(res) + ";\n");
console.log(Object.keys(res).length, "words", fs.statSync(out).size, "bytes");
