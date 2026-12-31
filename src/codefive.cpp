// Code 5 stops (codefive.h, codefiverules.h).
//
// When what comes back over the radio makes a traffic stop dangerous (a stolen car, a wanted owner or driver, somebody who
// ran from you and gave up in the car), it's a Code 5 stop. Your units come with lights and siren, get out fast, and stand
// in one line behind the police cars with their guns on the car. One of them gives the orders out loud: engine off, the
// driver out with their hands up, backwards to the officers, where another one cuffs them. Then the passengers the same way,
// one at a time, and at the end one officer walks up and looks into the car. An officer's order goes through what everybody
// may do instead of what they're told (runrules.h): stall, drive off, run, or worse.
//
// You stay in charge. In front of their guns you're asked to step back, and nothing goes on until you have. Whoever you
// order out yourself is yours: they only cover you. You can call it off, or call one yourself.
//
// The guns: the game's missions have people hold somebody at gunpoint with TASK_SHOOT_WITH_WEAPON, told only to aim (its
// first setting: 0 aim, 1 shoot; every call of theirs with 1 brings a firing pattern along and none with 0 does). Should an
// officer fire all the same while nobody is a danger, they're never told to aim again: gun in hand, and looking at the car.
//
// lpdfr.ini: code_five_stops = 1 (0: backup covers a stop as it always did, whatever comes back).
#include "codefive.h"

