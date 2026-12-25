// The page round the road: what scrolling shows, the control head, the siren, the plates, and the newest release.
(function () {
  "use strict";
  var $ = function (s) { return document.querySelector(s); }, $$ = function (s) { return Array.prototype.slice.call(document.querySelectorAll(s)); };
  var calm = window.matchMedia("(prefers-reduced-motion: reduce)").matches, road = null;
  var ride = $("[data-ride]"), stage = $(".stage"), dock = $("[data-dock]"), scenes = $$(".scene"), onDuty = false, at = 0, scene = -1, lights = null, inRide = true;

  // ---- plates: the plate decides who and what comes back, so the same one always answers the same ----
  var FIRST = "Marcus Darnell Tyler Luis Kevin Andre Dustin Hector Raymond Curtis Wade Omar Travis Jerome Felix Brandon Dale Trent Ramon Bobby Carlos Derek Javier Shane Tony Malik Cody Eddie Victor Lamar Mason Rico Elena Sofia Jasmine Brianna Monica Carmen Tamara Kayla Nadia Gabriela Destiny Heather Lucia Amber Rosa Yolanda Marisol Keisha Crystal Ines Tiffany Daniela Megan Alexis Brenda Valeria Shonda Kristen Paola Dana Latoya Jenna".split(" ");
  var LAST = "Alvarez Brooks Castillo Dawson Espinoza Fletcher Gomez Harper Ibarra Jenkins Keller Lozano Mercer Navarro Owens Pruitt Quintana Reyes Sutton Torres Underwood Vega Whitaker Yates Zamora Boone Cruz Delgado Ellison Fuentes Grady Holloway Pickett Salas Tolliver Varela Witt Arceneaux Batiste Coley".split(" ");
  var WARRANTS = ["failure to appear", "grand theft auto", "armed robbery", "aggravated assault", "possession with intent", "probation violation", "burglary", "hit and run", "unpaid child support", "parole violation", "felony fraud", "domestic battery"];
  var PAINT = ["#2aa39d", "#d9506e", "#e8e4d6", "#d9971f", "#4d6fc0", "#6d3f9c", "#3a3f46"];
  var input = $("#plate"), form = $("[data-plate]"), answer = $("[data-answer]"), paint = 0, timer = 0;
  function roller(text) {
    var h = 2166136261;
    for (var i = 0; i < text.length; i++) h = Math.imul(h ^ text.charCodeAt(i), 16777619);
    return function (n) { h = Math.imul(h ^ (h >>> 15), 2246822519); h = Math.imul(h ^ (h >>> 13), 3266489917); h ^= h >>> 16; return (h >>> 0) % n; };
  }
  function lookUp(text) {
    if (text === "LPDFR") return { owner: "the Leonida Police Department", registration: "Valid", insurance: "Insured" };
    var roll = roller(text), r = { owner: FIRST[roll(FIRST.length)] + " " + LAST[roll(LAST.length)] }, reg = roll(100);
    r.registration = reg < 74 ? "Valid" : reg < 92 ? "Expired" : "Unregistered";
    r.insurance = roll(100) < 80 ? "Insured" : "No insurance";
    var trouble = roll(100); // (more of it than on the game's roads)
    r.stolen = trouble < 20;
    if (trouble >= 20 && trouble < 38) r.wanted = WARRANTS[roll(WARRANTS.length)];
    return r;
  }
  function clean(text) { return text.toUpperCase().replace(/[^A-Z0-9 ]/g, "").replace(/ +/g, " ").replace(/^ /, ""); }
  function bare(text) { return text.replace(/ /g, ""); }
  function halves() {
    var t = clean(input.value), letters = bare(t).slice(0, 7), gap = t.indexOf(" "), cut = gap > 0 && gap < letters.length ? gap : Math.ceil(letters.length / 2);
    if (bare(t).length > 7) t = letters;
    if (input.value !== t) input.value = t;
    return [letters.slice(0, cut), letters.slice(cut)];
  }
  function show() { var h = halves(); if (road) road.plate(h[0], h[1]); }
  function run() {
    var text = bare(clean(input.value));
    if (!text) { input.focus(); return; }
    clearTimeout(timer); answer.classList.add("waiting"); chirp();
    timer = setTimeout(function () {
      var r = lookUp(text), line = "1 Robert 27, vehicle comes back registered to " + r.owner;
      if (r.registration !== "Valid") line += r.registration === "Expired" ? ", registration expired" : ", no current registration";
      if (r.insurance !== "Insured") line += ", no insurance on file";
      line += r.stolen ? ". Be advised, the vehicle is reported stolen. Felony stop." : ", no stolen report.";
      if (r.wanted) line += " Be advised, the registered owner is wanted: " + r.wanted + ".";
      var minor = r.registration !== "Valid" ? r.registration : r.insurance !== "Insured" ? "Uninsured" : "", hit = r.stolen || r.wanted, pill = $("[data-status]");
      pill.textContent = r.stolen ? "Stolen" : r.wanted ? "Wanted owner" : minor || "Clear";
      pill.className = "pill " + (hit ? "hit" : minor ? "minor" : "clear");
      $("[data-said]").textContent = "“" + line + "”";
      $("[data-registration]").textContent = r.registration; $("[data-insurance]").textContent = r.insurance;
      answer.classList.remove("waiting");
      if (road && lights === null) road.stage(hit ? 3 : null);
    }, 550);
  }
  function madeUp() {
    var L = "ABCDEFGHJKLMNPQRSTUVWXYZ", l = function () { return L[Math.floor(Math.random() * L.length)]; }, d = function () { return Math.floor(Math.random() * 10); };
    return Math.random() < .5 ? l() + l() + l() + " " + d() + l() + l() : "" + d() + d() + d() + " " + l() + l() + l();
  }
  input.addEventListener("focus", function () { input.select(); });
  input.addEventListener("input", show);
  form.addEventListener("submit", function (e) { e.preventDefault(); run(); });
  $("[data-next]").addEventListener("click", function () { paint = (paint + 1) % PAINT.length; if (road) road.paint(PAINT[paint]); input.value = madeUp(); show(); run(); });

  // ---- agencies. The paint is a sketch, not the game's ----
  var W = "#eef0f2", K = "#101216", AGENCIES = [
    ["Vice City Police Department", "POLICE", W, "#1a479c", "#e3b03a", "#12275c", "sweep"], ["Vice Beach Police Department", "POLICE", W, "#0f8f96", "#ff8a6a", "#0b4a52", "sweep"],
    ["Vice-Dale Police Department", "POLICE", K, "#eef0f2", "#4a7fe0", "#101216", "doors"], ["Hamlet Police Department", "POLICE", W, "#7a1f2b", "#d9c08a", "#f6ead2", "band"],
    ["Capri Police Department", "POLICE", "#16244a", "#eef0f2", "#c9a24a", "#16244a", "doors"], ["Belville Police Department", "POLICE", W, "#22506e", "#8fc1dc", "#17384e", "sweep"],
    ["Waning Sands Police Department", "POLICE", "#e9e2d0", "#8a4c1c", "#5a3a1c", "#fff1dc", "band"], ["Ambrosia Police Department", "POLICE", W, "#2f6b3c", "#d8a93a", "#1f4a29", "sweep"],
    ["Watson Bay Police Department", "POLICE", K, "#eef0f2", "#2f9aa6", "#101216", "doors"], ["Key Lento Police Department", "POLICE", W, "#1f86c9", "#ffd05a", "#0f4a78", "sweep"],
    ["Port Gellhorn Police Department", "POLICE", K, "#2b2f38", "#c8ccd4", "#eef0f2", "band"], ["Leonard County Sheriff", "SHERIFF", W, "#1f5a34", "#d9aa3c", "#17442a", "sweep"],
    ["Lummox County Sheriff", "SHERIFF", "#1d4a30", "#d9aa3c", "#eef0f2", "#102a1b", "band"], ["Mariana County Sheriff", "SHERIFF", W, "#5a3a1c", "#d9aa3c", "#3c2611", "sweep"],
    ["Kelly County Sheriff", "SHERIFF", K, "#d9aa3c", "#eef0f2", "#101216", "doors"], ["Leonida Highway Patrol", "STATE TROOPER", K, "#c79a3c", "#c79a3c", "#101216", "band"]
  ].map(function (a) { var light = a[2] === W || a[2] === "#e9e2d0", dark = a[6] === "band" ? a[3] : a[5]; return { name: a[0], word: a[1], body: a[2], one: a[3], two: a[4], ink: a[5], look: a[6], small: a[6] === "doors" ? a[5] : light ? dark : "#eef0f2", tag: a[6] === "doors" || a[2] === K ? "#eef0f2" : a[3], roof: light ? dark : "#eef0f2", blue: /Highway/.test(a[0]) }; });
  var agency = 0;
  $$("[data-agency]").forEach(function (b) { b.addEventListener("click", function () { agency = (agency + +b.getAttribute("data-agency") + AGENCIES.length) % AGENCIES.length; $("[data-agency-name]").textContent = AGENCIES[agency].name; $("[data-agency-count]").textContent = (agency + 1) + " of " + AGENCIES.length; if (road) road.agency(AGENCIES[agency]); }); });

  // ---- calls ----
  var CALLS = [["Shoplifter", "Security at 247 Gas in Belville reports a shoplifter who just ran out."], ["Fight outside a bar", "Bouncers in Little Cuba report a brawl spilling into the street."], ["Break-in", "An alarm in Ocean Beach went off after closing. Someone is still inside."], ["Domestic", "Neighbours in Hamlet report a couple screaming at each other. It may be getting physical."], ["Armed robbery", "A clerk in Vice Beach reports a robbery at gunpoint. The suspect is still nearby."], ["Officer needs help", "An officer is being attacked in Port Gellhorn. All available units respond."]], call = 0, typing = 0;
  $("[data-call]").addEventListener("click", function () {
    call = (call + 1) % CALLS.length; clearInterval(typing); chirp(); $("[data-call-title]").textContent = CALLS[call][0]; var p = $("[data-call-text]"), text = CALLS[call][1], n = 0;
    if (calm) { p.textContent = text; return; }
    typing = setInterval(function () { n += 2; p.textContent = text.slice(0, n); if (n >= text.length) clearInterval(typing); }, 26);
  });

  // ---- sound: made here, and only when asked for ----
  var audio = null, out, siren = null, horn = null, tone = "";
  function sound() {
    if (!audio) {
      var A = window.AudioContext || window.webkitAudioContext; if (!A) return null;
      audio = new A(); out = audio.createGain(); out.gain.value = .5; var limit = audio.createDynamicsCompressor(); out.connect(limit); limit.connect(audio.destination);
    }
    if (audio.state === "suspended") audio.resume();
    return audio;
  }
  function speaker(level) { // a horn under the bonnet: no bass, no treble, a street round it
    var g = audio.createGain(), low = audio.createBiquadFilter(), high = audio.createBiquadFilter(), body = audio.createBiquadFilter(), echo = audio.createDelay(.5), back = audio.createGain();
    low.type = "highpass"; low.frequency.value = 420; high.type = "lowpass"; high.frequency.value = 3300; body.type = "peaking"; body.frequency.value = 1350; body.gain.value = 7; echo.delayTime.value = .17; back.gain.value = .20;
    g.gain.value = 0; g.connect(low); low.connect(body); body.connect(high); high.connect(out); high.connect(echo); echo.connect(back); back.connect(out); g.gain.setTargetAtTime(level, audio.currentTime, .03); return g;
  }
  function stop(s) { if (!s) return; s.g.gain.setTargetAtTime(0, audio.currentTime, .05); s.all.forEach(function (o) { o.stop(audio.currentTime + .4); }); }
  function osc(type, f) { var o = audio.createOscillator(); o.type = type; o.frequency.value = f; o.start(); return o; }
  function setSiren(name) {
    stop(siren); siren = null; tone = name === tone ? "" : name || "";
    $$("[data-siren]").forEach(function (b) { b.setAttribute("aria-pressed", String(b.getAttribute("data-siren") === tone)); });
    if (!tone || !sound()) return;
    var o = osc("square", 1000), o2 = osc("sawtooth", 1000), sweep = osc(tone === "wail" ? "sine" : "triangle", { wail: .21, yelp: 3.1, priority: 12.5 }[tone]), deep = audio.createGain(), g = speaker(.13);
    deep.gain.value = { wail: 460, yelp: 440, priority: 360 }[tone]; o.frequency.value = o2.frequency.value = { wail: 1060, yelp: 1080, priority: 1180 }[tone]; o2.detune.value = 5; sweep.connect(deep); deep.connect(o.frequency); deep.connect(o2.frequency); o.connect(g); o2.connect(g); siren = { g: g, all: [o, o2, sweep] };
    if (lights === null || lights < 3) setLights(3);
  }
  function blow(on) {
    $("[data-horn]").classList.toggle("held", on);
    if (!on) { stop(horn); horn = null; return; }
    if (horn || !sound()) return;
    var g = speaker(.22), all = [osc("sawtooth", 311), osc("sawtooth", 392), osc("square", 155)]; all.forEach(function (o) { o.connect(g); }); horn = { g: g, all: all };
  }
  function chirp() { // the end of a radio call, for those who are on duty already
    if (!onDuty || !audio || audio.state !== "running") return;
    var o = osc("sine", 1450), g = audio.createGain(), t = audio.currentTime; g.gain.value = 0; g.gain.setValueAtTime(.07, t); g.gain.setValueAtTime(0, t + .07); g.gain.setValueAtTime(.07, t + .11); g.gain.setValueAtTime(0, t + .16); o.frequency.setValueAtTime(1150, t + .10); o.connect(g); g.connect(out); o.stop(t + .3);
  }
  function setLights(n) { lights = n; if (road) road.stage(n); mark(); }
  function mark() { var s = lights === null ? DEFAULTS[Math.max(0, scene)] : lights; $$("[data-lights]").forEach(function (b) { b.setAttribute("aria-pressed", String(+b.getAttribute("data-lights") === s)); }); }

  // ---- duty, and what the status says in each scene (the mod's own words) ----
  var DEFAULTS = [2, 1, 3, 0, 2, 2, 3, 1], STATUS = [["On patrol", "on"], ["On patrol", "on"], ["En route", "busy"], ["On patrol", "on"], ["10-11, traffic stop", "busy"], ["10-11, traffic stop", "busy"], ["Pursuit", "hot"], ["On patrol", "on"]];
  function status() { var s = onDuty ? STATUS[Math.max(0, scene)] : ["Off duty", ""]; $("[data-status-text]").textContent = s[0]; $("[data-status-bar]").className = "status " + s[1]; }
  function duty(on, asked) {
    onDuty = on; if (road) road.duty(on); $("[data-duty]").textContent = on ? "Go off duty" : "Go on duty"; $("[data-hint]").textContent = on ? "The keys below are yours. Scroll to ride along." : "Go on duty to work the lights and siren, or scroll to ride along.";
    if (!on) { setSiren(""); lights = null; if (road) road.stage(null); } dock.hidden = !on || !inRide; status(); mark(); if (asked && on && sound()) setTimeout(chirp, 60);
  }
  $("[data-duty]").addEventListener("click", function () { duty(!onDuty, true); });
  $$("[data-lights]").forEach(function (b) { b.addEventListener("click", function () { var n = +b.getAttribute("data-lights"); setLights(b.getAttribute("aria-pressed") === "true" ? 0 : n); if (lights === 0) setSiren(""); }); });
  $$("[data-siren]").forEach(function (b) { b.addEventListener("click", function () { setSiren(b.getAttribute("data-siren")); }); });
  var hornKey = $("[data-horn]");
  hornKey.addEventListener("pointerdown", function (e) { e.preventDefault(); hornKey.focus({ preventScroll: true }); blow(true); }); ["pointerup", "pointercancel", "pointerleave", "blur"].forEach(function (n) { hornKey.addEventListener(n, function () { blow(false); }); });
  hornKey.addEventListener("contextmenu", function (e) { e.preventDefault(); });
  hornKey.addEventListener("keydown", function (e) { if ((e.key === " " || e.key === "Enter") && !e.repeat) { e.preventDefault(); blow(true); } }); hornKey.addEventListener("keyup", function () { blow(false); });
  document.addEventListener("keydown", function (e) { if (!onDuty || !inRide || e.ctrlKey || e.metaKey || e.altKey || /INPUT|TEXTAREA/.test(e.target.tagName)) return; if (e.key >= "1" && e.key <= "3") $('[data-lights="' + e.key + '"]').click(); else if (e.key.toLowerCase() === "h" && !e.repeat) blow(true); });
  document.addEventListener("keyup", function (e) { if (e.key.toLowerCase() === "h") blow(false); });
  document.addEventListener("visibilitychange", function () { if (document.hidden) { setSiren(""); blow(false); } });

  $$(".shot").forEach(function (s) { s.scrollLeft = (s.scrollWidth - s.clientWidth) / 2; });

  // ---- scrolling: each scene rests while its words are held, and the camera travels in between ----
  function scroll() {
    var vh = window.innerHeight, y = window.scrollY, top = ride.offsetTop, end = top + ride.offsetHeight, p = 0;
    for (var i = 0; i < scenes.length; i++) { var a = top + scenes[i].offsetTop, b = a + scenes[i].offsetHeight - vh; if (y >= a) p = i; if (i + 1 < scenes.length && y > b && y < b + vh) p = i + (y - b) / vh; }
    at = p; if (road) road.at(p);
    for (i = 0; i < scenes.length; i++) scenes[i].style.setProperty("--seen", Math.max(0, Math.min(1, 1.25 - Math.abs(p - i) * 2.6)).toFixed(3));
    stage.style.setProperty("--out", Math.max(0, Math.min(1, (y - (end - vh * 1.55)) / (vh * .55))).toFixed(3));
    var inside = y < end - vh * .75; $(".top").classList.toggle("solid", y > end - vh * 1.1);
    if (inside !== inRide) { inRide = inside; if (!inside) { setSiren(""); blow(false); } dock.hidden = !onDuty || !inside; } if (road) road.show(y < end);
    var now = Math.round(p); if (now !== scene) { scene = now; if (lights !== null && !tone) { lights = null; if (road) road.stage(null); } if (scene > 0 && !onDuty && road) duty(true); status(); mark(); }
    // the radar: counts up as you come to it
    var k = document.documentElement.classList.contains("flat") ? 1 : Math.max(0, Math.min(1, 1 - Math.abs(p - 3) * 1.4)), front = Math.round(41 + 31 * k), over = front - 45; $("[data-front]").textContent = front; $("[data-front]").className = over > 5 ? "over" : ""; $("[data-over]").textContent = over > 0 ? over + " over" : "in the limit"; $("[data-over]").className = over > 5 ? "over" : ""; $("[data-patrol]").textContent = Math.round(38 + 16 * k);
  }
  var waiting = false; window.addEventListener("scroll", function () { if (!waiting) { waiting = true; requestAnimationFrame(function () { waiting = false; scroll(); }); } }, { passive: true }); window.addEventListener("resize", scroll);

  // ---- the road itself, once the page is there ----
  function flat() { document.documentElement.classList.add("flat"); stage.classList.remove("live", "fresh"); if (onDuty) duty(false); road = null; scroll(); }
  var mouse = { x: 0, y: 0 }; window.addEventListener("pointermove", function (e) { if (e.pointerType === "mouse") { mouse.x += ((e.clientX / innerWidth - .5) * 2 - mouse.x) * .2; mouse.y += ((e.clientY / innerHeight - .5) * 2 - mouse.y) * .2; } }, { passive: true });
  function begin() {
    if (document.documentElement.classList.contains("flat")) return; // (decided in the head of the page: no WebGL, or saving data)
    var fonts = document.fonts ? Promise.all(['700 40px "Barlow Condensed"', '600 40px "Barlow Condensed"', "600 20px Barlow"].map(function (f) { return document.fonts.load(f); })) : Promise.resolve();
    Promise.all([import("./drive.js"), fonts.catch(function () {})]).then(function (all) {
      road = all[0].start($("[data-road]"), { cars: new URL("site/cars.glb", document.baseURI).href, screen: new URL("ui/mdt.png", document.baseURI).href, agency: AGENCIES[agency], paint: PAINT[paint], plate: halves(), calm: calm, pointer: function () { return mouse; },
        ready: function () { stage.classList.add("live", "fresh"); setTimeout(function () { stage.classList.remove("fresh"); }, 1000); }, failed: flat });
      window.lpdfrRoad = road; road.jump(at); road.duty(onDuty); scene = -1; scroll();
    }).catch(flat);
  }
  scroll(); status(); if (document.readyState === "complete") begin(); else window.addEventListener("load", begin);

  // ---- the newest release, so that this page needs no edit when one comes out. Without an answer, what the page says stands ----
  function newer(a, b) { a = a.split("."); b = b.split("."); for (var i = 0; i < 3; i++) if ((+a[i] || 0) !== (+b[i] || 0)) return (+a[i] || 0) > (+b[i] || 0); return true; }
  if (window.fetch) fetch("https://api.github.com/repos/LPDFRMOD/LPDFR/releases?per_page=100").then(function (r) { return r.ok ? r.json() : []; }).then(function (all) {
    all = all.filter(function (r) { return !r.draft; }); if (!all.length) return;
    var version = all[0].tag_name.replace(/^v/, ""), zip = all[0].assets.filter(function (a) { return /\.zip$/.test(a.name); })[0], n = 0;
    $$("[data-version]").forEach(function (e) { e.textContent = version; });
    if (zip) $$("[data-download]").forEach(function (e) { e.href = zip.browser_download_url; });
    all.forEach(function (r) { r.assets.forEach(function (a) { n += a.download_count; }); });
    var count = $("[data-count]"); count.textContent = "Downloaded " + n.toLocaleString("en-US") + " times so far."; count.hidden = false;
    if (newer(version, "0.9.8")) $$("[data-soon]").forEach(function (e) { e.textContent = "New since 0.9.8"; });
  }).catch(function () {});
})();
