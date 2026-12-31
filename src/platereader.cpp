// The automatic plate reader (ALPR) on your patrol car: it comes on with the traffic radar. Two cameras, front and back,
// read the plates of the cars around you, driven or parked, and check each one: stolen, the owner wanted, registration
// or insurance out of order. A stolen car or a wanted owner sounds a tone, says what the car looks like, and marks it
// on your screen (at its edge when the car's out of view) and on your map, and it goes on the police computer; the
// rest only shows in the panel, and on the MDT. What it reads is what dispatch would tell you: a car you stop after it
// was read has had its plate run.
//
// Cars carry their plate at the back, so one coming towards you is read once it has passed: by then it's behind you and
// driving away. So a marked car is kept from being cleared away by the game until it's dealt with or lost.
//
// In career mode it is something you're given once you've made enough stops (career.cpp). lpdfr.ini: plate_reader=0
// leaves it off, plate_reader_tags=0 leaves out the plate over a car that was just read.
#include "cards.h"
#include "carlook.h"
#include "fleet.h"
#include "hud.h"
#include "lang.h"
#include "mdt.h"
#include "platerules.h"
#include "plates.h"
#include "police.h"
#include "radio.h"
#include "ui.h"
#include "panelsize.h"
#include "wraith.h"

#include <deque>

