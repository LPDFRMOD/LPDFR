// The night drive behind the page: a patrol car on a wet road, and a camera that follows the scroll.
// Built into ../drive.js (see README.md here). It draws only; site.js runs the page and tells it what to show.
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { Reflector } from "three/examples/jsm/objects/Reflector.js";
import { EffectComposer } from "three/examples/jsm/postprocessing/EffectComposer.js";
import { RenderPass } from "three/examples/jsm/postprocessing/RenderPass.js";
import { UnrealBloomPass } from "three/examples/jsm/postprocessing/UnrealBloomPass.js";
import { OutputPass } from "three/examples/jsm/postprocessing/OutputPass.js";

const NIGHT = 0x0a0c1c, RED = 0xff1420, BLUE = 0x1646ff, SODIUM = 0xff9a45;
const LANE = 0, LAMPS = 26; // (metres between street lamps)
const mix = (a, b, t) => a + (b - a) * t, clamp = (x, a = 0, b = 1) => Math.min(b, Math.max(a, x));
const ease = t => t * t * (3 - 2 * t);

// What each part of the page looks at. cam and look are metres from the patrol car (x ahead, y up, z right); "ahead" ones
// are from the car in front. gap: how far that one is. speed: metres a second. shift: how far the picture moves aside for the text.
const SHOTS = [
  { cam: [7.7, 1.04, 5.3], look: [.1, .74, .1], fov: 30, speed: 0, gap: 70, stage: 2, shift: .15, small: { cam: [10.2, 1.2, 4.6], look: [.1, .72, .1] } },
  { cam: [-.2, 1.08, 10.9], look: [-.05, .76, 0], fov: 30, speed: 0, gap: 70, stage: 1, shift: .19 },
  { cam: [-7.6, 2.7, 3.7], look: [5, .8, -.9], fov: 38, speed: 17, gap: 70, stage: 3, shift: .24, small: { up: .23 } },
  { cam: [-1.1, 2.05, -2.3], look: [18, .3, .4], fov: 42, speed: 24, gap: 14, stage: 0, shift: .1 },
  { cam: [-5.5, .98, 1.15], look: [-2.35, .66, .02], ahead: true, fov: 33, speed: 0, gap: 9.4, stage: 2, shift: .17, small: { cam: [-8.1, 1.15, .7], look: [-2.35, .72, 0], up: .29 } },
  { cam: [-.30, 1.205, -.20], look: [.33, 1.045, -.055], fov: 41, speed: 0, gap: 9.4, stage: 2, shift: .22, via: [3.4, 1.75, -.1], near: .02, small: { cam: [-.42, 1.24, -.10], look: [.33, 1.03, -.075], fov: 54, up: .2 } },
  { cam: [-14.5, 6.6, 8.6], look: [4.5, .2, -.8], fov: 34, speed: 44, gap: 8.5, stage: 3, shift: .17, heli: 1, second: 1, cut: true },
  { cam: [-7.6, .62, 4.2], look: [3, 1.0, -1.2], fov: 36, speed: 13, gap: 70, stage: 1, shift: .26, second: 1 },
];

