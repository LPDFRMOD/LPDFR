// Runs a plate the way the mod does: the plate decides who and what comes back, so the same one always answers the same.
(function () {
  "use strict";
  var $ = function (s) { return document.querySelector(s); };
  var FIRST = "Marcus Darnell Tyler Luis Kevin Andre Dustin Hector Raymond Curtis Wade Omar Travis Jerome Felix Brandon Dale Trent Ramon Bobby Carlos Derek Javier Shane Tony Malik Cody Eddie Victor Lamar Mason Rico Elena Sofia Jasmine Brianna Monica Carmen Tamara Kayla Nadia Gabriela Destiny Heather Lucia Amber Rosa Yolanda Marisol Keisha Crystal Ines Tiffany Daniela Megan Alexis Brenda Valeria Shonda Kristen Paola Dana Latoya Jenna".split(" ");
  var LAST = "Alvarez Brooks Castillo Dawson Espinoza Fletcher Gomez Harper Ibarra Jenkins Keller Lozano Mercer Navarro Owens Pruitt Quintana Reyes Sutton Torres Underwood Vega Whitaker Yates Zamora Boone Cruz Delgado Ellison Fuentes Grady Holloway Pickett Salas Tolliver Varela Witt Arceneaux Batiste Coley".split(" ");
  var WARRANTS = ["failure to appear", "grand theft auto", "armed robbery", "aggravated assault", "possession with intent", "probation violation", "burglary", "hit and run", "unpaid child support", "parole violation", "felony fraud", "domestic battery"];
  var PAINT = ["#2aa39d", "#e0637c", "#e8e4d6", "#d9a01f", "#5f7fc4", "#7d8a86"];
  var input = $("#plate"), plate = $("[data-plate]"), car = $("[data-car]"), flash = $(".flash"), answer = $("[data-answer]");
  var calm = window.matchMedia("(prefers-reduced-motion: reduce)");
  var paint = 0, timer = 0;

  function roller(text) { // a few steady numbers out of a plate
    var h = 2166136261;
    for (var i = 0; i < text.length; i++) h = Math.imul(h ^ text.charCodeAt(i), 16777619);
    return function (n) {
      h = Math.imul(h ^ (h >>> 15), 2246822519); h = Math.imul(h ^ (h >>> 13), 3266489917); h ^= h >>> 16;
      return (h >>> 0) % n;
    };
  }
  function lookUp(text) {
    if (text === "LPDFR") return { owner: "Leonida Police Department", said: "the Leonida Police Department", registration: "Valid", insurance: "Insured" };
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

  function show() {
    var t = clean(input.value), letters = bare(t).slice(0, 7), gap = t.indexOf(" ");
    var cut = gap > 0 && gap < letters.length ? gap : Math.ceil(letters.length / 2);
    if (bare(t).length > 7) t = letters;
    if (input.value !== t) input.value = t;
    $("[data-first]").textContent = letters.slice(0, cut);
    $("[data-last]").textContent = letters.slice(cut);
    fit();
  }
  function fit() { // long plates have narrower letters, as real ones do, and only then smaller ones
    var box = $(".letters"), wide = 0;
    box.style.removeProperty("--size"); box.style.removeProperty("--narrow");
    for (var i = 0; i < box.children.length; i++) wide += box.children[i].offsetWidth || box.children[i].getBoundingClientRect().width;
    var ratio = Math.min(1, plate.clientWidth * .85 / (wide + plate.clientWidth * .03)), narrow = Math.max(.82, ratio);
    box.style.setProperty("--narrow", narrow.toFixed(3)); box.style.setProperty("--size", (ratio / narrow).toFixed(3));
  }
  function run() {
    var text = bare(clean(input.value));
    if (!text) { input.focus(); return; }
    clearTimeout(timer);
    flash.classList.remove("on");
    answer.classList.add("waiting");
    timer = setTimeout(function () {
      var r = lookUp(text), line = "1 Robert 27, vehicle comes back registered to " + (r.said || r.owner);
      if (r.registration !== "Valid") line += r.registration === "Expired" ? ", registration expired" : ", no current registration";
      if (r.insurance !== "Insured") line += ", no insurance on file";
      line += r.stolen ? ". Be advised, the vehicle is reported stolen. Felony stop." : ", no stolen report.";
      if (r.wanted) line += " Be advised, the registered owner is wanted: " + r.wanted + ".";
      var minor = r.registration !== "Valid" ? r.registration : r.insurance !== "Insured" ? "Uninsured" : "";
      var hit = r.stolen || r.wanted, pill = $("[data-status]");
      pill.textContent = r.stolen ? "Stolen" : r.wanted ? "Wanted owner" : minor || "Clear";
      pill.className = "pill " + (hit ? "hit" : minor ? "minor" : "clear");
      $("[data-said]").textContent = "“" + line + "”";
      $("[data-owner]").textContent = r.owner;
      $("[data-registration]").textContent = r.registration;
      $("[data-insurance]").textContent = r.insurance;
      answer.classList.remove("waiting");
      if (hit) { void flash.offsetWidth; flash.classList.add("on"); }
    }, 550);
  }
  function madeUp() {
    var L = "ABCDEFGHJKLMNPQRSTUVWXYZ", l = function () { return L[Math.floor(Math.random() * L.length)]; }, d = function () { return Math.floor(Math.random() * 10); };
    return Math.random() < .5 ? l() + l() + l() + " " + d() + l() + l() : "" + d() + d() + d() + " " + l() + l() + l();
  }
  function nextCar() {
    var change = function () {
      paint = (paint + 1) % PAINT.length;
      car.style.setProperty("--paint", PAINT[paint]);
      input.value = madeUp(); show(); run();
    };
    flash.classList.remove("on");
    if (calm.matches) { change(); return; }
    if (car.classList.contains("away") || car.classList.contains("behind")) return;
    car.classList.add("away");
    setTimeout(function () {
      car.classList.remove("away"); car.classList.add("behind"); change();
      void car.offsetWidth; car.classList.remove("behind");
    }, 340);
  }
  input.addEventListener("focus", function () { input.select(); plate.classList.add("chosen"); });
  input.addEventListener("blur", function () { plate.classList.remove("chosen"); });
  input.addEventListener("input", function () { plate.classList.remove("chosen"); show(); });
  plate.addEventListener("submit", function (e) { e.preventDefault(); input.blur(); run(); });
  $("[data-run]").addEventListener("click", run);
  $("[data-next]").addEventListener("click", nextCar);
  show();
  if (document.fonts && document.fonts.ready) document.fonts.ready.then(fit);
  window.addEventListener("resize", fit);

  // On a phone the wide drawings slide sideways: start where something happens.
  document.querySelectorAll("[data-from]").forEach(function (e) { e.scrollLeft = e.scrollWidth * e.getAttribute("data-from"); });

  // The newest release, so that this page needs no edit when one comes out. Without an answer, what the page says stands.
  function newer(a, b) { // is a at least b
    a = a.split("."); b = b.split(".");
    for (var i = 0; i < 3; i++) if ((+a[i] || 0) !== (+b[i] || 0)) return (+a[i] || 0) > (+b[i] || 0);
    return true;
  }
  if (window.fetch) fetch("https://api.github.com/repos/LPDFRMOD/LPDFR/releases?per_page=100").then(function (r) { return r.ok ? r.json() : []; }).then(function (all) {
    all = all.filter(function (r) { return !r.draft; });
    if (!all.length) return;
    var version = all[0].tag_name.replace(/^v/, ""), zip = all[0].assets.filter(function (a) { return /\.zip$/.test(a.name); })[0], n = 0;
    document.querySelectorAll("[data-version]").forEach(function (e) { e.textContent = version; });
    if (zip) document.querySelectorAll("[data-download]").forEach(function (e) { e.href = zip.browser_download_url; });
    all.forEach(function (r) { r.assets.forEach(function (a) { n += a.download_count; }); });
    var count = $("[data-count]");
    count.textContent = "Downloaded " + n.toLocaleString("en-US") + " times so far."; count.hidden = false;
    if (newer(version, "0.9.8")) { $("[data-next-title]").textContent = "New since 0.9.8"; $("[data-next-text]").textContent = "They’re in the download."; }
  }).catch(function () {});
})();