namespace platereader
{
bool enabled = true;
bool tags = true;

namespace
{
using platerules::Hit;

constexpr double kReadAgain = 180.0;  // s before a car that was read is read again
constexpr double kSpeakAgain = 120.0; // s before the next hit gets the tone, the card and dispatch: until then it's marked only
constexpr size_t kKept = 300;         // plates remembered

struct Read
{
  Vehicle car;
  std::string plate, status, about;
  std::string look; // "White Buffalo" (only when something is wrong with it)
  Hit hit = Hit::Clear;
  bool parked = false, told = false, recovered = false;
  bool waiting = false; // a hit you haven't been told about: you were busy
  double at = 0;
};
std::deque<Read> g_reads; // the newest last
int g_count = 0, g_hits = 0;

struct Shown // what a camera's window shows
{
  platerules::Window w;
  Vehicle car;
  std::string plate, status;
  hud::PlateCard card; // the plate itself: its design and its stickers
} g_shown[2];

struct Mark
{
  Vehicle car;
  Ped driver;
  std::string plate, tag, look;
  double since = 0, until = 0;
  int blip = 0;
  bool shown = true;                        // near enough to be on the screen
  bool keptCar = false, keptDriver = false; // kept from being cleared away, by the mark
  double check = 0;                         // when to look whether it still drives, at the pace it had:
  float pace = 0.f;
};
std::vector<Mark> g_marks;

// What has no plate to read, or isn't anyone's business: police cars, trailers, boats, trains, bicycles.
std::deque<Vehicle> g_skip;
// Out of sight behind something: looked at again a moment later.
std::vector<std::pair<Vehicle, double>> g_hidden;
int g_looks = 0, g_clear = 0;
bool g_noSight = false; // the game's line-of-sight test never sees a car: left out

bool g_loaded = false, g_on = false, g_toldLocked = false;
double g_spokenAt = -1000;
bool g_busy = false; // as it was a moment ago

void load()
{
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  enabled = ini.geti("plate_reader", 1) != 0;
  tags = ini.geti("plate_reader_tags", 1) != 0;
}

Read* find(const Vehicle& v)
{
  for (auto it = g_reads.rbegin(); it != g_reads.rend(); ++it)
    if (it->car == v)
      return &*it;
  return nullptr;
}

Vector3 level(const Entity& e)
{
  const Vector3 a = game::pos(e), b = game::offset(e, 0.f, 1.f, 0.f);
  const float x = b.x - a.x, y = b.y - a.y, l = std::sqrt(x * x + y * y);
  return l < 1e-4f ? game::vec(0.f, 1.f, 0.f) : game::vec(x / l, y / l, 0.f);
}

platerules::V flat(Vector3 v)
{
  return {v.x, v.y, v.z};
}

bool hasPlate(const Vehicle& v)
{
  if (!carlook::road(v) || lightbar::policeCar(v) || v == duty::patrolCar() || fleet::madeHere(v))
    return false; // (a stolen trailer: nobody to stop, and no tow truck takes it)
  return game::halfLength(v, 2.3f) >= 0.97f; // (a bicycle is shorter than any motorcycle)
}

// You're in the middle of something: a hit is noted, but nobody interrupts you with it.
bool busy()
{
  if (pursuit::active() || contacts::stoppedCount() > 0 || callouts::in1099() || scene::gunfight())
    return true;
  std::string title, where;
  float d = 0.f;
  bool code3 = false;
  const int s = callouts::status(&title, &d, &where, &code3);
  return s == 3 || (s == 2 && code3);
}

std::string whereIs(const Vehicle& v)
{
  const Vector3 me = game::pos(game::me()), at = game::pos(v), f = level(game::me());
  const float dx = at.x - me.x, dy = at.y - me.y, ahead = dx * f.x + dy * f.y, right = dx * f.y - dy * f.x;
  const char* const way = std::fabs(ahead) >= std::fabs(right) ? (ahead >= 0.f ? "ahead of you" : "behind you")
                          : right >= 0.f                        ? "on your right"
                                                                : "on your left";
  return core::distance(game::distTo(v)) + " " + way;
}

// Driving the way you came from: you'll have to turn round for it.
bool otherWay(const Vehicle& v)
{
  const Vector3 a = level(game::me()), b = level(v);
  return game::speed(v) > 3.f && a.x * b.x + a.y * b.y < -0.5f;
}

// Whoever is at its wheel, alive.
Ped driverIn(const Vehicle& v)
{
  const Ped d = game::driverOf(v);
  return game::exists(d) && !game::dead(d) ? d : Ped{};
}

// Stopped, chased or on its way with the tow truck: that has its own marker, and looks after the car itself.
bool takenOver(const Vehicle& car, const Ped& driver)
{
  return contacts::ownerOf(car).valid() || (tow::busy() && tow::target() == car) ||
         (driver.valid() && (contacts::known(driver) || pursuit::involves(driver)));
}

// The game clears a car away moments after it's out of sight. One that's marked stays, with its driver.
void hold(Mark& m)
{
  if (game::kept(m.car))
    return; // (somebody else's: theirs to keep and to let go)
  game::keep(m.car);
  m.keptCar = true;
  if (m.driver.valid() && !game::kept(m.driver))
  {
    game::keep(m.driver);
    m.keptDriver = true;
  }
  m.pace = game::speed(m.car);
  m.check = core::now() + 4.0;
}

// Why a mark went, for the log.
enum Why
{
  kThreeMore,
  kGone,
  kTime,
  kFar,
  kInIt,
  kRecovered,
  kShiftOver
};
const char* const kLogWhy[] = {"three others came after it", "the game took it away", "time's up", "too far away", "you're in it", "recovered",
                               "end of the shift"};

void unmark(size_t i, Why why)
{
  Mark& m = g_marks[i];
  game::blipRemove(m.blip);
  const bool theirs = takenOver(m.car, m.driver) || takenOver(m.car, driverIn(m.car));
  if (!theirs && m.keptDriver)
    game::release(m.driver);
  if (!theirs && m.keptCar)
    game::release(m.car);
  core::log("plate reader: %s not marked any more after %.0f s: %s", m.plate.c_str(), core::now() - m.since, theirs ? "it's being dealt with" : kLogWhy[why]);
  g_marks.erase(g_marks.begin() + long(i));
}

void mark(const Read& r)
{
  if (g_marks.size() >= 3)
    unmark(0, kThreeMore);
  Mark m;
  m.car = r.car;
  m.driver = driverIn(r.car);
  m.plate = r.plate;
  m.tag = r.status;
  m.look = r.look;
  m.since = core::now();
  m.until = m.since + platerules::kMarkFor;
  // (The kind that shows from far off, in the colour of the one for someone you're after.)
  m.blip = game::blipAdd(game::pos(r.car), "blip_style_objective_minor", "blip_car");
  game::blipColour(m.blip, {"color_red"});
  hold(m);
  g_marks.push_back(m);
}

// You're told, and the car is marked.
void announce(Read& r)
{
  r.waiting = false;
  mark(r);
  if (core::now() - g_spokenAt < kSpeakAgain)
    return;
  g_spokenAt = core::now();
  if (wraith::on())
    wraith::soundHit();
  else
    radio::sfx(radio::Sfx::Plate);
  const bool stolen = r.hit == Hit::Stolen;
  // What to look for and where, first: it may be gone in a moment.
  std::vector<std::string> lines;
  lines.push_back(r.look.empty() ? core::fmt("Plate %s.", r.plate.c_str()) : core::fmt("%s, plate %s.", r.look.c_str(), r.plate.c_str()));
  lines.push_back(otherWay(r.car) ? core::fmt("%s, driving the other way.", whereIs(r.car).c_str()) : whereIs(r.car) + ".");
  lines.push_back(r.about);
  lines.push_back(r.parked ? (stolen ? "Nobody is in it. Get out and call a tow truck to recover it." : "Nobody is in it.")
                  : stolen ? "Pull it over, and expect trouble: this is a Code 5 stop."
                           : "Pull it over and check who is driving.");
  hud::report(stolen ? "Plate reader: Stolen car" : "Plate reader: Wanted owner", lines, 10.0, 0xFF5A4AFF);
  // Dispatch confirms it, as they have to before you may act on a reader.
  const std::string plate = r.plate, look = r.look;
  const Vehicle car = r.car;
  radio::later(3.0, [plate, look, car, stolen] {
    if (!duty::on() || !game::exists(car) || busy())
      return;
    const std::string what = radio::phonetic(plate), wrong = stolen ? "reported stolen. Use caution" : "the registered owner is wanted";
    radio::say(look.empty() ? core::fmt("%s, your plate reader hit is confirmed. %s, %s.", radio::callsignSpoken().c_str(), what.c_str(), wrong.c_str())
                            : core::fmt("%s, your plate reader hit is confirmed. %s, plate %s, %s.", radio::callsignSpoken().c_str(), look.c_str(),
                                        what.c_str(), wrong.c_str()));
  });
}

void alert(Read& r, const persona::VehicleRecord& rec)
{
  r.told = true;
  ++g_hits;
  records::addVehicleRecord(rec, r.car, r.plate);
  const bool quiet = busy(), soon = core::now() - g_spokenAt < kSpeakAgain;
  core::log("plate reader: HIT %s: %s, %s. %s (%s%s)%s", r.plate.c_str(), r.look.empty() ? "?" : r.look.c_str(), whereIs(r.car).c_str(), r.about.c_str(),
            game::ref(r.car).c_str(), r.parked ? ", parked" : "",
            quiet ? ", noted without a word: you're busy" : soon ? ", marked without a word: right after another" : "");
  if (quiet)
    r.waiting = true; // (marked once you're free, if it's still about)
  else
    announce(r);
}

void read(const Vehicle& v, int side, double now)
{
  const Ped driver = game::driverOf(v);
  const bool driven = driverIn(v).valid();
  const persona::VehicleRecord rec = persona::vehicle(v, driver);
  persona::vehicleRead(v, driver);
  Read fresh;
  Read* r = find(v);
  if (!r)
  {
    fresh.car = v;
    fresh.plate = plates::of(v);
    g_reads.push_back(fresh);
    if (g_reads.size() > kKept)
      g_reads.pop_front();
    r = &g_reads.back();
    ++g_count;
  }
  r->at = now;
  r->parked = !driven;
  r->hit = rec.stolen                                                          ? Hit::Stolen
           : !rec.ownerWanted.empty()                                          ? Hit::Wanted
           : rec.registration != "Valid" || rec.insurance != "Insured"         ? Hit::Minor
                                                                               : Hit::Clear;
  r->status = r->hit == Hit::Stolen          ? "STOLEN"
              : r->hit == Hit::Wanted        ? "WANTED OWNER"
              : rec.registration == "Expired" ? "EXPIRED"
              : rec.registration != "Valid"  ? "UNREGISTERED"
              : r->hit == Hit::Minor         ? "NO INSURANCE"
                                             : "CLEAR";
  r->about = r->hit == Hit::Stolen   ? "Reported stolen. Registered to " + rec.owner + "."
             : r->hit == Hit::Wanted ? "Registered to " + rec.owner + ", wanted: " + rec.ownerWanted + "."
                                     : "Registered to " + rec.owner + ". Registration: " + rec.registration + ". " + rec.insurance + ".";
  if (r->hit != Hit::Clear && r->look.empty())
    r->look = carlook::describe(v);
  if (platerules::takes(g_shown[side].w, r->hit, now))
  {
    g_shown[side].car = v;
    g_shown[side].w.hit = r->hit;
    g_shown[side].w.at = now;
    g_shown[side].plate = r->plate;
    g_shown[side].status = r->status;
    g_shown[side].card = plates::card(v, rec.registration == "Valid");
    g_shown[side].card.design = plates::designOf(v, true);
    cards::ready(g_shown[side].card);
  }
  // Somebody you've stopped or are after already: you know about their car.
  const bool known = contacts::ownerOf(v).valid() || (driven && (contacts::known(driver) || pursuit::involves(driver)));
  if (platerules::serious(r->hit) && !r->told && !known)
    alert(*r, rec);
}

// A car that's out of view: the way to it, at the edge of the screen.
void pointTo(const Vehicle& v, const ui::Plate& pl)
{
  const Vector3 cam = game::camPos(), f = game::camForward(), at = game::pos(v);
  const float dx = at.x - cam.x, dy = at.y - cam.y;
  ui::edgeMarker(-std::atan2(f.x * dy - f.y * dx, f.x * dx + f.y * dy), pl); // (clockwise from ahead)
}

bool inSight(const Vehicle& v, double now)
{
  for (size_t i = 0; i < g_hidden.size();)
  {
    if (now >= g_hidden[i].second)
      g_hidden.erase(g_hidden.begin() + long(i));
    else if (g_hidden[i].first == v)
      return false;
    else
      ++i;
  }
  if (g_noSight) // (the ones still waiting for their plate are in the list above all the same)
    return true;
  ++g_looks;
  if (game::clearLos(game::me(), v))
  {
    ++g_clear;
    return true;
  }
  if (g_looks >= 60 && g_clear == 0)
  {
    g_noSight = true;
    core::log("plate reader: the game sees none of the cars in front of the cameras (%d looks): not asked any more", g_looks);
    return true;
  }
  g_hidden.push_back({v, now + 0.4});
  return false;
}
} // namespace

bool on()
{
  return g_on;
}

// On with a radar that comes on by itself: nobody asked, so nothing is said about what's still locked.
void startQuietly()
{
  if (!g_loaded)
    load();
  g_on = enabled && career::unlocked(careerrules::Kit::PlateReader);
  if (g_on)
    g_shown[0] = g_shown[1] = Shown{};
}

void start()
{
  startQuietly();
  if (enabled && !g_on && !g_toldLocked)
  {
    g_toldLocked = true; // (once a shift)
    core::notify("Plate reader: %s", career::unlockText(careerrules::Kit::PlateReader).c_str());
  }
}

void stop()
{
  g_on = false;
}

void saveSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  ini.seti("plate_reader", enabled ? 1 : 0);
  ini.seti("plate_reader_tags", tags ? 1 : 0);
  ini.save(core::iniPath());
  if (!enabled)
    stop();
  else if (radar::on())
    start();
}