#include "arrestscene.h"
#include "codefiverules.h"
#include "fleet.h"
#include "handsup.h"
#include "police.h"
#include "radio.h"
#include "runrules.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace codefive
{
namespace
{
using namespace codefiverules;

constexpr uint64_t kAim = 0xD675188DF7556A17ull;        // TASK_SHOOT_WITH_WEAPON(ped, &what)
constexpr uint64_t kWalkAiming = 0x152651B84D5E9BBBull; // TASK_GO_TO_COORD_WHILE_AIMING_AT_ENTITY
constexpr uint64_t kIsAiming = 0xFD2A24DE2B008690ull;   // is this person aiming a weapon
constexpr uint64_t kIsShooting = 0x32F80E5ECB9E97D7ull; // IS_PED_SHOOTING
constexpr uint64_t kBestWeapon = 0x7477751D7B7C1671ull; // GET_BEST_PED_WEAPON
constexpr uint32_t kUnarmed = 0xA2719263u, kBurst = 0xD6FF6D61u;
constexpr int kMapAndThings = 1 | 16;

struct Man
{
  Ped who;
  Vehicle own;
  bool orders = false;
  double seen = 0;
  Vector3 at{}; // their place in the line
  bool hasPlace = false, there = false;
  double toldAt = -1e9, betterAt = 0, thereAt = 0;
  float best = 1e9f;
  // The gun
  double drawAt = 0;
  int draws = 0;
  bool aiming = false, held = false; // held: down, because you're in front of it
  Entity target;
  double aimAt = 0, lookAt = 0;
  int missed = 0;
};
std::vector<Man> g_men;

enum class Step
{
  Coming, // nobody there yet
  Places, // running to their places
  Clear,  // waits for you to step back
  Engine,
  Order,  // told to get out
  Again,  // wouldn't: told again
  Out,    // getting out
  Back,   // hands up, walking back
  Here,   // there
  Name,   // their name is being run
  Cuffs,  // an officer cuffs them
  Follow, // you're dealing with them yourself
  Look    // one officer looks into the car
};
const char* const kLogStep[] = {"coming", "places", "clear", "engine", "order", "again", "out", "back", "here", "name", "cuffs", "follow", "look"};

bool g_loaded = false, g_enabled = true;
bool g_noAim = false; // it made somebody shoot: never again
bool g_on = false;
Ped g_driver;
Vehicle g_car;
Why g_why = Why::None;
Step g_step = Step::Coming;
double g_since = 0, g_stepAt = 0, g_wait = 0, g_nextLook = 0, g_firstThere = 0;
Ped g_subject, g_caller, g_looker;
std::vector<Ped> g_done;
bool g_engineTold = false, g_engineAsked = false, g_warned = false, g_backSaid = false, g_wont = false;
int g_orders = 0, g_cuffed = 0, g_cuffTries = 0, g_nameStep = 0, g_lookStep = 0;
std::string g_lastLine;

void load()
{
  if (g_loaded)
    return;
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  g_enabled = ini.geti("code_five_stops", 1) != 0;
}

bool yes(uint64_t r)
{
  return (r & 0xFF) != 0;
}

bool fit(const Ped& p)
{
  return game::exists(p) && !game::dead(p);
}

bool isDone(const Ped& p)
{
  return std::any_of(g_done.begin(), g_done.end(), [&](const Ped& d) { return d == p; });
}

Man* find(const Ped& p)
{
  for (Man& m : g_men)
    if (m.who == p)
      return &m;
  return nullptr;
}

const char* pick(std::initializer_list<const char*> lines)
{
  std::vector<const char*> left;
  for (const char* l : lines)
    if (g_lastLine != l)
      left.push_back(l);
  const char* const l = left[size_t(core::randInt(0, int(left.size()) - 1))];
  g_lastLine = l;
  return l;
}

// The officer who gives the orders says this; nothing goes on until it's out.
void say(const std::string& line, double now)
{
  if (fit(g_caller))
    radio::pedSay(g_caller, line, true);
  g_wait = now + spoken(line.size());
}

void go(Step s, double now)
{
  if (s != g_step)
    core::log("code 5: %s (after %.1f s of %s)", kLogStep[int(s)], now - g_stepAt, kLogStep[int(g_step)]);
  g_step = s;
  g_stepAt = now;
}

// ---- Who sits in it ----
Ped inside(bool notDone)
{
  if (!game::exists(g_car))
    return Ped{};
  if (const Ped d = game::driverOf(g_car); fit(d) && !(notDone && isDone(d)))
    return d;
  const int seats = std::max(0, std::min(3, game::passengerSeats(g_car)));
  for (int i = 0; i < seats; ++i)
    if (const Ped r = VEHICLE::GET_PED_IN_VEHICLE_SEAT(g_car, i); fit(r) && !(r == game::me()) && !game::isCop(r) && !(notDone && isDone(r)))
      return r;
  return Ped{};
}

int seatOf(const Ped& p)
{
  for (int i = -1; i < 3; ++i)
    if ((i < 0 ? game::driverOf(g_car) : VEHICLE::GET_PED_IN_VEHICLE_SEAT(g_car, i)) == p)
      return i;
  return -2;
}

// ---- The guns ----
void rest(Man& m)
{
  if (m.aiming && fit(m.who))
    game::clearTasks(m.who, false);
  m.aiming = false;
  m.target = Entity{};
  m.aimAt = 0;
}

void putAway(Man& m)
{
  if (!fit(m.who) || game::inVehicle(m.who))
    return;
  game::clearTasks(m.who, false);
  WEAPON::SET_CURRENT_PED_WEAPON(m.who, kUnarmed, TRUE, 0, FALSE, FALSE, 0);
  m.aiming = false;
}

void draw(Man& m, double now)
{
  if (now < m.drawAt || m.draws >= 3 || game::armed(m.who))
    return;
  m.drawAt = now + 0.8;
  if (m.draws++ == 0)
    return game::armBasic(m.who);
  if (game::has(kBestWeapon))
    if (const uint32_t w = uint32_t(vh::invoke<uint64_t>(kBestWeapon, m.who, FALSE, FALSE)); w && w != kUnarmed)
      WEAPON::SET_CURRENT_PED_WEAPON(m.who, w, TRUE, 0, FALSE, FALSE, 0);
  if (m.draws == 3)
    core::log("code 5: officer %s has %s", game::ref(m.who).c_str(), game::armed(m.who) ? "their gun out" : "no gun to draw");
}

// Gun up, on AT, until told otherwise.
void aim(Man& m, const Entity& at, double now)
{
  const bool same = m.aiming && m.target == at;
  if (same && now < m.lookAt)
    return;
  if (same)
  {
    m.lookAt = now + 1.0;
    if (now - m.aimAt < 1.5 || !game::has(kIsAiming))
      return;
    if (yes(vh::invoke<uint64_t>(kIsAiming, m.who)))
    {
      if (m.missed >= 0)
        core::log("code 5: officer %s has their gun up after %.1f s, %.0f m from the car", game::ref(m.who).c_str(), now - m.aimAt,
                  game::dist(game::pos(m.who), game::pos(g_car)));
      m.missed = -1; // (seen once: that's how it's told in the log)
      return;
    }
    if (++m.missed > 3)
    {
      if (m.missed == 4)
        core::log("code 5: officer %s doesn't raise their gun (armed %d): stands there with it", game::ref(m.who).c_str(),
                  game::armed(m.who) ? 1 : 0);
      m.missed = 5;
      return;
    }
  }
  m.target = at;
  m.aiming = true;
  m.aimAt = now;
  m.lookAt = now + 1.0;
  if (g_noAim || m.missed > 3 || !game::has(kAim) || !game::armed(m.who))
    return game::turnToFace(m.who, at);
  // As the game's missions fill it in (its own defaults everywhere else).
  alignas(16) uint8_t what[0x70] = {};
  auto put = [&what](size_t where, auto v) { std::memcpy(what + where, &v, sizeof v); };
  put(0x00, int32_t(0)); // only aim
  put(0x04, at);
  put(0x40, int32_t(-1)); // no end
  put(0x50, 1.f);
  put(0x5C, int32_t(1));
  vh::invoke<void>(kAim, m.who, reinterpret_cast<Any>(what));
}

// Somebody told to aim who shoots while there's nobody to shoot at: that task is never given again.
void watchGuns(double now)
{
  if (g_noAim || !game::has(kIsShooting))
    return;
  for (const Man& m : g_men)
  {
    if (!m.aiming || !fit(m.who) || now - m.aimAt > 60.0 || !yes(vh::invoke<uint64_t>(kIsShooting, m.who)))
      continue;
    if (!callouts::hostiles().empty() || !pursuit::fighters().empty() || !scene::attackers().empty())
      return;
    g_noAim = true;
    core::log("code 5: officer %s FIRED though only told to aim: nobody is told to aim any more", game::ref(m.who).c_str());
    for (Man& o : g_men)
      rest(o);
    return;
  }
}

// ---- Their places ----
void toLocal(const Entity& of, Vector3 p, float* right, float* ahead)
{
  const Vector3 o = game::pos(of);
  const float h = game::heading(of) * 0.0174532925f, dx = p.x - o.x, dy = p.y - o.y;
  *right = dx * std::cos(h) + dy * std::sin(h);
  *ahead = dy * std::cos(h) - dx * std::sin(h);
}

bool isCover(const Vehicle& c)
{
  if (!game::exists(c) || c == g_car || game::dead(c) || game::speed(c) > 1.f)
    return false;
  float right, ahead;
  toLocal(g_car, game::pos(c), &right, &ahead);
  float turn = std::fmod(game::heading(c) - game::heading(g_car) + 540.f, 360.f) - 180.f;
  return cover(right, ahead, turn);
}

// The police car nearest behind theirs.
Vehicle coverCar()
{
  Vehicle best;
  float bestD = 1e9f;
  auto look = [&](const Vehicle& c) {
    if (isCover(c))
      if (const float d = game::dist(game::pos(c), game::pos(g_car)); d < bestD)
        bestD = d, best = c;
  };
  look(contacts::lastVehicle());
  for (const Man& m : g_men)
    look(m.own);
  return best;
}

bool standable(Vector3* spot, const Entity& ref, const Man& who)
{
  const Vector3 r = game::pos(ref);
  float z = 0.f, base = 0.f;
  if (fleet::groundBelow(game::vec(spot->x, spot->y, r.z + 1.5f), &z) && fleet::groundBelow(game::vec(r.x, r.y, r.z + 0.3f), &base))
  {
    if (std::fabs(z - base) > 0.9f)
      return false; // (a drop, a wall's top, water)
    spot->z = z + 0.05f;
  }
  if (game::solidBetween(game::vec(r.x, r.y, r.z + 0.7f), game::vec(spot->x, spot->y, spot->z + 1.0f), kMapAndThings, ref))
    return false;
  const Vector3 c = game::pos(g_car);
  if (game::solidBetween(game::vec(spot->x, spot->y, spot->z + 1.5f), game::vec(c.x, c.y, c.z + 0.6f), kMapAndThings, g_car))
    return false; // (no clear line to the car)
  if (!game::inVehicle(game::me()) && game::dist2d(*spot, game::pos(game::me())) < 0.9f)
    return false;
  return std::none_of(g_men.begin(), g_men.end(),
                      [&](const Man& m) { return !(m.who == who.who) && m.hasPlace && game::dist2d(m.at, *spot) < 1.1f; });
}

void place(Man& m, double now)
{
  const Vehicle car = coverCar();
  const Entity ref = game::exists(car) ? car : g_car;
  const float half = game::halfLength(g_car, 2.4f);
  int took = -1;
  Vector3 spot{};
  for (int i = 0; i < kSpots && took < 0; ++i)
  {
    const Spot s = game::exists(car) ? beside(i) : behind(i, half);
    spot = game::offset(ref, s.right, s.ahead, 0.f);
    if (standable(&spot, ref, m))
      took = i;
  }
  // Nowhere good: where they stand, if that isn't right beside the car.
  if (took < 0)
    spot = game::dist(game::pos(m.who), game::pos(g_car)) > 6.f ? game::pos(m.who) : game::offset(g_car, 1.8f, -(half + 6.f), 0.f);
  m.at = spot;
  m.hasPlace = true;
  m.there = false;
  m.best = 1e9f;
  m.betterAt = now;
  m.toldAt = -1e9;
  core::log("code 5: officer %s takes %s %d, %.0f m from the car, %.0f m to go", game::ref(m.who).c_str(),
            took < 0 ? "where they are:" : game::exists(car) ? "cover at a police car, place" : "a place behind the car,", took + 1,
            game::dist2d(spot, game::pos(g_car)), game::dist2d(spot, game::pos(m.who)));
}

// What their gun is on. None: nothing to aim at just now.
Entity targetNow()
{
  const bool cuffing = g_step == Step::Cuffs || (g_step == Step::Follow && (arrestscene::busy(g_subject) || contacts::inCustody(g_subject)));
  if (!cuffing && g_step != Step::Look && fit(g_subject) && !contacts::inCustody(g_subject))
    return g_subject;
  if (const Ped p = inside(false); p.valid())
    return p;
  return g_step == Step::Look ? Entity(g_car) : Entity{};
}

bool youreInFront(const Man& m, const Entity& target)
{
  const Ped self = game::me();
  if (game::inVehicle(self))
    return false;
  const Vector3 y = game::pos(self), a = game::pos(m.who), b = game::pos(target);
  const float room = m.held ? 1.1f : 0.8f;
  return offLine(y.x, y.y, a.x, a.y, b.x, b.y) < room || (g_step == Step::Follow && game::dist2d(y, b) < (m.held ? 2.4f : 1.8f));
}

void lookStep(Man& m, double now);

void manStep(Man& m, double now)
{
  draw(m, now);
  if (m.who == g_looker)
    return lookStep(m, now);
  if (!m.hasPlace)
    place(m, now);
  const Vector3 here = game::pos(m.who);
  const float d = game::dist2d(here, m.at);
  if (!m.there)
  {
    if (d < m.best - 0.4f)
      m.best = d, m.betterAt = now;
    const bool stuck = now - m.betterAt > 4.0;
    if (d < 0.8f || stuck)
    {
      m.there = true;
      m.thereAt = now;
      if (stuck)
        core::log("code 5: officer %s stays %.1f m short of their place", game::ref(m.who).c_str(), d);
    }
    else
    {
      if (now - m.toldAt > 2.0)
      {
        game::moveTo(m.who, m.at, d > 5.f ? 3.f : 2.f);
        m.toldAt = now;
      }
      return;
    }
  }
  const Entity target = targetNow();
  if (!target.valid())
  {
    if (m.aiming)
    {
      rest(m);
      game::turnToFace(m.who, g_car);
    }
    return;
  }
  const bool front = youreInFront(m, target);
  if (front && !m.held)
  {
    rest(m);
    game::standStill(m.who, -1);
  }
  m.held = front;
  if (!front)
    aim(m, target, now);
}

// ---- The car, once everybody is out ----
void lookStep(Man& m, double now)
{
  // Along the side away from the traffic: the back seat, then the front, and the driver's footwell from there.
  constexpr float kAt[2][2] = {{1.75f, -1.1f}, {1.75f, 0.5f}};
  if (g_lookStep >= 2)
    return;
  Vector3 to = game::offset(g_car, kAt[g_lookStep][0], kAt[g_lookStep][1], 0.f);
  const float d = game::dist2d(game::pos(m.who), to);
  if (d < 0.9f || now - m.betterAt > (g_lookStep == 0 ? 14.0 : 5.0))
  {
    if (m.thereAt == 0)
    {
      m.thereAt = now;
      rest(m);
      game::turnToFace(m.who, g_car);
    }
    else if (now - m.thereAt > 1.4)
    {
      ++g_lookStep;
      m.thereAt = 0;
      m.betterAt = now;
      m.toldAt = -1e9;
    }
    return;
  }
  if (now - m.toldAt < 2.5)
    return;
  m.toldAt = now;
  if (fleet::groundBelow(game::vec(to.x, to.y, to.z + 1.f), &to.z))
    to.z += 0.05f;
  if (g_noAim || !game::has(kWalkAiming) || !game::armed(m.who))
    game::moveTo(m.who, to, 1.f);
  else // (nobody is in it any more)
    vh::invoke<void>(kWalkAiming, m.who, to, g_car, 1.f, 0.5f, int32_t(0), int32_t(0), kBurst, Entity{});
  m.aiming = true;
  m.target = g_car;
  m.aimAt = now;
}

// ---- The end ----
void end(const char* why, bool calm)
{
  core::log("code 5: over after %.0f s: %s; %d in custody", core::now() - g_since, why, g_cuffed);
  for (Man& m : g_men)
    if (calm)
      putAway(m);
  g_men.clear();
  g_on = false;
  g_step = Step::Coming;
  g_driver = g_subject = g_caller = g_looker = Ped{};
  g_car = Vehicle{};
  g_why = Why::None;
  g_done.clear();
  g_nextLook = core::now() + 1.0;
}

// Off, with a word from the officers.
void standDown(const char* why, const char* line)
{
  const bool there = fit(g_caller);
  if (there && *line)
    radio::pedSay(g_caller, line, true);
  for (const Ped& p : {g_driver, g_subject})
    if (fit(p) && !game::inVehicle(p) && !contacts::inCustody(p))
      contacts::standEasy(p);
  end(why, true);
}

Known knownOf(const contacts::CarStop& s)
{
  const persona::VehicleRecord car = persona::vehicle(s.car, s.driver);
  Known k;
  k.fled = s.fled;
  k.stolen = s.plate && car.stolen;
  k.owner = s.plate && !car.ownerWanted.empty();
  k.somebodyElse = s.name && !car.ownerIsDriver;
  k.wanted = s.name && runrules::warrantLevel(persona::of(s.driver).warrant) == 2;
  k.you = s.said;
  k.off = s.off;
  return k;
}

void begin(const contacts::CarStop& s, Why why, double now)
{
  g_on = true;
  g_driver = s.driver;
  g_car = s.car;
  g_why = why;
  g_step = Step::Coming;
  g_since = g_stepAt = now;
  g_wait = g_firstThere = 0;
  g_subject = g_caller = g_looker = Ped{};
  g_done.clear();
  g_men.clear();
  g_engineTold = g_engineAsked = g_warned = g_backSaid = g_wont = false;
  g_orders = g_cuffed = g_cuffTries = g_nameStep = g_lookStep = 0;
  const bool units = backup::policeOut();
  core::log("code 5: a Code 5 stop: %s; %s", words(why), units ? "police units are with you or coming" : "no police unit called yet");
  if (units) // (what came back was said a moment ago, and the status bar has the rest)
    radio::unit("Backup unit", pick({"Copy, Code 5. Stay back from the car, we'll call them out.", "Copy, Code 5. Nobody walks up on that car.",
                                     "Code 5, copy. We'll take it from behind the cars."}));
  else
    core::notify("Code 5 stop: %s. Call backup, and they'll order everyone out at gunpoint.", words(why));
}

void lookFor(double now)
{
  contacts::CarStop s;
  if (!g_enabled || !duty::on() || pursuit::active() || !contacts::carStop(&s) || !s.parked)
    return;
  if (const Why w = why(knownOf(s)); w != Why::None)
    begin(s, w, now);
}

// Is it still one? FALSE: it has ended.
bool stillOn(double now)
{
  if (!duty::on())
    return end("the shift is over", false), false;
  if (!game::exists(g_car))
    return end("the car is gone", true), false;
  if (game::distTo(g_car) > 160.f)
    return end("you've left", true), false;
  if (pursuit::active())
    return end("somebody is running", false), false; // (the units go after them)
  contacts::CarStop s;
  if (!g_engineTold && now >= g_nextLook && contacts::carStop(&s) && s.driver == g_driver)
  {
    g_nextLook = now + 0.5;
    const Why w = why(knownOf(s));
    if (w == Why::None)
    {
      if (s.off)
        standDown("you called it off", pick({"Copy, Code 5's off. Guns down.", "Alright, guns down. It's your stop."}));
      else
        standDown("the driver isn't the wanted owner", "That's not who we're looking for. Guns down.");
      return false;
    }
    if (w != g_why)
      core::log("code 5: now because %s", words(w)), g_why = w;
  }
  return true;
}

// ---- The orders ----
void next(double now)
{
  g_orders = g_cuffTries = g_nameStep = 0;
  g_backSaid = g_wont = false;
  // You may have ordered the driver out before anybody got here.
  if (fit(g_driver) && !isDone(g_driver) && !game::inVehicle(g_driver) && contacts::calledTo(g_driver) != contacts::At::Gone)
  {
    g_subject = g_driver;
    return go(Step::Follow, now);
  }
  g_subject = inside(true);
  if (g_subject.valid())
    return go(Step::Clear, now);
  // Everybody is out.
  g_looker = Ped{};
  float bestD = 40.f;
  for (const Man& m : g_men)
    if (m.orders && fit(m.who))
      if (const float d = game::dist(game::pos(m.who), game::pos(g_car)); d < bestD)
        bestD = d, g_looker = m.who;
  if (Man* m = find(g_looker))
  {
    rest(*m);
    m->thereAt = 0;
    m->betterAt = now;
    m->toldAt = -1e9;
  }
  g_lookStep = 0;
  if (g_looker.valid())
    radio::pedSay(g_looker, pick({"Moving up on the car.", "Cover me, I'm checking the car."}), true);
  go(Step::Look, now);
}

void done(double now)
{
  if (g_subject.valid())
    g_done.push_back(g_subject);
  g_subject = Ped{};
  next(now);
}

std::string callOut(bool again)
{
  if (again)
    return pick({"Do it now! Get out of the car!", "Get out of the car! Don't make this worse!", "Out of the car, now!"});
  const int seat = seatOf(g_subject);
  if (seat == -1)
    return pick({"Driver, open the door from the outside and step out! Slowly!", "Driver, out of the car! Slowly! Let me see your hands!"});
  if (seat == 0)
    return pick({"Passenger, step out of the car! Slowly! Hands first!", "You in the front! Out of the car! Let me see your hands!"});
  return pick({"You in the back, step out of the car! Slowly!", "Back seat, you're next! Out, and let me see your hands!"});
}

// Told five times: yours, and after a while they try again.
void wont(double now)
{
  if (!g_wont)
    core::notify("%s won't do as your backup says: it's up to you.", persona::name(g_subject).c_str());
  g_wont = true;
  go(Step::Follow, now);
}

Person personOf(const Ped& p)
{
  const persona::Conduct c = persona::conduct(p);
  Person q;
  q.driver = p == g_driver;
  q.stolen = c.stolenVehicle;
  q.fled = c.fledVehicle || c.fled;
  q.weapon = c.weaponFound || c.fought || c.attacked || (!q.driver && c.fled);
  q.named = contacts::nameKnown(p);
  q.warrant = q.named ? runrules::warrantLevel(persona::of(p).warrant) : 0;
  return q;
}

void nameStep(double now)
{
  if (now < g_wait)
    return;
  const persona::Record r = persona::of(g_subject);
  const std::string name = r.first + " " + r.last;
  switch (g_nameStep++)
  {
  case 0:
    return say("What's your name?", now);
  case 1:
    radio::pedSay(g_subject, name + ".", true);
    g_wait = now + 1.8;
    return;
  case 2:
    radio::unit("Backup unit", "Dispatch, run a name for us: " + name + ".");
    g_wait = now + 5.0;
    return;
  case 3:
    contacts::nameRun(g_subject);
    radio::say(r.warrant.empty() ? name + " comes back clear, no wants or warrants."
                                 : name + " comes back with an active warrant for " + r.warrant + ".",
               true);
    g_wait = now + 3.5;
    return;
  default:
    go(Step::Here, now);
  }
}

void step(double now)
{
  using contacts::Answer;
  using contacts::At;
  int there = 0, all = 0;
  for (const Man& m : g_men)
    if (m.orders)
      ++all, there += m.there ? 1 : 0;
  if (!fit(g_caller) || !find(g_caller))
  {
    g_caller = Ped{};
    for (const Man& m : g_men)
      if (m.orders && m.there && !(m.who == g_looker))
      {
        g_caller = m.who;
        break;
      }
  }
  if (all == 0)
  {
    // Nobody of theirs here (yet). Without them it's yours: over once the driver is out.
    if (g_step != Step::Coming && now - g_stepAt > 3.0 && g_step != Step::Cuffs)
    {
      if (g_subject.valid() && contacts::calledTo(g_subject) == At::Here)
        core::notify("%s is waiting with their hands up.", persona::name(g_subject).c_str());
      go(Step::Coming, now);
      g_firstThere = 0;
    }
    if (g_step == Step::Coming && !inside(false).valid())
      end("everybody is out, and no backup here", true);
    return;
  }
  if (g_step == Step::Coming)
    go(Step::Places, now);
  const At at = g_subject.valid() ? contacts::calledTo(g_subject) : At::Gone;
  // Whoever you take over is yours.
  if (at == At::Yours && g_step != Step::Follow && g_step != Step::Cuffs)
    return go(Step::Follow, now);
  // (Whoever gives the orders is needed for these. Alone, they're the one who cuffs too, and then has to get back.)
  if (!fit(g_caller) && g_step != Step::Places && g_step != Step::Cuffs && g_step != Step::Follow && g_step != Step::Look)
    return;
  switch (g_step)
  {
  case Step::Coming:
    return;
  case Step::Places:
    if (there > 0 && g_firstThere == 0)
      g_firstThere = now;
    if (there > 0 && fit(g_caller) && (there == all || now - g_firstThere > 5.0) && now - g_firstThere > 1.2)
      next(now);
    return;
  case Step::Clear:
  {
    if (at == At::Gone || at == At::Custody)
    {
      // (A passenger nobody has spoken to yet isn't anybody's: they're only in the car.)
      if (!fit(g_subject) || at == At::Custody || !game::inVehicle(g_subject))
        return done(now);
    }
    else if (at != At::InCar)
      return go(Step::Follow, now);
    const Ped self = game::me();
    const Vector3 y = game::pos(self), a = game::pos(g_caller), b = game::pos(g_subject);
    const bool clear = game::inVehicle(self) || youreClear(game::dist2d(y, game::pos(g_car)), offLine(y.x, y.y, a.x, a.y, b.x, b.y));
    if (!clear)
    {
      if (!g_warned && fit(g_caller) && now >= g_wait)
      {
        g_warned = true;
        say(pick({"Step back from the car! We've got guns on it!", "Get back here behind the cars! We'll call them out!"}), now);
      }
      return;
    }
    if (now < g_wait || !fit(g_caller))
      return;
    if (g_subject == g_driver && !g_engineTold)
    {
      g_engineTold = true;
      say(pick({"Driver! Turn off the engine and put your hands out the window!", "Driver! Shut the car off! Hands out the window, both of them!"}), now);
      return go(Step::Engine, now);
    }
    say(callOut(false), now);
    return go(Step::Order, now);
  }
  case Step::Engine:
    if (!g_engineAsked && now - g_stepAt > 2.0)
    {
      g_engineAsked = true;
      if (!contacts::shutOff(g_subject))
      {
        core::log("code 5: %s doesn't turn the engine off", game::ref(g_subject).c_str());
        g_wait = now + 4.0;
      }
    }
    if (!g_engineAsked || now < g_wait + 0.8)
      return;
    say(callOut(false), now);
    return go(Step::Order, now);
  case Step::Order:
  case Step::Again:
  {
    if (now < g_wait)
      return;
    if (at == At::Custody || (at != At::InCar && !game::inVehicle(g_subject)))
      return go(Step::Out, now);
    ++g_orders;
    const Answer how = contacts::calledOut(g_subject, g_car, g_caller);
    core::log("code 5: %s told to get out (%d): %s", game::ref(g_subject).c_str(), g_orders,
              how == Answer::Comes ? "comes" : how == Answer::Stalls ? "won't" : how == Answer::Plans ? "has something else in mind" : "can't be told");
    if (how == Answer::No)
      return done(now);
    if (how == Answer::Stalls && g_orders >= 5)
      return wont(now);
    if (how == Answer::Stalls)
    {
      say(callOut(true), now + 2.5);
      return go(Step::Again, now);
    }
    return go(Step::Out, now);
  }
  case Step::Out:
    if (at == At::Gone || at == At::Custody)
      return done(now);
    if (at == At::Here)
      return go(Step::Here, now);
    if (at == At::Coming)
      return go(Step::Back, now);
    if (now - g_stepAt < (at == At::InCar ? 9.0 : 2.5))
      return;
    if (g_orders >= 5)
      return wont(now);
    if (at == At::Out) // (they thought better of whatever they had in mind, or not yet)
      g_orders += contacts::calledOut(g_subject, g_car, g_caller) == Answer::Plans ? 0 : 1;
    else
    {
      say(callOut(true), now);
      return go(Step::Again, now);
    }
    g_stepAt = now;
    return;
  case Step::Back:
    if (at == At::Gone || at == At::Custody)
      return done(now);
    if (at == At::Out)
      return go(Step::Out, now);
    if (!g_backSaid && (handsup::walking(g_subject) || now - g_stepAt > 1.0))
    {
      g_backSaid = true;
      say(pick({"Hands up! Turn around, and walk backwards to my voice!", "Turn around! Keep those hands up and walk back to me!"}), now);
    }
    if (at == At::Here && now >= g_wait)
    {
      say(pick({"Stop! Right there. Don't move!", "That's far enough! Stay right there!"}), now);
      go(Step::Here, now);
    }
    return;
  case Step::Here:
  {
    if (at == At::Gone || at == At::Custody)
      return done(now);
    if (now < g_wait)
      return;
    switch (deal(personOf(g_subject)))
    {
    case Deal::Ask:
      return go(Step::Name, now);
    case Deal::Cuff:
      if (backup::cuffFor(g_subject, 60.f, g_caller))
        return go(Step::Cuffs, now);
      core::notify("%s is yours to cuff: your backup has their hands full.", persona::name(g_subject).c_str());
      return go(Step::Follow, now);
    case Deal::Yours:
    {
      const Ped p = g_subject;
      if (p == g_driver)
        return standDown("nothing on the driver", g_why == Why::Owner ? "That's not who we're looking for. Guns down." : "Nothing on them. Guns down.");
      contacts::standEasy(p);
      say(pick({"This one checks out.", "Nothing on this one. They're all yours."}), now);
      return done(now);
    }
    }
    return;
  }
  case Step::Name:
    if (at == At::Gone || at == At::Custody)
      return done(now);
    return nameStep(now);
  case Step::Cuffs:
    if (at == At::Custody)
    {
      ++g_cuffed;
      if (!backup::escorting(g_subject))
        contacts::waitHere(g_subject); // (there, not across the line of fire to you)
      return done(now);
    }
    if (at == At::Gone)
      return done(now);
    if (now - g_stepAt > 5.0 && !backup::seeingTo(g_subject))
      return go(++g_cuffTries > 2 ? Step::Follow : Step::Here, now);
    return;
  case Step::Follow:
    // You're dealing with them: they cover you, and go on when that's done.
    if (at == At::InCar && now - g_stepAt > (g_orders >= 5 ? 30.0 : 4.0))
    {
      g_orders = std::min(g_orders, 3);
      return go(Step::Clear, now);
    }
    if (at == At::Custody)
      ++g_cuffed;
    if (at == At::Gone || at == At::Custody || (at == At::Out && now - g_stepAt > 6.0 && !contacts::aboutToRun(g_subject)))
      return done(now);
    return;
  case Step::Look:
    if (!find(g_looker) && now - g_stepAt > 2.0)
      return end("nobody free to look into the car", true);
    if (g_lookStep < 2)
      return;
    radio::pedSay(g_looker, pick({"Car's clear!", "Clear! Nobody else in it."}), true);
    if (g_cuffed > 1)
      core::notify("The car is empty. %d in custody, all yours.", g_cuffed);
    else if (g_cuffed == 1)
      core::notify("The car is empty. Your prisoner is waiting by the police cars.");
    return end("the car is clear", true);
  }
}
} // namespace

bool on()
{
  return g_on;
}

bool on(const Vehicle& car)
{
  return g_on && car.valid() && car == g_car;
}

bool working()
{
  return g_on && g_step != Step::Coming && g_step != Step::Follow;
}

bool coming()
{
  return g_on;
}

bool gunsOn(const Ped& p)
{
  const Vehicle in = game::inVehicle(p) ? game::vehicleOf(p) : Vehicle{};
  return g_on && std::any_of(g_men.begin(), g_men.end(), [&](const Man& m) {
           return m.aiming && fit(m.who) && (m.target == p || (in.valid() && in == g_car));
         });
}

std::string hudLine()
{
  if (!g_on)
    return "";
  const bool driver = g_subject == g_driver;
  switch (g_step)
  {
  case Step::Coming:
    return backup::policeOut() ? "Stay back: backup is coming" : "Call backup to order them out";
  case Step::Places:
    return "Backup is taking cover";
  case Step::Clear:
    return g_warned ? "Step back behind the police cars" : "Backup has guns on the car";
  case Step::Engine:
  case Step::Order:
  case Step::Again:
  case Step::Out:
    return driver ? "Backup is ordering the driver out" : "Backup is ordering a passenger out";
  case Step::Follow:
    return "Your backup covers you";
  case Step::Look:
    return "Backup is checking the car";
  default:
    return driver ? "Backup is dealing with the driver" : "Backup is dealing with a passenger";
  }
}

bool can(const Ped& driver)
{
  load();
  contacts::CarStop s;
  return g_enabled && duty::on() && !g_on && contacts::carStop(&s) && s.driver == driver && s.parked;
}

void declare(const Ped& driver)
{
  if (!can(driver))
    return;
  contacts::codeFive(driver, true);
  g_nextLook = 0;
}

void callOff(const Ped& driver)
{
  if (!g_on)
    return;
  contacts::codeFive(g_driver.valid() ? g_driver : driver, false);
  standDown("you called it off", pick({"Copy, Code 5's off. Guns down.", "Alright, guns down. It's your stop."}));
}

bool officer(const Ped& p, const Vehicle& own, bool orders, double now)
{
  if (!g_on || !fit(p) || game::inVehicle(p) || !game::exists(g_car) || game::dist(game::pos(p), game::pos(g_car)) > 70.f)
    return false;
  Man* m = find(p);
  if (!m)
  {
    Man n;
    n.who = p;
    n.own = own;
    n.orders = orders;
    g_men.push_back(n);
    m = &g_men.back();
    game::clearTasks(p, false);
  }
  m->seen = now;
  manStep(*m, now);
  return true;
}

bool has(const Ped& p)
{
  return g_on && find(p) != nullptr;
}

void handsFree(const Ped& p)
{
  if (Man* m = find(p))
  {
    putAway(*m);
    g_men.erase(g_men.begin() + (m - g_men.data()));
  }
}

void tick(double now)
{
  load();
  if (!g_on)
  {
    if (now >= g_nextLook)
    {
      g_nextLook = now + 0.5;
      lookFor(now);
    }
    return;
  }
  // (Whoever has something else to do for a moment: a fight, somebody to cuff. They take a place again after that.)
  g_men.erase(std::remove_if(g_men.begin(), g_men.end(), [&](const Man& m) { return !fit(m.who) || now - m.seen > 1.5; }), g_men.end());
  watchGuns(now);
  if (stillOn(now))
    step(now);
}

void clear()
{
  if (g_on)
    end("LPDFR stops", false);
  g_men.clear();
  g_nextLook = 0;
}

void reload()
{
  g_loaded = false;
}
} // namespace codefive