export function start(canvas, opts) {
  const calm = !!opts.calm, small = Math.min(innerWidth, innerHeight) < 620;
  const renderer = new THREE.WebGLRenderer({ canvas, antialias: false, powerPreference: "high-performance", alpha: false });
  renderer.toneMapping = THREE.ACESFilmicToneMapping; renderer.toneMappingExposure = 1.12;
  const scene = new THREE.Scene(); scene.background = new THREE.Color(NIGHT); scene.fog = new THREE.FogExp2(NIGHT, .0115);
  const camera = new THREE.PerspectiveCamera(32, 1, .1, 420);
  const now = { p: 0, stage: 0, duty: 0, dist: 0, speed: 0, gap: 70, power: 0, heli: 0, second: 0 };
  const want = { p: 0, duty: false, stage: null };

  // --- what the paint reflects: a dim studio of the street's own lights ---
  { const s = new THREE.Scene(), add = (w, h, x, y, z, c, k) => { const m = new THREE.Mesh(new THREE.PlaneGeometry(w, h), new THREE.MeshBasicMaterial({ color: new THREE.Color(c).multiplyScalar(k), side: 2 })); m.position.set(x, y, z); m.lookAt(0, .6, 0); s.add(m); };
    s.background = new THREE.Color(0x05060e);
    add(26, 1.0, 0, 9, 5, 0xbfd0ff, 2.6); add(20, .5, 0, 7, -8, 0xffa860, 3.2); add(60, 3.2, 0, 2.0, -26, 0x9a3a6a, .55); add(60, 1.2, 0, .8, -25, 0xff8a5a, .5); add(3, 60, 26, 2.2, 0, 0x41508f, .5); add(60, 2.4, 0, 1.4, 24, 0x33407a, .55);
    for (let i = 0; i < 9; i++) add(.5, .5, -20 + i * 5, 6, 12, 0xffb26a, 9);
    const g = new THREE.PMREMGenerator(renderer); scene.environment = g.fromScene(s, .02).texture; scene.environmentIntensity = .62; g.dispose(); }

  // --- the city far off, drawn once ---
  { const c = document.createElement("canvas"); c.width = 4096; c.height = 512; const x = c.getContext("2d"); let seed = 7; const rnd = () => (seed = (seed * 16807) % 2147483647) / 2147483647;
    const g = x.createLinearGradient(0, 0, 0, 512); g.addColorStop(0, "#0a0c1c"); g.addColorStop(.42, "#15122c"); g.addColorStop(.70, "#43204a"); g.addColorStop(.88, "#8c3c56"); g.addColorStop(1, "#b9603f"); x.fillStyle = g; x.fillRect(0, 0, 4096, 512);
    for (let k = 0; k < 170; k++) { x.fillStyle = "rgba(220,225,255," + (.12 + rnd() * .4) + ")"; x.fillRect(rnd() * 4096, rnd() * 210, 1.6, 1.6); }
    for (const [n, low, high, col, lit] of [[64, 60, 210, "#1c1531", .10], [78, 30, 150, "#0f0e20", .20]]) for (let k = 0; k < n; k++) {
      const w = 26 + rnd() * 56, h = low + Math.pow(rnd(), 2.1) * (high - low) * 1.35, l = (k + rnd() * .8) / n * 4096; x.fillStyle = col; x.fillRect(l, 512 - h, w, h); if (rnd() < .2) x.fillRect(l + w / 2 - 1, 512 - h - 18, 2, 18);
      for (let i = l + 4; i < l + w - 5; i += 6) for (let j = 512 - h + 6; j < 500; j += 8) if (rnd() < lit) { x.fillStyle = ["#ffd9a0", "#ffb45e", "#9fc4ff", "#ff7fb0"][Math.floor(rnd() * rnd() * 4)]; x.globalAlpha = .35 + rnd() * .6; x.fillRect(i, j, 2.4, 3.2); x.globalAlpha = 1; } }
    const t = new THREE.CanvasTexture(c); t.colorSpace = THREE.SRGBColorSpace; t.anisotropy = 4;
    const m = new THREE.Mesh(new THREE.CylinderGeometry(300, 300, 78, 64, 1, true), new THREE.MeshBasicMaterial({ map: t, side: 1, fog: false, toneMapped: true })); t.wrapS = THREE.RepeatWrapping; t.repeat.set(-2, 1); m.position.y = 36; scene.add(m); }

  // --- noise for the asphalt ---
  const noise = (() => { const n = 256, d = new Uint8Array(n * n * 4); let s = 11; const r = () => (s = (s * 16807) % 2147483647) / 2147483647; const base = Float32Array.from({ length: n * n }, r), at = (x, y) => base[((y + n) % n) * n + (x + n) % n];
    const soft = (x, y, k) => { const X = x / k, Y = y / k, i = Math.floor(X), j = Math.floor(Y), f = ease(X - i), g = ease(Y - j), m = n / k, q = (a, b) => at((a % m) * 7, (b % m) * 13); return mix(mix(q(i, j), q(i + 1, j), f), mix(q(i, j + 1), q(i + 1, j + 1), f), g); };
    for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) { const o = (y * n + x) * 4; d[o] = 255 * (.5 * soft(x, y, 4) + .5 * at(x, y)); d[o + 1] = 255 * (.6 * soft(y, x, 4) + .4 * at(y, x)); d[o + 2] = 255 * (.55 * soft(x, y, 64) + .3 * soft(x, y, 32) + .15 * soft(x, y, 16)); d[o + 3] = 255; }
    const t = new THREE.DataTexture(d, n, n); t.wrapS = t.wrapT = THREE.RepeatWrapping; t.minFilter = THREE.LinearMipmapLinearFilter; t.magFilter = THREE.LinearFilter; t.generateMipmaps = true; t.anisotropy = 8; t.needsUpdate = true; return t; })();

  // --- the road: wet, lit by the cars' lamps, with everything above it mirrored in it ---
  const U = { color: { value: null }, tDiffuse: { value: null }, textureMatrix: { value: null }, noise: { value: noise }, dist: { value: 0 }, night: { value: new THREE.Color(NIGHT) }, red: { value: new THREE.Vector4() }, blue: { value: new THREE.Vector4() }, red2: { value: new THREE.Vector4() }, blue2: { value: new THREE.Vector4() }, head: { value: new THREE.Vector4() }, head2: { value: new THREE.Vector4() }, tail: { value: new THREE.Vector4() }, heli: { value: new THREE.Vector4() }, carA: { value: new THREE.Vector2() }, carB: { value: new THREE.Vector2(70, 0) }, carC: { value: new THREE.Vector2(-90, 0) }, lamps: { value: LAMPS }, wet: { value: 1 } };
  const road = new Reflector(new THREE.PlaneGeometry(420, 420), { clipBias: .002, textureWidth: 512, textureHeight: 512, multisample: 4, shader: { name: "WetRoad", uniforms: U,
    vertexShader: `uniform mat4 textureMatrix; varying vec4 vUv; varying vec3 W; void main(){ vUv = textureMatrix * vec4(position,1.); vec4 w = modelMatrix * vec4(position,1.); W = w.xyz; gl_Position = projectionMatrix * viewMatrix * w; }`,
    fragmentShader: `uniform sampler2D tDiffuse, noise; uniform vec3 night; uniform float dist, lamps, wet; uniform vec4 red, blue, red2, blue2, head, head2, tail, heli; uniform vec2 carA, carB, carC; varying vec4 vUv; varying vec3 W;
      float lamp(vec4 l){ vec2 d = W.xz - l.xy; float q = dot(d,d) + l.z*l.z; return l.w * l.z / (q * sqrt(q)) * 9.; }
      float beam(vec4 h){ vec2 d = W.xz - h.xy; float a = 0.; for(int i=0;i<2;i++){ vec2 e = d - vec2(0., i==0 ? -.62 : .62); if(e.x > 0.){ float w = .32 + e.x * .19; a += exp(-e.y*e.y/(w*w)) * smoothstep(.1,2.6,e.x) * exp(-e.x*.052) / (.6 + e.x*.10); } } return a * h.w; }
      float line(float z, float at, float w){ float f = fwidth(W.z) + .004; return smoothstep(w + f, w - f, abs(z - at)); }
      float under(vec2 c){ vec2 q = abs(W.xz - c) - vec2(2.0,.66); float s = length(max(q,0.)) + min(max(q.x,q.y),0.); return 1. - smoothstep(-.30,.34,s); }
      void main(){
        float X = W.x + dist, Z = W.z; vec2 P = vec2(X, Z);
        vec3 n1 = texture2D(noise, P * .62).rgb, n2 = texture2D(noise, P * .071 + .37).rgb, n3 = texture2D(noise, P * .0157).rgb;
        float walk = smoothstep(5.55, 5.6, Z), grain = mix(.62, 1.3, n1.r) * mix(.8, 1.15, n2.b);
        float pool = smoothstep(.40, .70, n3.b * .72 + n2.b * .34) * (1. - walk);
        vec3 alb = mix(vec3(.050,.052,.060), vec3(.10,.098,.10), walk) * grain; alb *= 1. - .42 * pool;
        float joint = walk * smoothstep(.03,.0,abs(fract(X/3.)-.5)*3. ); alb *= 1. - .5*joint;
        float worn = smoothstep(.18,.62,n1.g*.6+n2.r*.5);
        float dash = smoothstep(.02,.06, .33 - abs(fract(X / 9.) - .5)) ;
        float white = line(Z, -1.9, .06) * dash + line(Z, 1.95, .07), yellow = line(Z, -5.55, .05) + line(Z, -5.8, .05) + 0.;
        alb = mix(alb, vec3(.52,.53,.52), white * worn * .8); alb = mix(alb, vec3(.60,.38,.06), yellow * worn * .8);
        float sh = max(max(under(carA), under(carB)), under(carC));
        float lx = mod(X + lamps*.5, lamps) - lamps*.5; vec2 ld = vec2(lx, Z - 9.4); float ql = dot(ld,ld) + 40.; float lx2 = mod(X, lamps) - lamps*.5; vec2 le = vec2(lx2, Z + 13.); float qm = dot(le,le) + 40.;
        vec3 light = vec3(.055,.062,.11) + vec3(1.,.56,.24) * (260./(ql*sqrt(ql)) + 260./(qm*sqrt(qm)));
        light *= 1. - .93 * sh;
        light += vec3(1.,.05,.07) * (lamp(red) + lamp(red2)) * (1.-.8*sh) + vec3(.07,.20,1.) * (lamp(blue) + lamp(blue2)) * (1.-.8*sh) + vec3(1.,.93,.80) * (beam(head) + beam(head2)) * 2.4 * (1. - .92 * sh) + vec3(1.,.04,.03) * lamp(tail);
        float hd = length((W.xz - heli.xy) * vec2(.82,1.)); light += vec3(.86,.93,1.) * heli.w * (smoothstep(heli.z, heli.z*.72, hd) * 2.6 + .10 * exp(-hd*.12));
        vec3 col = alb * light;
        vec3 V = normalize(cameraPosition - W); float fr = .045 + .955 * pow(1. - max(V.y, 0.), 4.6);
        vec2 suv = vUv.xy / vUv.w; float far = clamp(length(cameraPosition - W) / 60., 0., 1.);
        vec2 bump = (n1.rg - .5) * mix(.050, .012, pool) * (1. - .55*far); vec3 ref = vec3(0.); float tot = 0.;
        for(int i=0;i<7;i++){ float k = float(i) - 3.; float w = exp(-k*k*.16); float spread = mix(.020, .0035, pool) * (1. - .5*far); ref += texture2D(tDiffuse, suv + bump * vec2(.55, 1.) + vec2(0., k * spread), mix(2.6, .4, pool)).rgb * w; tot += w; }
        ref = min(ref / tot, vec3(6.));
        ref *= 1. - .72 * sh; col += ref * fr * mix(.46, 1.05, pool) * wet * (1. - .75 * walk) * mix(.8,1.1,n1.r);
        float f = 1. - exp(-pow(length(cameraPosition - W) * .0125, 2.)); gl_FragColor = vec4(mix(col, night, f), 1.);
      }` } });
  { const rt = road.getRenderTarget().texture; rt.generateMipmaps = true; rt.minFilter = THREE.LinearMipmapLinearFilter; }
  road.rotation.x = -Math.PI / 2; scene.add(road);
  // (Reflector copies the uniforms it is given: these are the ones in use)
  const RU = road.material.uniforms; RU.noise.value = noise;

  // --- the side of the road: lamps, palms and rails that go by ---
  const passing = [];
  { const pole = new THREE.MeshStandardMaterial({ color: 0x15171d, roughness: .6, metalness: .6 }), glow = new THREE.MeshBasicMaterial({ color: new THREE.Color(SODIUM).multiplyScalar(5) });
    const N = 9, post = new THREE.InstancedMesh(new THREE.CylinderGeometry(.06, .10, 7.6, 10), pole, N * 2), arm = new THREE.InstancedMesh(new THREE.BoxGeometry(.06, .06, 2.2), pole, N * 2), bulb = new THREE.InstancedMesh(new THREE.BoxGeometry(.55, .05, .22), glow, N * 2); const M = new THREE.Matrix4();
    passing.push(d => { for (let i = 0; i < N; i++) for (const s of [0, 1]) { const x = (i - 3) * LAMPS + (s ? LAMPS / 2 : 0) - (d % LAMPS), z = s ? -13 : W / H < .95 ? 21 : 12.4, a = s ? 1 : -1, k = i * 2 + s; post.setMatrixAt(k, M.makeTranslation(x, 3.8, z)); arm.setMatrixAt(k, M.makeTranslation(x, 7.55, z + a * 1.05)); bulb.setMatrixAt(k, M.makeTranslation(x, 7.5, z + a * 2.0)); } post.instanceMatrix.needsUpdate = arm.instanceMatrix.needsUpdate = bulb.instanceMatrix.needsUpdate = true; });
    for (const o of [post, arm, bulb]) { o.frustumCulled = false; scene.add(o); }
    // palms: a drawn shape on two crossed cards
    const c = document.createElement("canvas"); c.width = 256; c.height = 512; const x = c.getContext("2d"); x.strokeStyle = x.fillStyle = "#fff"; x.lineCap = "round"; x.lineWidth = 9; x.beginPath(); x.moveTo(120, 512); x.quadraticCurveTo(112, 300, 134, 112); x.stroke();
    for (let k = 0; k < 13; k++) { const a = -Math.PI * (k / 12) * 1.24 + .38, L = 92 + (k % 3) * 13, ex = 134 + Math.cos(a) * L, ey = 112 + Math.sin(a) * L * .72 + 40, mx = 134 + Math.cos(a) * L * .55, my = 112 + Math.sin(a) * L * .85 - 14; for (let t = 0; t <= 1; t += .035) { const px = (1 - t) ** 2 * 134 + 2 * t * (1 - t) * mx + t * t * ex, py = (1 - t) ** 2 * 112 + 2 * t * (1 - t) * my + t * t * ey, l = 30 * Math.sin(Math.PI * Math.min(1, t + .12)); x.lineWidth = 2.4; x.beginPath(); x.moveTo(px, py); x.lineTo(px - 6 * Math.sign(Math.cos(a)), py + l); x.stroke(); x.beginPath(); x.moveTo(px, py); x.lineTo(px + 9 * Math.sign(Math.cos(a)), py + l * .7); x.stroke(); } }
    const t = new THREE.CanvasTexture(c), mat = new THREE.MeshBasicMaterial({ color: 0x0b0a18, alphaMap: t, alphaTest: .4, side: 2 }), geo = new THREE.PlaneGeometry(5.2, 10.4); geo.translate(0, 5.2, 0); const n = 22, palms = new THREE.InstancedMesh(geo, mat, n * 2), E = new THREE.Euler(), Q = new THREE.Quaternion(), V = new THREE.Vector3(), K = new THREE.Vector3();
    passing.push(d => { for (let i = 0; i < n; i++) { const span = n * 13, x0 = ((i * 13 + (i % 3) * 3 - d) % span + span) % span - 60, z = i % 2 ? (W / H < .95 ? 22 : 14) + (i % 5) : -16 - (i % 4) * 2, s = .8 + (i % 7) * .07; for (const r of [0, 1]) { E.set(0, i + r * Math.PI / 2, 0); palms.setMatrixAt(i * 2 + r, M.compose(V.set(x0, 0, z), Q.setFromEuler(E), K.set(s, s, s))); } } palms.instanceMatrix.needsUpdate = true; }); palms.frustumCulled = false; scene.add(palms); }

  // --- lights that fall on the cars ---
  const light = (c, d) => { const l = new THREE.PointLight(c, 0, d, 1.8); scene.add(l); return l; };
  const lr = light(RED, 26), lb = light(BLUE, 26), lr2 = light(RED, 24), lb2 = light(BLUE, 24), street = [light(SODIUM, 30), light(SODIUM, 30)];
  const key = new THREE.DirectionalLight(0x8fa4ff, .32); key.position.set(3, 6, 6); scene.add(key);
  const cabin = new THREE.PointLight(0x9db8ff, 0, 2.2, 1.6); cabin.position.set(.02, 1.22, -.02); scene.add(cabin); // the laptop lights the cabin
  const beamLight = new THREE.SpotLight(0xfff0d8, 0, 60, .42, .8, 1.3); scene.add(beamLight, beamLight.target);
  const heliLight = new THREE.SpotLight(0xe2edff, 0, 90, .13, .35, .6); scene.add(heliLight, heliLight.target);
  const shaft = new THREE.Mesh(new THREE.CylinderGeometry(.25, 3.9, 34, 48, 1, true), new THREE.ShaderMaterial({ transparent: true, depthWrite: false, side: 2, blending: THREE.AdditiveBlending, uniforms: { k: { value: 0 } }, vertexShader: "varying vec2 u; varying vec3 n, v; void main(){ u = uv; vec4 m = modelViewMatrix * vec4(position,1.); v = -normalize(m.xyz); n = normalize(normalMatrix * normal); gl_Position = projectionMatrix * m; }", fragmentShader: "uniform float k; varying vec2 u; varying vec3 n, v; void main(){ float e = pow(abs(dot(n,v)), 2.2); gl_FragColor = vec4(vec3(.62,.74,1.) * k * e * (.05 + .20*u.y), 1.); }" })); scene.add(shaft);
  const glowTex = (() => { const c = document.createElement("canvas"); c.width = c.height = 128; const x = c.getContext("2d"), g = x.createRadialGradient(64, 64, 0, 64, 64, 64); g.addColorStop(0, "rgba(255,255,255,1)"); g.addColorStop(.18, "rgba(255,255,255,.42)"); g.addColorStop(.5, "rgba(255,255,255,.08)"); g.addColorStop(1, "rgba(255,255,255,0)"); x.fillStyle = g; x.fillRect(0, 0, 128, 128); return new THREE.CanvasTexture(c); })();
  const flare = (color, size) => { const s = new THREE.Sprite(new THREE.SpriteMaterial({ map: glowTex, color, blending: THREE.AdditiveBlending, depthWrite: false, transparent: true, opacity: 0, fog: false })); s.scale.setScalar(size); return s; };

  // --- paint: the patrol car's two sides and top on one picture, drawn again for each agency ---
  const paper = () => { const c = document.createElement("canvas"); c.width = c.height = 2048; const t = new THREE.CanvasTexture(c); t.flipY = false; t.colorSpace = THREE.SRGBColorSpace; t.anisotropy = 8; return { c, x: c.getContext("2d"), t }; };
  const PX = 2048 / 5.6, side = (right, fn, x) => { x.save(); x.translate(0, right ? 512 : 0); x.beginPath(); x.rect(0, 0, 2048, 512); x.clip(); fn(m => (right ? m + 2.8 : 2.8 - m) * PX, z => (1.6 - z) * PX, right ? 1 : -1); x.restore(); };
  function seams(x, X, Z, doors) { x.lineWidth = 3.2; x.strokeStyle = "rgba(0,0,0,.72)"; x.lineJoin = "round"; for (const d of doors) { x.beginPath(); d.forEach(([a, b], i) => i ? x.lineTo(X(a), Z(b)) : x.moveTo(X(a), Z(b))); x.stroke(); } }
  const police = paper(), other = paper();
  function livery(a) {
    const { x, t } = police; x.fillStyle = a.body; x.fillRect(0, 0, 2048, 2048);
    for (const right of [false, true]) side(right, (X, Z, s) => {
      const quad = (pts, c) => { x.fillStyle = c; x.beginPath(); pts.forEach(([m, z], i) => i ? x.lineTo(X(m), Z(z)) : x.moveTo(X(m), Z(z))); x.fill(); };
      if (a.look === "sweep") { quad([[2.7, .74], [.95, .70], [-.6, .84], [-2.8, 1.02], [-2.8, .80], [-.6, .66], [.95, .575], [2.7, .60]], a.one); quad([[2.7, .595], [.95, .568], [-.6, .650], [-2.8, .785], [-2.8, .745], [-.6, .618], [.95, .542], [2.7, .565]], a.two); }
      else if (a.look === "doors") { quad([[.93, 1.6], [.86, .2], [-1.02, .2], [-1.32, 1.6]], a.one); quad([[2.8, .60], [.89, .60], [.885, .565], [2.8, .565]], a.two); quad([[-1.10, .60], [-2.8, .60], [-2.8, .565], [-1.09, .565]], a.two); }
      else { quad([[2.8, .82], [-2.8, .82], [-2.8, .66], [2.8, .66]], a.one); quad([[2.8, .645], [-2.8, .645], [-2.8, .605], [2.8, .605]], a.two); }
      x.textAlign = "center"; x.textBaseline = "middle"; x.fillStyle = a.ink; const y = a.look === "band" ? .735 : a.look === "doors" ? .80 : .915;
      x.font = "700 " + (a.look === "band" ? 58 : 74) + "px 'Barlow Condensed', 'Arial Narrow', sans-serif"; if ("letterSpacing" in x) x.letterSpacing = "6px"; x.fillText(a.word, X(a.look === "sweep" ? .20 : -.16), Z(y)); if ("letterSpacing" in x) x.letterSpacing = "0px";
      x.font = "600 27px Barlow, Arial, sans-serif"; x.fillStyle = a.small || a.ink; x.fillText(a.name, X(a.look === "sweep" ? .20 : -.16), Z(a.look === "doors" ? y - .135 : .43));
      x.font = "700 40px 'Barlow Condensed', sans-serif"; x.fillStyle = a.tag || a.one; x.fillText("27", X(-1.98), Z(a.look === "sweep" ? .60 : .93)); x.font = "600 20px Barlow, sans-serif"; x.fillText("Emergency 911", X(1.95), Z(a.look === "sweep" ? .50 : .50));
      seams(x, X, Z, [[[.80, 1.04], [.86, .80], [.86, .34], [-.375, .34], [-.375, 1.04]], [[-.375, .34], [-.98, .34], [-1.03, .52], [-1.20, .70], [-1.33, .84], [-1.33, 1.04]], [[2.8, .845], [2.35, .86], [1.0, .985]], [[-2.8, .93], [-2.0, .985], [-1.75, 1.0]]]);
      x.fillStyle = "rgba(0,0,0,.5)"; x.beginPath(); x.arc(X(-2.05), Z(.80), 0, 0, 7); x.fill(); void s;
    }, x);
    // the top: hood and boot lines, and the unit's number on the roof for the helicopter
    const T = (m, y) => [(2.8 - m) * PX, 2048 * (.98 - .44 * (y + 1.1) / 2.2)], ink = "rgba(0,0,0,.6)"; if (a.top) { x.fillStyle = a.top; const p = T(-2.8, 1.1), q = T(2.8, -1.1); x.fillRect(q[0], p[1], p[0] - q[0], q[1] - p[1]); }
    x.strokeStyle = ink; x.lineWidth = 3; for (const l of [[[2.42, -.80], [1.0, -.86]], [[2.42, .80], [1.0, .86]], [[2.42, -.80], [2.42, .80]], [[-1.72, -.80], [-2.40, -.80], [-2.40, .80], [-1.72, .80]]]) { x.beginPath(); l.forEach((p, i) => { const [u, v] = T(...p); i ? x.lineTo(u, v) : x.moveTo(u, v); }); x.stroke(); }
    const [u, v] = T(-.72, 0); x.save(); x.translate(u, v); x.rotate(Math.PI / 2); x.fillStyle = a.top && a.top !== a.body ? a.ink2 || "#111" : a.roof || a.ink; x.font = "700 120px 'Barlow Condensed', sans-serif"; x.textAlign = "center"; x.textBaseline = "middle"; x.fillText("27", 0, 0); x.restore();
    t.needsUpdate = true; allBlue = !!a.blue; dirty = true;
  }
  let allBlue = false, dirty = true, poles = null;
  function coupePaint(color) { const { x, t } = other; x.fillStyle = color; x.fillRect(0, 0, 2048, 2048); for (const right of [false, true]) side(right, (X, Z) => { seams(x, X, Z, [[[.62, .92], [.70, .72], [.66, .32], [-.60, .32], [-.70, .50], [-.70, .92]], [[2.5, .60], [1.7, .72], [.95, .84]]]); x.fillStyle = "rgba(0,0,0,.16)"; x.fillRect(0, Z(.40), 2048, 200); }, x);
    const T = (m, y) => [(2.8 - m) * PX, 2048 * (.98 - .44 * (y + 1.1) / 2.2)]; x.strokeStyle = "rgba(0,0,0,.6)"; x.lineWidth = 3; x.beginPath(); [[.95, -.80], [2.2, -.74], [2.2, .74], [.95, .80]].forEach((p, i) => { const q = T(...p); i ? x.lineTo(...q) : x.moveTo(...q); }); x.stroke(); t.needsUpdate = true; dirty = true; }
  const plates = [0, 1].map(() => { const c = document.createElement("canvas"); c.width = 1024; c.height = 512; const t = new THREE.CanvasTexture(c); t.flipY = false; t.colorSpace = THREE.SRGBColorSpace; t.anisotropy = 8; return { c, x: c.getContext("2d"), t }; });
  function plate(i, a, b) { const { x, t } = plates[i]; x.fillStyle = "#f4f7f0"; x.fillRect(0, 0, 1024, 512); x.strokeStyle = "#b9c6bb"; x.lineWidth = 6; x.beginPath(); x.roundRect(16, 16, 992, 480, 34); x.stroke(); x.fillStyle = "#0b4f33"; x.textAlign = "center"; x.textBaseline = "alphabetic";
    x.font = "700 92px 'Barlow Condensed', 'Arial Narrow', sans-serif"; x.fillText("LEONIDA", 512, 112); x.font = "600 50px 'Barlow Condensed', sans-serif"; x.fillText("Vice-Dale County", 512, 478); x.font = "700 330px 'Barlow Condensed', 'Arial Narrow', sans-serif";
    const w1 = x.measureText(a).width, w2 = x.measureText(b).width, gap = 128, all = w1 + w2 + gap, k = Math.min(1, 900 / all); x.save(); x.translate(512, 0); x.scale(k, 1); x.textAlign = "left"; x.fillText(a, -all / 2, 398); x.fillText(b, -all / 2 + w1 + gap, 398); x.restore();
    const ox = 512 + (-all / 2 + w1 + gap / 2) * k; x.fillStyle = "#f08a24"; x.beginPath(); x.arc(ox, 300, 42 * Math.max(k, .8), 0, 7); x.fill(); x.fillStyle = "#1c8a4c"; x.beginPath(); x.ellipse(ox + 20, 246, 20, 9, -.7, 0, 7); x.fill(); t.needsUpdate = true; dirty = true; }

  // --- the cars ---
  const dialsTex = (() => { const c = document.createElement("canvas"); c.width = 512; c.height = 135; const x = c.getContext("2d"); x.fillStyle = "#020203"; x.fillRect(0, 0, 512, 135); for (const [cx, r, a] of [[150, 58, -2.2], [362, 58, -2.55], [256, 34, -1.2], [470, 28, -1.9], [42, 28, -1.4]]) { x.strokeStyle = "#ffb070"; for (let i = 0; i <= 10; i++) { const q = -3.9 + i * .47; x.lineWidth = i % 2 ? 1.5 : 3; x.beginPath(); x.moveTo(cx + Math.cos(q) * r, 74 + Math.sin(q) * r); x.lineTo(cx + Math.cos(q) * (r - 8), 74 + Math.sin(q) * (r - 8)); x.stroke(); } x.strokeStyle = "#ff4a2a"; x.lineWidth = 3; x.beginPath(); x.moveTo(cx, 74); x.lineTo(cx + Math.cos(a) * r * .8, 74 + Math.sin(a) * r * .8); x.stroke(); } const t = new THREE.CanvasTexture(c); t.flipY = false; t.colorSpace = THREE.SRGBColorSpace; return t; })();
  const cars = {}; let ready = false;
  const lampMat = (c) => new THREE.MeshStandardMaterial({ color: c, roughness: .25, emissive: new THREE.Color(1, 1, 1), emissiveIntensity: 0 });
  function dress(root, who) {
    const P = who !== "coupe", leds = [], wheels = [], M = {};
    root.traverse(o => { const m = /wheel(\d)$/.exec(o.name || ""); if (m) wheels.push(o); if (!o.isMesh) return; const kind = o.material.name; let n = ""; for (let p = o; p && !/^(police|coupe)_/.test(n); p = p.parent) n = p.name || "";
      if (/_led/.test(n)) { const id = /led([FRS])(\d)/.exec(n), red = id[1] === "S" ? id[2] === "1" : +id[2] < 4; o.material = new THREE.MeshStandardMaterial({ color: 0x101015, roughness: .3, emissive: red ? RED : BLUE, emissiveIntensity: 0 }); leds.push({ m: o.material, row: id[1], i: +id[2], red }); return; }
      if (/_mdt/.test(n)) { o.material = M.mdt = new THREE.MeshBasicMaterial({ color: 0x000000 }); return; }
      if (/_gauges|_radiolcd/.test(n)) { o.material = new THREE.MeshBasicMaterial({ color: new THREE.Color(/gauges/.test(n) ? 0xffa050 : 0x68ff9a).multiplyScalar(0) }); if (/gauges/.test(n)) o.material.map = dialsTex; (M.dials ||= []).push([o.material, new THREE.Color(/gauges/.test(n) ? 0xffffff : 0x2a9a60)]); return; }
      if (!M[kind]) { const phys = (o2) => new THREE.MeshPhysicalMaterial(o2); M[kind] = kind === "paint" || kind === "paint2" ? phys({ map: P ? police.t : other.t, roughness: .42, metalness: P ? 0 : .15, clearcoat: 1, clearcoatRoughness: .06 }) : kind === "glass" ? phys({ color: 0x05070a, roughness: .04, metalness: 0, transparent: true, opacity: .5, clearcoat: 1, side: 2, depthWrite: false }) : kind === "barglass" ? phys({ color: 0x8a90a0, roughness: .05, transparent: true, opacity: .16, clearcoat: 1, depthWrite: false }) :
        kind === "head" ? lampMat(0xb9c0c8) : kind === "tail" ? lampMat(0x7a0608) : kind === "amber" ? lampMat(0xa04a06) : kind === "reverse" ? lampMat(0x9a9ea4) : kind === "plate" ? new THREE.MeshStandardMaterial({ map: plates[P ? 0 : 1].t, roughness: .45, emissiveMap: plates[P ? 0 : 1].t, emissive: 0xffffff, emissiveIntensity: .05 }) :
        kind === "chrome" ? new THREE.MeshStandardMaterial({ color: 0xc9ced6, metalness: 1, roughness: .16 }) : kind === "steel" ? new THREE.MeshStandardMaterial({ color: 0x565a62, metalness: .9, roughness: .38 }) : new THREE.MeshStandardMaterial({ color: kind === "cabin" ? 0x17191f : kind === "rubber" ? 0x0b0b0c : 0x0d0e11, roughness: kind === "cabin" ? .82 : .6 });
        if (kind === "tail") M[kind].emissive.set(0xff0a08); if (kind === "amber") M[kind].emissive.set(0xff7a10); if (kind === "head") M[kind].emissive.set(0xfff0d8); }
      o.material = M[kind]; });
    const g = new THREE.Group(); g.add(root); scene.add(g); root.position.set(0, 0, 0);
    const lamps = P ? [flare(RED, 2.6), flare(BLUE, 2.6)] : [], heads = [-1, 1].map(s => { const f = flare(0xffe9c8, 1.9); f.position.set(P ? 2.72 : 2.5, P ? .63 : .55, s * .60); g.add(f); return f; }); lamps.forEach((f, i) => { f.position.set(-.32, 1.60, i ? .30 : -.30); g.add(f); });
    return { g, M, leds, wheels, lamps, heads, P };
  }
  const manager = new THREE.LoadingManager();
  new GLTFLoader(manager).setMeshoptDecoder(MeshoptDecoder).load(opts.cars, gltf => {
    const find = n => gltf.scene.getObjectByName(n); const a = find("police"), b = find("coupe"), a2 = a.clone(true); a.removeFromParent(); b.removeFromParent();
    cars.a = dress(a, "police"); cars.c = dress(a2, "second"); cars.b = dress(b, "coupe");
    new THREE.TextureLoader(manager).load(opts.screen, t => { t.flipY = false; t.colorSpace = THREE.SRGBColorSpace; t.anisotropy = 8; cars.a.M.mdt.map = t; cars.a.M.mdt.needsUpdate = true; });
    if (opts.agency) livery(opts.agency); coupePaint(opts.paint || "#2aa39d"); plate(0, "LPD", "FR"); plate(1, ...(opts.plate || ["QWE", "4RT"]));
    ready = true; resize(); opts.ready && opts.ready();
  }, undefined, e => opts.failed && opts.failed(e));

  // --- the picture ---
  const composer = new EffectComposer(renderer, new THREE.WebGLRenderTarget(4, 4, { type: THREE.HalfFloatType, samples: small ? 2 : 4 }));
  composer.addPass(new RenderPass(scene, camera)); const bloom = new UnrealBloomPass(new THREE.Vector2(256, 256), .42, .75, .92); composer.addPass(bloom); composer.addPass(new OutputPass());
  let ratio = Math.min(devicePixelRatio || 1, small ? 1.6 : 1.75), W = 0, H = 0;
  function resize() { W = canvas.clientWidth || innerWidth; H = canvas.clientHeight || innerHeight; renderer.setPixelRatio(ratio); renderer.setSize(W, H, false); composer.setPixelRatio(ratio); composer.setSize(W, H); const k = small ? .5 : .62; road.getRenderTarget().setSize(Math.max(256, Math.round(W * ratio * k)), Math.max(256, Math.round(H * ratio * k))); dirty = true; }
  addEventListener("resize", resize);

  const A = new THREE.Vector3(), B = new THREE.Vector3(), L = new THREE.Vector3(), pos = new THREE.Vector3(), look = new THREE.Vector3(); let bob = 0;
  const place = (s, v, out, gap) => out.set(v[0] + (s.ahead ? gap : 0), v[1], v[2]);
  // on a tall screen the picture is above the words: further away, or from a place of its own
  const seat = (s, tall) => { if (!tall) return s; const m = s.small || {}, d = m.cam ? 1 : clamp(1.28 + (.95 - W / H) * .9, 1.28, 1.72), cam = m.cam || s.cam.map((v, j) => s.look[j] + (v - s.look[j]) * d); return { cam, look: m.look || s.look, ahead: s.ahead, fov: (m.fov || s.fov) * (m.cam ? 1.25 : 1.12), up: m.up || .17, shift: 0 }; };
  function frameCamera(t) {
    const n = SHOTS.length - 1, p = clamp(now.p, 0, n), i = Math.min(n - 1, Math.floor(p)), f = p - i, tall = W / H < .95, a = seat(SHOTS[i], tall), b = { ...seat(SHOTS[i + 1], tall), cut: SHOTS[i + 1].cut, via: SHOTS[i + 1].via };
    let k = b.cut ? (f < .5 ? 0 : 1) : ease(clamp((f - .12) / .76)); if (calm) k = f < .5 ? 0 : 1;
    place(a, a.cam, A, now.gap); place(b, b.cam, B, now.gap); pos.lerpVectors(A, B, k); if (b.via && k > 0 && k < 1) { const v = b.via, w = 4 * k * (1 - k); pos.x += (v[0] - (A.x + B.x) / 2) * w * .9; pos.y += (v[1] - (A.y + B.y) / 2) * w; pos.z += (v[2] - (A.z + B.z) / 2) * w; }
    place(a, a.look, A, now.gap); place(b, b.look, B, now.gap); look.lerpVectors(A, B, k);
    const fov = mix(a.fov, b.fov, k), shift = mix(a.shift, b.shift, k); if (!calm) { const s = now.speed / 44; pos.y += Math.sin(t * 7.3) * .012 * s; pos.x += Math.sin(t * .31) * .05; pos.z += Math.cos(t * .27) * .05 + Math.sin(t * 5.1) * .010 * s; }
    if (!calm && opts.pointer) { const q = opts.pointer(); pos.z += q.x * .35 * (1 - clamp(p / 6)); pos.y += q.y * .12; }
    camera.near = p > 4.3 && p < 5.7 ? .02 : .12; camera.fov = fov; camera.aspect = W / H; camera.position.copy(pos); camera.position.y = Math.max(.25, camera.position.y); camera.lookAt(look);
    if (tall) camera.setViewOffset(W, H, 0, H * mix(a.up, b.up, k), W, H); else camera.setViewOffset(W, H, -W * shift, 0, W, H); camera.updateProjectionMatrix();
    return b.cut || calm ? 1 - Math.min(1, Math.abs(f - .5) * (calm ? 14 : 5)) : 0;
  }

  // Lights in stages, as in the mod: 1 the back, 2 all round, 3 everything, quick. The lamps may flicker; what they throw over the
  // whole picture goes over slowly, less than three times a second, and not at all for those who asked for less motion.
  const STAGE = [null, { rate: 1.1, front: 0, back: 1, k: .55 }, { rate: 1.25, front: 1, back: 1, k: .85 }, { rate: 1.45, front: 1, back: 1, k: 1.15 }];
  function police3(car, stage, t, lights, uni, off) {
    const s = STAGE[stage], x = car.g.position.x, z = car.g.position.z, k = s && now.power > .02 ? now.power : 0; let R = 0, B = 0;
    if (k) { const w = calm ? .5 : .5 + .5 * Math.tanh(2.4 * Math.sin(2 * Math.PI * s.rate * t + off)); R = s.k * w * k; B = s.k * (1 - w) * k; }
    for (const l of car.leds) { let on = 0; if (k && (l.row === "S" || (l.row === "F" ? s.front : s.back))) { const mine = calm || (l.red ? Math.sin(2 * Math.PI * s.rate * t + off) > -.05 : Math.sin(2 * Math.PI * s.rate * t + off) < .05), fast = calm || stage < 2 || Math.sin(2 * Math.PI * (stage > 2 ? 9 : 6) * t + l.i * (stage > 2 ? 1.6 : 0)) > -.35; on = mine && fast ? 1 : 0; } l.m.emissive.setHex(allBlue || !l.red ? BLUE : RED); l.m.emissiveIntensity = on * 9 * k; }
    const [a, b] = lights; a.color.setHex(allBlue ? BLUE : RED); a.position.set(x - .2, 2.15, z - .75); b.position.set(x - .2, 2.15, z + .75); const inside = mix(.22, 1, clamp(Math.abs(now.p - 5) * 2.2)); a.intensity = R * 13 * inside; b.intensity = B * 19 * inside;
    car.lamps[0].material.color.setHex(allBlue ? BLUE : RED); car.lamps[0].material.opacity = R * .34; car.lamps[1].material.opacity = B * .46;
    if (allBlue) { uni[0].value.set(x, z, 1.7, 0); uni[1].value.set(x, z, 1.7, (R + B) * 1.1); } else { uni[0].value.set(x - .2, z - .8, 1.7, R * 1.0); uni[1].value.set(x - .2, z + .8, 1.7, B * 1.25); }
  }

  let last = 0, slow = 0, frames = 0, late = 0, on = true, raf = 0; const clock = () => performance.now() / 1000;
  function step() {
    raf = 0; if (!on) return; raf = requestAnimationFrame(step); if (!ready) return;
    const t = clock(), dt = Math.min(.05, last ? t - last : .016), real = last ? t - last : 0; last = t;
    const n = SHOTS.length - 1, follow = calm ? 1 : 1 - Math.exp(-dt * 6.5); now.p = mix(now.p, clamp(want.p, 0, n), follow);
    const i = Math.min(n - 1, Math.floor(now.p)), f = now.p - i, a = SHOTS[i], b = SHOTS[i + 1], k = b.cut ? (f < .5 ? 0 : 1) : ease(clamp((f - .12) / .76)), soft = 1 - Math.exp(-dt * 1.6), near = SHOTS[Math.round(now.p)];
    now.gap = mix(a.gap, b.gap, k); now.speed = mix(now.speed, calm ? 0 : mix(a.speed, b.speed, k), 1 - Math.exp(-dt * 3)); now.dist += now.speed * dt; now.power = mix(now.power, want.duty ? 1 : 0, 1 - Math.exp(-dt * 5)); now.heli = mix(now.heli, near.heli || 0, soft * 1.6); now.second = near.second ? 1 : 0;
    const chase = clamp(now.p - 5.4) * (1 - clamp(now.p - 6.4)), sway = calm ? 0 : Math.sin(t * .9) * .5 * chase, stage = want.stage ?? near.stage, pw = now.power;
    const { a: CA, b: CB, c: CC } = cars; const atStop = clamp(1 - Math.abs(now.p - 4.5) / 1.1);
    CA.g.position.set(0, 0, -.35 * atStop + sway * .4); CA.g.rotation.y = .05 * atStop + (calm ? 0 : Math.cos(t * .9) * .018 * chase);
    CB.g.position.set(now.gap, 0, LANE + (now.p > 5.4 ? -1.2 + sway * 2.1 : .15)); CB.g.rotation.y = calm ? 0 : -Math.cos(t * .9) * .045 * chase; CB.g.visible = now.gap < 58;
    CC.g.visible = !!now.second; CC.g.position.set(now.p > 6.5 ? 9.5 : -7.2, 0, now.p > 6.5 ? -3.7 : -3.3 - sway * .5); 
    for (const c of [CA, CB, CC]) { for (const w of c.wheels) w.rotation.z -= now.speed * dt / .335; }
    if (!calm) { const s = Math.min(1, now.speed / 20); CA.g.position.y = Math.sin(t * 11) * .004 * s; CB.g.position.y = Math.sin(t * 12.3 + 1) * .004 * s; CC.g.position.y = Math.sin(t * 10.1 + 2) * .004 * s; }
    police3(CA, stage, t, [lr, lb], [RU.red, RU.blue], 0); if (CC.g.visible) police3(CC, stage, t, [lr2, lb2], [RU.red2, RU.blue2], 1.9); else { lr2.intensity = lb2.intensity = 0; RU.red2.value.w = RU.blue2.value.w = 0; }
    const gy = a => { a.M.head.emissiveIntensity = 5.5 * pw; a.M.tail.emissiveIntensity = .5 + pw * (now.speed < 2 ? 2.4 : .7); a.M.amber.emissiveIntensity = .12; for (const h of a.heads) h.material.opacity = .55 * pw * clamp((camera.position.x - a.g.position.x - 1) / 4); }; gy(CA); gy(CC);
    for (const [m, c] of CA.M.dials) m.color.copy(c).multiplyScalar(pw * (Math.abs(now.p - 5) < .6 && W / H > .95 ? .3 : 1.5)); CA.M.mdt.color.setScalar(CA.M.mdt.map ? 1.25 * pw : 0);
    const stopped = near.ahead || Math.abs(now.p - 5) < .6, blink = calm || (t * 1.4) % 1 < .5 ? 1 : 0; CB.M.head.emissiveIntensity = 4; CB.M.tail.emissiveIntensity = stopped ? 1.5 : 1.0; CB.M.amber.emissiveIntensity = stopped ? .15 + 2.6 * blink : .15; for (const h of CB.heads) h.material.opacity = 0; CB.M.plate.emissiveIntensity = .16; CA.M.plate.emissiveIntensity = .12;
    beamLight.position.set(2.5, .75, CA.g.position.z); beamLight.target.position.set(20, .35, CA.g.position.z); beamLight.intensity = (near.ahead || Math.abs(now.p - 5) < .7 ? 7 : 34) * pw;
    RU.head.value.set(2.75, CA.g.position.z, 0, pw * mix(1, .42, clamp(1.6 - Math.abs(now.p - 4.5)))); RU.head2.value.set(CC.g.position.x + 2.75, CC.g.position.z, 0, CC.g.visible ? pw : 0); RU.tail.value.set(CB.g.position.x - 2.7, CB.g.position.z, .8, CB.g.visible ? .10 : 0);
    heliLight.position.set(CB.g.position.x - 6, 32, 7); heliLight.target.position.set(CB.g.position.x - .4, 0, CB.g.position.z); heliLight.intensity = 190 * now.heli; RU.heli.value.set(CB.g.position.x - .4, CB.g.position.z, 3.6, now.heli); shaft.visible = now.heli > .02; if (shaft.visible) { A.copy(heliLight.position); B.copy(heliLight.target.position); shaft.position.lerpVectors(A, B, .5); shaft.quaternion.setFromUnitVectors(L.set(0, 1, 0), pos.subVectors(A, B).normalize()); shaft.material.uniforms.k.value = now.heli; }
    RU.carA.value.set(CA.g.position.x, CA.g.position.z); RU.carB.value.set(CB.g.position.x, CB.g.position.z); RU.carC.value.set(CC.g.visible ? CC.g.position.x : -90, CC.g.position.z); RU.dist.value = now.dist % 45864; // (a whole number of dashes, lamps and noise)
    for (let j = 0; j < 2; j++) { const l = street[j], d = now.dist, x = ((j * LAMPS + 8 - d) % (2 * LAMPS) + 2 * LAMPS) % (2 * LAMPS) - LAMPS; l.position.set(x, 7.2, 6.4); l.intensity = 40 * clamp((LAMPS - Math.abs(x)) / 6) * clamp(1 + x * camera.position.x / 90, .06, 1); }
    cabin.intensity = 1.1 * pw * clamp(1 - Math.abs(now.p - 5) * 2.4);
    for (const go of passing) go(now.dist);
    const dip = frameCamera(t); canvas.style.opacity = dip > 0 ? String(1 - dip) : "";
    composer.render(dt); frames++;
    // A slower computer gets fewer pixels, then no glow. One that still crawls gets the picture instead.
    late = real >= .12 ? late + 1 : 0; if (late > 12) { run(false); opts.failed?.(new Error("too slow for the live road")); return; }
    if (real > 0 && real < .12) { slow = mix(slow || real, real, .04); if (frames > 100 && slow > .027) { if (ratio > .8) { ratio = Math.max(.75, ratio * .82); resize(); } else if (bloom.enabled) { bloom.enabled = false; } frames = 0; slow = .016; } }
  }
  const run = v => { if (v === on && raf) return; on = v; last = 0; if (on && !raf) raf = requestAnimationFrame(step); };
  document.addEventListener("visibilitychange", () => run(!document.hidden && wanted)); let wanted = true;
  resize(); raf = requestAnimationFrame(step);
  return { at: p => { want.p = p; }, duty: v => { want.duty = v; }, stage: s => { want.stage = s; }, agency: livery, paint: coupePaint, plate: (a, b) => plate(1, a, b), show: v => { wanted = v; run(v && !document.hidden); }, state: () => ({ ...now, stage: want.stage, ratio, bloom: bloom.enabled, ready, ms: slow * 1000, calls: renderer.info.render.calls }), jump: p => { want.p = now.p = p; } };
}