void scan(const Vehicle& mine, const std::vector<Vehicle>& around, double now)
{
  if (!g_on)
  {
    // You've just been given one, with the radar already on.
    if (!enabled || !career::unlocked(careerrules::Kit::PlateReader))
      return;
    start();
  }
  const Vector3 at = game::pos(mine), ahead = level(mine);
  int reads = 0;
  for (const Vehicle& v : around)
  {
    if (reads >= 2)
      break; // the rest a tenth of a second later
    if (v == mine)
      continue;
    const Read* had = find(v);
    if ((had && now - had->at < kReadAgain) || std::find(g_skip.begin(), g_skip.end(), v) != g_skip.end())
      continue;
    const Vector3 there = game::pos(v);
    if (game::dist2d(at, there) > platerules::kFrontRange + 4.f)
      continue;
    const Vector3 plate = game::offset(v, 0.f, -2.2f, 0.2f);
    const int side = platerules::camera(flat(at), flat(ahead), flat(plate), flat(level(v)));
    if (side < 0)
      continue;
    if (!hasPlate(v))
    {
      g_skip.push_back(v);
      if (g_skip.size() > 80)
        g_skip.pop_front();
      continue;
    }
    if (!inSight(v, now))
      continue;
    if (plates::waiting(v)) // (the game hasn't made its plate yet)
    {
      g_hidden.push_back({v, now + 0.4});
      continue;
    }
    if (plates::of(v).empty()) // nothing on it to read
    {
      g_skip.push_back(v);
      if (g_skip.size() > 80)
        g_skip.pop_front();
      continue;
    }
    read(v, side, now);
    ++reads;
  }
}

// The Wraith ARS 2X's two windows. A hit locks its camera and the plate flashes; the word under it says what's wrong with
// the car, in turns with LOCKED.
bool windows(wraithart::Reader* out)
{
  if (!g_on || hud::cardShowing())
    return false;
  const double now = core::now();
  for (int side = 0; side < 2; ++side)
  {
    const Shown& s = g_shown[side];
    wraithart::Camera& c = out->camera[side];
    c.plate = s.plate;
    c.word = "LOCKED";
    if (s.plate.empty())
      continue;
    c.month = s.card.month;
    c.year = core::fmt("%02d", s.card.year % 100);
    c.expired = s.card.expired;
    c.art = cards::can(s.card);
    const double age = now - s.w.at;
    if (s.w.hit == Hit::Clear || age >= std::max(8.0, platerules::holds(s.w.hit)))
      continue;
    c.lit = true;
    const bool hit = platerules::serious(s.w.hit);
    if (!hit || std::fmod(age, 2.0) >= 1.0)
      c.word = s.status;
    if (hit && age < 3.0) // out and in again, every 0.6 s
      c.shown = int(std::fabs(1.0 - 2.0 * std::fmod(age, 0.6) / 0.6) * 5.0 + 0.5) * 2;
  }
  return true;
}

namespace
{
// A plate as it is on the car: the picture of its design with its characters, and the year's sticker, red when it has run
// out. (cards::can has said yes.)
void design(const hud::PlateCard& c, float x, float y, float w, float h, float aspect, float alpha)
{
  if (alpha <= 0.f || !cards::plate(c, x, y, w, h, aspect, alpha))
    return;
  const uint32_t a = uint32_t(255.f * std::min(1.f, alpha));
  const float sw = w * 0.115f, sh = h * 0.19f, sx = x + w * 0.855f, sy = y + h * 0.055f, size = sh * 0.86f;
  drawRect(sx, sy, sw, sh, (c.expired ? 0xC8342B00u : c.year % 2 ? 0x2F6FD600u : 0x2FA05A00u) | a);
  drawTextFont(core::fmt("%02d", c.year % 100).c_str(), sx + sw * 0.5f, sy + sh * 0.5f - size * 0.62f, size, 0xFFFFFF00u | a, 1, 1);
}

const hud::PlateCard& sampleCard(int side)
{
  static const hud::PlateCard s_two[2] = {{"AH3 76Y", "", "MAY", 2027, false, "LeonidaFlamingo"}, {"K42 9TB", "", "MAY", 2028, false, "LeonidaOranges"}};
  return s_two[side];
}
bool g_sample = false; // the panel shows those two
} // namespace

wraithart::Reader sample()
{
  wraithart::Reader r = wraithart::sample();
  for (int side = 0; side < 2; ++side)
    r.camera[side].art = cards::can(sampleCard(side));
  g_sample = true;
  return r;
}

void designs(const wraithart::Reader& shown, const wraith::Place& panel)
{
  const bool two = g_sample;
  g_sample = false;
  if (panel.w <= 0.f)
    return;
  const float kx = panel.w / wraithart::kReaderW, ky = panel.h / wraithart::kReaderH;
  for (int side = 0; side < 2; ++side)
    if (shown.camera[side].art)
      design(two ? sampleCard(side) : g_shown[side].card, panel.x + wraithart::kPlateX[side] * kx, panel.y + wraithart::kPlateY * ky,
             wraithart::kPlateW * kx, wraithart::kPlateH * ky, wraith::aspect(), float(shown.camera[side].shown) / 10.f);
}

// Its panel, on top of the radar's: x and w the radar's, bottom where this one ends. sizing: you're choosing
// its size, so it shows when it's off too.
void draw(const Sized& z, float x, float bottom, float w, bool sizing)
{
  if ((!g_on && !sizing) || hud::cardShowing())
    return; // (a license or a plate you're holding takes this place)
  const double now = core::now();
  // (Taller where there are pictures of the plates: 12 by 6 inches, as they are.)
  const bool art = !cards::shown("LeonidaOranges").empty();
  const float headH = 0.026f, plateH = art ? 0.056f : 0.034f, winH = plateH + 0.032f;
  const float y = bottom - headH - winH;
  const bool blink = std::fmod(now, 0.5) < 0.25;
  const bool hit = (platerules::serious(g_shown[0].w.hit) && now - g_shown[0].w.at < 12.0) ||
                   (platerules::serious(g_shown[1].w.hit) && now - g_shown[1].w.at < 12.0);
  z.rect(x + 0.003f, y + 0.005f, w, headH + winH, 0x00000060);
  for (int i = 0; i < 6; ++i)
  {
    const float t = float(i) / 5.f;
    const uint32_t r = uint32_t(0x1A + (0x08 - 0x1A) * t), g = uint32_t(0x3A + (0x15 - 0x3A) * t), b = uint32_t(0x78 + (0x30 - 0x78) * t);
    z.rect(x, y + headH * float(i) / 6.f, w, headH / 6.f + 0.0005f, (r << 24) | (g << 16) | (b << 8) | 0xF0);
  }
  if (hit)
    z.rect(x, y, w, headH, blink ? 0xC8202AE0 : 0x5A0F15E0);
  z.text(lang::tr(hit ? "PLATE READER  \xC2\xB7  HIT" : "PLATE READER").c_str(), x + 0.010f, y + 0.0055f, 0.0155f, 0xFFFFFFFF, 0);
  z.text(lang::tr(core::fmt("%d READ", g_count) + (g_hits ? core::fmt("  \xC2\xB7  %d HIT%s", g_hits, g_hits == 1 ? "" : "S") : std::string())).c_str(),
           x + w - 0.010f, y + 0.0075f, 0.0118f, g_hits ? 0xFFC43DFF : 0xC9D6EAFF, 2);
  const float wy = y + headH, cw = w * 0.5f;
  z.rect(x, wy, w, winH, 0x070B16F0);
  for (int side = 0; side < 2; ++side)
  {
    const Shown& s = g_shown[side];
    const float left = x + cw * float(side) + 0.009f, pw = cw - 0.018f, py = wy + 0.007f, ph = plateH;
    const bool any = !s.plate.empty(), bad = any && platerules::serious(s.w.hit);
    const bool fresh = any && now - s.w.at < std::max(8.0, platerules::holds(s.w.hit));
    if (bad && fresh)
      z.rect(x + cw * float(side) + 0.003f, wy + 0.003f, cw - 0.006f, winH - 0.006f, blink ? 0x8A1018E0 : 0x2A0508E0);
    if (any && cards::can(s.card))
    {
      const float wide = std::min(pw, ph * 2.f * wraith::aspect());
      design(s.card, z.X(left + (pw - wide) * 0.5f), z.Y(py), wide * z.k, ph * z.k, wraith::aspect(), fresh ? 1.f : 0.6f);
    }
    else if (any)
    {
      // No picture for it: white, green letters, the orange sun between the halves.
      z.rect(left, py, pw, ph, fresh ? 0xF7F8F4FF : 0x8C9296FF);
      z.rect(left, py, pw, 0.0035f, fresh ? 0x0B6B45FF : 0x355A4AFF);
      const size_t space = s.plate.find(' ');
      const std::string a = s.plate.substr(0, space), b = space == std::string::npos ? std::string() : s.plate.substr(space + 1);
      const float mid = left + pw * 0.5f;
      const uint32_t ink = fresh ? 0x0B4F33FF : 0x24352EFF;
      if (b.empty()) // (a plate of its owner's own words, without the gap)
        z.font(a.c_str(), mid, py + 0.0045f, 0.0265f, ink, 1, 1);
      else
      {
        z.font(a.c_str(), mid - 0.0065f, py + 0.0045f, 0.0265f, ink, 2, 1);
        z.font(b.c_str(), mid + 0.0065f, py + 0.0045f, 0.0265f, ink, 0, 1);
        z.rect(mid - 0.0026f, py + 0.0155f, 0.0052f, 0.0092f, fresh ? 0xF08A24FF : 0x8A6238FF);
      }
    }
    else
      z.rect(left, py, pw, ph, 0x000000C0);
    const float ty = py + ph + 0.0055f;
    z.text(lang::tr(side == 0 ? "FRONT" : "REAR").c_str(), left, ty, 0.0118f, 0x9FB0C8FF, 0);
    const uint32_t c = !any || !fresh        ? 0x6F7F95FFu
                       : bad                 ? (blink ? 0xFFFFFFFFu : ui::kRed)
                       : s.w.hit == Hit::Minor ? ui::kAmber
                                             : ui::kGreen;
    z.text(lang::tr(any ? s.status : "NO PLATE").c_str(), left + pw, ty, 0.0118f, c, 2);
  }
}

void tick(double now)
{
  if (!g_loaded) // before the radar is ever on: the menu shows these settings, and saves them both when you change one
    load();
  if (!duty::on())
    return;
  // A stolen car on its way with the tow truck: it goes back to its owner.
  static double s_nextTow = 0;
  if (now >= s_nextTow)
  {
    s_nextTow = now + 1.0;
    const Vehicle towed = tow::busy() ? tow::target() : Vehicle{};
    if (towed.valid() && game::exists(towed) && game::attached(towed))
      if (Read* r = find(towed); r && r->hit == Hit::Stolen && !r->recovered)
      {
        r->recovered = true;
        core::notify("Stolen car recovered: %s goes back to its owner.", r->plate.c_str());
        career::recovered();
        for (size_t i = g_marks.size(); i-- > 0;)
          if (g_marks[i].car == towed)
            unmark(i, kRecovered);
      }
  }
  static double s_nextBlip = 0;
  const bool look = now >= s_nextBlip; // (four times a second)
  if (look)
  {
    s_nextBlip = now + 0.25;
    g_busy = busy();
    // Hits from while you were busy: marked now, if they're still about.
    for (Read& r : g_reads)
    {
      if (!r.waiting || (g_busy && now - r.at < platerules::kWaits))
        continue;
      if (g_busy || !game::exists(r.car) || !platerules::stillAbout(now - r.at, game::distTo(r.car)) || takenOver(r.car, driverIn(r.car)))
        r.waiting = false;
      else
      {
        core::log("plate reader: %s from %.0f s ago is still about: marked now", r.plate.c_str(), now - r.at);
        announce(r);
      }
    }
  }
  const bool hidden = mdt::up() || ui::isOpen() || input::screenTaken();
  for (size_t i = g_marks.size(); i-- > 0;)
  {
    Mark& m = g_marks[i];
    const bool there = game::exists(m.car);
    const float far_ = there ? game::distTo(m.car) : 0.f;
    if (there)
      m.until = platerules::markUntil(m.until, m.since, now, far_);
    const bool late = now > m.until, off = far_ > platerules::kMarkRange, inIt = game::myVehicle() == m.car;
    if (!there || late || off || inIt || takenOver(m.car, driverIn(m.car)))
    {
      unmark(i, !there ? kGone : late ? kTime : off ? kFar : kInIt);
      continue;
    }
    if (look && m.blip)
      game::blipMove(m.blip, game::pos(m.car));
    if (m.check > 0 && now >= m.check)
    {
      m.check = 0;
      const float v = game::speed(m.car);
      const bool stalled = m.pace > 5.f && v < 0.5f && m.driver.valid() && driverIn(m.car) == m.driver;
      core::log("plate reader: %s kept on the road: %.0f m/s then, %.0f now%s", m.plate.c_str(), m.pace, v, stalled ? ": told to drive on" : "");
      if (stalled)
        game::resumeDriving(m.driver, m.car);
    }
    m.shown = far_ <= platerules::kShowRange;
    if (hidden || !m.shown) // (further off, only the map has it)
      continue;
    ui::Plate pl;
    pl.distance = far_;
    pl.accent = ui::kRed;
    pl.focus = true;
    float x = 0, y = 0;
    if (game::screenPos(game::offset(m.car, 0.f, 0.f, 1.6f), &x, &y))
    {
      pl.name = m.look.empty() ? m.plate : m.look;
      pl.tag = m.tag;
      pl.sub = m.look.empty() ? core::distance(far_) : m.plate + "  \xC2\xB7  " + core::distance(far_);
      ui::nameplate(x, y, pl);
    }
    else if (!g_busy)
    {
      pl.name = m.look.empty() ? m.tag : m.tag + "  \xC2\xB7  " + m.look;
      pointTo(m.car, pl);
    }
  }
  // The car behind each window's plate, for a moment, while the radar marks none: its marker has the plate of its car in it,
  // and there's one kind of marker at a time.
  for (int side = 0; side < 2 && tags && g_on && !g_busy && !hidden; ++side)
  {
    const Shown& s = g_shown[side];
    float x = 0, y = 0;
    if (s.plate.empty() || !platerules::tagged(s.w, now) || (side == 1 && s.car == g_shown[0].car && platerules::tagged(g_shown[0].w, now)) || marked(s.car) || radar::marking(s.car) || !game::exists(s.car) ||
        !game::screenPos(game::offset(s.car, 0.f, 0.f, 1.6f), &x, &y))
      continue;
    ui::Plate pl;
    pl.name = s.plate;
    pl.tag = s.status;
    pl.distance = game::distTo(s.car);
    pl.accent = s.w.hit == Hit::Clear ? ui::kGreen : s.w.hit == Hit::Minor ? ui::kAmber : ui::kRed;
    ui::nameplate(x, y, pl);
  }
}

std::string plateOf(const Vehicle& v)
{
  const Read* r = tags && g_on ? find(v) : nullptr;
  return r ? r->plate + "  \xC2\xB7  " + r->status : std::string();
}

bool marked(const Vehicle& v)
{
  for (const Mark& m : g_marks)
    if (m.car == v && m.shown)
      return true;
  return false;
}

bool known(const Vehicle& v, std::string* value, std::string* about, bool* flagged)
{
  const Read* r = find(v);
  if (!r)
    return false;
  if (value)
    *value = r->status;
  if (about)
    *about = r->about;
  if (flagged)
    *flagged = r->hit != Hit::Clear;
  return true;
}

int rows(ui::Items& items, const std::function<bool(const std::string&)>& wanted)
{
  if (g_reads.empty())
    return 0;
  int n = 0;
  const int count = g_count, hits = g_hits;
  for (auto it = g_reads.rbegin(); it != g_reads.rend() && n < 10; ++it)
  {
    if (it->hit == Hit::Clear || !wanted(it->plate))
      continue;
    if (!n++)
    {
      items.push_back(ui::section("Plate reader"));
      items.push_back(ui::info("Plates read this shift", [count, hits] { return core::fmt("%d, %d hit%s", count, hits, hits == 1 ? "" : "s"); },
                               "The cars it found something wrong with are below, the latest first."));
    }
    const Vehicle v = it->car;
    const std::string status = it->status;
    const double at = it->at;
    ui::Item row = ui::action(it->plate, (it->look.empty() ? it->about : it->look + ". " + it->about) + (game::exists(v) ? " Select it to run the plate yourself." : " It has gone."), [v] {
      if (game::exists(v))
        contacts::runPlateOnScreen(v);
      else
        core::notify("That car has gone.");
    });
    row.value = [status, at] {
      const int s = int(core::now() - at);
      return status + "  " + (s < 60 ? core::fmt("%ds ago", s) : core::fmt("%dm ago", s / 60));
    };
    row.color = platerules::serious(it->hit) ? ui::kRed : ui::kAmber;
    items.push_back(row);
  }
  return n;
}

void clear()
{
  while (!g_marks.empty())
    unmark(g_marks.size() - 1, kShiftOver);
  g_reads.clear();
  g_skip.clear();
  g_hidden.clear();
  g_shown[0] = g_shown[1] = Shown{};
  g_count = g_hits = 0;
  g_on = g_toldLocked = g_busy = false;
  g_spokenAt = -1000;
}

void reload()
{
  g_loaded = false;
  if (radar::on())
    start();
}
} // namespace platereader
