// Handing prisoners over at a station. Stop there with someone in custody and officers of its department come out, up to two at
// a time, from round a corner of the building where you can't see it. Each walks up to one of your prisoners (out of your car
// first, when they sit in it), has a word with you, takes them by the arm and walks them in. The arrest goes on file as they
// take them: from then on you're free. With more prisoners than officers the next ones come out as the first go in.
// Booking them from the menu does the same, only that the arrest is on file at once. Nobody stands there for good: every step
// has a time limit, and where no officer can come the prisoner walks in alone, as before.
#include "booking.h"

#include "bookrules.h"
#include "escort.h"
#include "fleet.h"
#include "police.h"
#include "radio.h"
#include "ui.h"

#include <algorithm>
#include <cmath>

namespace booking
{
namespace
{
constexpr int kMap = 1; // (solidBetween: the map itself, not cars)

enum class Step
{
  Coming, // on the way to them
  Word,   // a word with you
  Out,    // the prisoner gets out of your car
  Take,   // by the arm
  In,     // walks them in
  Back    // nobody to take after all: goes back in alone
};

struct Officer
{
  Ped ped;
  Ped who;
  Step step = Step::Coming;
  double since = 0, deadline = 0, next = 0;
  double slowSince = 0, seenAt = 0;
  int tries = 0;
  Vector3 spot{}; // on the way in: where they last got to, and when
  double spotAt = 0;
  int stuck = 0; // ... and how often they stood there for too long
};

struct Prisoner
{
  Ped ped;
  bool filed = false; // the arrest is on file: they're ours, not yours any more
  int failed = 0;     // officers who didn't make it to them
};

std::vector<Officer> g_officers;
std::vector<Prisoner> g_prisoners;

// The place they come out of and go in by.
bool g_hasDoor = false, g_doorHidden = false;
Vector3 g_door{};
int g_probe = -1; // looking for it: the next place to try (-1: not looking)
float g_bestWorth = 1e9f;
Vector3 g_best{};
bool g_bestWall = false;
double g_noneUntil = 0; // nowhere to come out here: not looked for again before this

double g_stillSince = 0, g_nextAuto = 0, g_nextOut = 0, g_drivingSince = 0;
int g_visit = 0;        // officers made on this visit
double g_wordAt = -1e9; // somebody said something
bool g_greeted = false;
bool g_woman = false; // the next one out
int g_on = -1;

bool on()
{
  if (g_on < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_on = ini.geti("booking_escort", 1) != 0 && ini.geti("booking_walk_in", 1) != 0 ? 1 : 0;
  }
  return g_on == 1;
}

bool alive(const Ped& p)
{
  return game::exists(p) && !game::dead(p);
}

// Whether you'd see somebody standing there: in the picture, and nothing of the map in between.
bool wallBefore(Vector3 at)
{
  const Vector3 eye = game::camPos();
  return game::solidBetween(eye, game::vec(at.x, at.y, at.z + 0.6f), kMap, Entity{}) &&
         game::solidBetween(eye, game::vec(at.x, at.y, at.z + 1.8f), kMap, Entity{});
}
bool onScreen(Vector3 at)
{
  float x = 0.f, y = 0.f;
  return game::screenPos(game::vec(at.x, at.y, at.z + 1.f), &x, &y) && x > -0.05f && x < 1.05f && y > -0.1f && y < 1.1f;
}
bool youSee(Vector3 at)
{
  return onScreen(at) && !wallBefore(at);
}

Prisoner* find(const Ped& p)
{
  for (Prisoner& q : g_prisoners)
    if (q.ped == p)
      return &q;
  return nullptr;
}

void drop(const Ped& p)
{
  g_prisoners.erase(std::remove_if(g_prisoners.begin(), g_prisoners.end(), [&](const Prisoner& q) { return q.ped == p; }), g_prisoners.end());
}

// Taken out of the world (gone inside).
void takeAway(const Ped& p)
{
  Ped copy = p;
  escort::letGo(p, "inside the station");
  game::unclaim(p);
  if (!game::exists(copy))
    return;
  if (game::dead(copy))
    game::release(copy);
  else
    game::removePed(copy);
}

// Where you'd see it happen they're only let go.
void letBe(const Ped& p)
{
  escort::letGo(p, "the booking is off");
  if (!game::exists(p))
    return game::unclaim(p);
  if (!game::dead(p) && !youSee(game::pos(p)))
    return takeAway(p);
  game::unclaim(p);
  if (!game::dead(p))
  {
    game::ignoreWorld(p, false);
    if (!game::inVehicle(p))
      game::wander(p);
  }
  game::release(p);
}

// No officer for this one: booked already, they walk in alone; still yours, you have the menu.
void without(const Ped& who, const char* why)
{
  const Ped p = who; // (it may be the one in the list)
  const Prisoner* q = find(p);
  if (!q)
    return;
  const bool filed = q->filed;
  core::log("booking: no officer for %s (%s): %s", game::ref(p).c_str(), why, filed ? "they walk in alone" : "they stay with you");
  for (Officer& o : g_officers)
    if (o.who == p)
      o.who = Ped{};
  drop(p);
  if (filed && alive(p))
  {
    escort::letGo(p, "no officer for them");
    contacts::walkInAlone(p);
  }
  else if (!filed)
    g_nextAuto = std::max(g_nextAuto, core::now() + 60.0);
}

void say(const Ped& p, std::initializer_list<const char*> lines)
{
  static const char* s_last = nullptr;
  const char* line = s_last;
  for (int i = 0; i < 6 && line == s_last; ++i)
    line = *(lines.begin() + core::randInt(0, int(lines.size()) - 1));
  s_last = line;
  g_wordAt = core::now();
  radio::pedSay(p, line);
}

// ---- The door ----
// Nobody knows where the stations' doors are. Places on foot around the building are tried, a few at a time, and the one that
// lies out of your sight behind a wall, near the building and not too far for you, is where they come from.
void startLooking()
{
  g_probe = 0;
  g_bestWorth = 1e9f;
}

// The model code of the station's officers.
std::string code()
{
  Vector3 at;
  std::string name;
  if (!duty::bookingPoint(&at, &name))
    return duty::departmentCode();
  const std::string c = duty::codeOf(name);
  // (A station you added yourself isn't on that list: whoever polices the place.)
  return c == "vc" && name.find("Vice City") == std::string::npos ? duty::jurisdictionCode() : c;
}

// Who comes out next: asked for ahead, so that nothing waits for it.
void nextOne()
{
  g_woman = core::chance(0.4f);
  const std::vector<std::string> models = duty::streetOfficers(code(), g_woman);
  if (!models.empty())
    game::requestModel(game::modelKey(models.front().c_str()));
}

// TRUE when the search is over.
bool look(double now)
{
  constexpr int kRings = 6, kAround = 8, kAll = kRings * kAround;
  constexpr float kRing[kRings] = {0.f, 7.f, 14.f, 22.f, 32.f, 44.f};
  Vector3 station;
  if (!duty::bookingPoint(&station, nullptr))
  {
    g_probe = -1;
    g_noneUntil = now + 60.0;
    return true;
  }
  const Vector3 here = game::pos(game::me());
  for (int n = 0; n < 4 && g_probe < kAll; ++n, ++g_probe)
  {
    const int ring = g_probe / kAround;
    if (ring == 0 && g_probe % kAround != 0)
      continue;
    const float a = float(g_probe % kAround) * 0.7854f + float(ring) * 0.4f;
    Vector3 at;
    if (!fleet::footSpot(game::vec(station.x + std::cos(a) * kRing[ring], station.y + std::sin(a) * kRing[ring], here.z), &at))
      continue;
    bookrules::Place p;
    p.fromYou = game::dist2d(at, here);
    p.fromStation = game::dist2d(at, station);
    p.up = at.z - here.z;
    p.wall = wallBefore(at);
    p.offScreen = !onScreen(at);
    const float w = bookrules::worth(p);
    if (w > 0.f && w < g_bestWorth)
      g_bestWorth = w, g_best = at, g_bestWall = p.wall;
  }
  if (g_probe < kAll)
    return false;
  g_probe = -1;
  g_hasDoor = g_bestWorth < 1e8f;
  if (!g_hasDoor && fleet::hiddenSpot(&g_best))
    g_hasDoor = true, g_bestWall = false;
  if (g_hasDoor)
  {
    g_door = g_best;
    g_doorHidden = g_bestWall;
    core::log("booking: officers come out %.0f m from you, %.0f m from the middle of the station, %s", game::dist2d(g_door, here),
              game::dist2d(g_door, station), g_doorHidden ? "behind a wall" : "outside your view");
  }
  else
  {
    g_noneUntil = now + 20.0;
    core::log("booking: nowhere out of sight for an officer to come from");
  }
  return true;
}

bool comeOut(double now)
{
  if (youSee(g_door)) // (you've walked round the corner since)
  {
    g_hasDoor = false;
    startLooking();
    return false;
  }
  const Vector3 here = game::pos(game::me());
  const float way = std::atan2(-(here.x - g_door.x), here.y - g_door.y) / 0.0174533f; // (0 is north and it turns anticlockwise)
  Officer o;
  o.ped = fleet::spawnPed(duty::streetOfficers(code(), g_woman), g_door, way);
  if (!game::exists(o.ped))
  {
    g_noneUntil = now + 60.0;
    g_hasDoor = false; // (nobody comes now: those waiting go in alone, or stay with you)
    core::log("booking: no officer could be made");
    return false;
  }
  game::keep(o.ped);
  game::claim(o.ped);
  game::ignoreWorld(o.ped, true);
  o.since = now;
  g_officers.push_back(o);
  ++g_visit;
  nextOne();
  return true;
}

// ---- One officer ----
void setStep(Officer& o, Step s, double now, double limit)
{
  o.step = s;
  o.since = o.next = o.seenAt = now; // (not seen for a while: counted from here)
  o.deadline = now + limit;
  o.slowSince = 0;
  o.tries = o.stuck = 0;
  o.spot = game::pos(o.ped);
  o.spotAt = now;
}

// The back door they sit at, room to open it.
Vector3 besideThem(const Ped& p)
{
  const Vehicle v = game::vehicleOf(p);
  Vector3 mn = game::vec(-1.f, -2.4f, 0.f), mx = game::vec(1.f, 2.4f, 0.f);
  game::modelBox(v, &mn, &mx);
  const bool left = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, 1) == p;
  const Vector3 at = game::pos(p), middle = game::pos(v), right = game::offset(v, 1.f, 0.f, 0.f);
  // (Another seat: whichever side they're on.)
  const float side = (at.x - middle.x) * (right.x - middle.x) + (at.y - middle.y) * (right.y - middle.y);
  return game::offset(v, left || side < -0.1f ? mn.x - 0.9f : mx.x + 0.9f, -1.3f, 0.f);
}

// The arrest goes on file, and they're the station's.
void file(Prisoner& q)
{
  if (q.filed)
    return;
  q.filed = true;
  const Ped p = q.ped;
  contacts::fileBooking(p);
  game::keep(p);
  game::claim(p);
  game::ignoreWorld(p, true);
}

void greet(Officer& o, const Prisoner& q)
{
  int here = 0;
  for (const Prisoner& r : g_prisoners)
    here += r.filed ? 0 : 1;
  const std::string what = q.filed ? "" : bookrules::spoken(persona::charges(q.ped));
  if (g_greeted || what.empty())
  {
    say(o.ped, {"I'll take them from here.", "I've got them. Thanks.", "We'll take it from here."});
    o.deadline = core::now() + 1.6;
  }
  else
  {
    say(o.ped, {"I'll take them from here. What have we got?", "Hey. What have you got for us?", "Got one for us? What are they in for?"});
    const std::string line = here > 1 ? core::fmt("%d for you. This one's in for %s.", here, what.c_str())
                                      : core::fmt("This one's in for %s.", what.c_str());
    radio::later(2.3, [line] {
      if (!radio::asking() && !radio::youTalking())
        radio::youSay(line);
    });
    o.deadline = core::now() + 4.8;
  }
  g_greeted = true;
}

void goBack(Officer& o, double now)
{
  o.who = Ped{};
  setStep(o, Step::Back, now, 90.0);
}

// FALSE: this officer is done.
bool officerTick(Officer& o, double now)
{
  if (!alive(o.ped))
  {
    if (Prisoner* q = find(o.who))
      ++q->failed;
    core::log("booking: the officer %s is down or gone", game::ref(o.ped).c_str());
    game::unclaim(o.ped);
    if (game::exists(o.ped) && game::dead(o.ped))
      backup::officerDown(o.ped, true); // (let go there, once the medics have seen to them)
    else
      game::release(o.ped);
    return false;
  }
  if (game::inVehicle(o.ped) && now >= o.next) // (never in anybody's car)
  {
    game::leaveVehicle(o.ped);
    o.next = now + 2.0;
    return true;
  }
  Prisoner* q = find(o.who);
  if (o.step != Step::Back && (!q || !alive(o.who)))
    goBack(o, now);
  const Vector3 at = game::pos(o.ped);
  const bool seen = youSee(at) || (o.step == Step::In && alive(o.who) && youSee(game::pos(o.who)));
  if (seen || o.seenAt == 0)
    o.seenAt = now;
  const float toDoor = game::dist2d(at, g_door);

  switch (o.step)
  {
  case Step::Coming:
  {
    const bool sits = game::inVehicle(o.who);
    const Vector3 to = sits ? besideThem(o.who) : game::pos(o.who);
    const float d = game::dist2d(at, to);
    if (d < (sits ? 1.3f : bookrules::kReach) || (sits && o.slowSince != 0 && now - o.slowSince > 1.5))
    {
      game::clearTasks(o.ped, false);
      game::turnToFace(o.ped, game::me());
      setStep(o, Step::Word, now, 1.0);
      greet(o, *q);
      core::log("booking: officer %s is with %s%s", game::ref(o.ped).c_str(), game::ref(o.who).c_str(), sits ? ", in your car" : "");
      return true;
    }
    // (Something in the way of the last step to the car door.)
    if (sits && d < 3.5f && game::speed(o.ped) < 0.3f)
      o.slowSince = o.slowSince == 0 ? now : o.slowSince;
    else
      o.slowSince = 0;
    if (now >= o.deadline)
    {
      if (!youSee(at) && !youSee(to) && o.tries++ < 2)
      {
        core::log("booking: officer %s takes too long: put nearer, out of your sight", game::ref(o.ped).c_str());
        game::teleport(o.ped, game::vec(to.x + 1.2f, to.y + 1.2f, game::pos(o.who).z));
        o.deadline = now + 15.0;
        o.next = now;
        return true;
      }
      without(o.who, "the officer didn't get to them");
      goBack(o, now);
      return true;
    }
    if (now >= o.next)
    {
      o.next = now + 2.5;
      const float pace = d > 25.f ? 2.f : 1.f;
      if (d > 9.f || !sits)
        game::goTo(o.ped, sits ? Entity(game::vehicleOf(o.who)) : Entity(o.who), sits ? 4.f : 1.4f, pace);
      else
        game::moveTo(o.ped, to, 1.f);
    }
    return true;
  }
  case Step::Word:
    if (now < o.deadline || (!q->filed && ui::isOpen() && now - o.since < bookrules::kMenuWait))
      return true; // (you're still in the menu: their charges, perhaps)
    file(*q);
    if (game::inVehicle(o.who))
    {
      game::leaveVehicle(o.who);
      setStep(o, Step::Out, now, 6.0);
    }
    else
      setStep(o, Step::Take, now, 12.0);
    return true;
  case Step::Out:
    if (!game::inVehicle(o.who))
    {
      game::standStill(o.who, -1);
      setStep(o, Step::Take, now, 12.0);
      o.next = now + 0.6; // (on both feet first)
      return true;
    }
    if (now >= o.deadline)
    {
      o.deadline = now + 5.0;
      if (++o.tries < 3 || (youSee(game::pos(o.who)) && o.tries < 6))
        game::leaveVehicle(o.who);
      else
      {
        core::log("booking: %s wouldn't get out of the car: put beside it", game::ref(o.who).c_str());
        game::teleport(o.who, besideThem(o.who));
      }
    }
    return true;
  case Step::Take:
  {
    if (now < o.next)
      return true;
    const float d = game::dist2d(at, game::pos(o.who));
    if (d > bookrules::kReach && now < o.deadline)
    {
      game::goTo(o.ped, o.who, 1.2f, 1.f);
      o.next = now + 1.5;
      return true;
    }
    const bool arm = d <= bookrules::kReach && escort::take(o.ped, o.who);
    if (arm)
      game::clearTasks(o.ped, false);
    else
    {
      escort::letGo(o.who, "the station's officer takes them");
      game::follow(o.who, o.ped, game::vec(0.5f, -0.7f, 0.f), 1.f);
    }
    if (now - g_wordAt > 1.5)
      say(o.ped, {"Come on, let's get you processed.", "This way. Inside.", "Let's go. Nice and easy.", "Come on. This way."});
    core::log("booking: officer %s walks %s in%s, %.0f m", game::ref(o.ped).c_str(), game::ref(o.who).c_str(), arm ? " by the arm" : "", toDoor);
    setStep(o, Step::In, now, bookrules::walkTime(toDoor));
    return true;
  }
  case Step::In:
  {
    if (bookrules::inside(now - o.since, now - o.seenAt, toDoor < 3.f, game::distTo(o.ped)))
    {
      core::log("booking: %s taken inside after %.0f s, %.0f m from the door%s", game::ref(o.who).c_str(), now - o.since, toDoor,
                now - o.since > bookrules::kWalkIn ? " (out of time: as soon as you looked away)" : "");
      const Ped who = o.who;
      drop(who);
      takeAway(who);
      takeAway(o.ped);
      g_nextOut = std::max(g_nextOut, now + 4.0); // (the next one comes out after that)
      return false;
    }
    const bool arm = escort::by(o.who) == o.ped;
    // There, and you're still looking: a little further round the building.
    if (toDoor < 1.6f && seen && now - o.seenAt < 0.1 && now >= o.deadline)
    {
      o.deadline = now + 25.0;
      if (g_probe < 0 && o.tries++ < 2)
        startLooking();
    }
    if (game::dist2d(at, o.spot) > 2.f)
      o.spot = at, o.spotAt = now;
    else if (bookrules::stuck(now - o.spotAt, toDoor))
    {
      // Not by the arm from here on (the two of them don't get through everywhere), then another way in as well.
      ++o.stuck;
      o.spotAt = now;
      core::log("booking: officer %s and %s get nowhere, %.0f m from the door: %s", game::ref(o.ped).c_str(), game::ref(o.who).c_str(),
                toDoor, o.stuck == 1 ? "they walk behind the officer now" : "another way in is looked for");
      escort::letGo(o.who, "they get nowhere like this");
      if (o.stuck > 1 && g_probe < 0)
        startLooking();
      game::clearTasks(o.ped, false);
      game::follow(o.who, o.ped, game::vec(0.5f, -0.7f, 0.f), 1.f);
      o.next = now + 0.3;
      return true;
    }
    if (now < o.next || (arm && !escort::settled(o.who)))
      return true;
    o.next = now + 4.0;
    const float apart = game::dist2d(at, game::pos(o.who));
    if (!arm && o.stuck == 0 && apart < 2.3f && now - o.since < 60.0 && now - o.since > 1.0 && escort::take(o.ped, o.who)) // (it had to let go)
    {
      game::clearTasks(o.ped, false);
      o.next = now + 0.5;
      return true;
    }
    if (!arm && apart > 3.f)
      game::follow(o.who, o.ped, game::vec(0.5f, -0.7f, 0.f), 1.f);
    if (toDoor > 1.6f && !game::moveTo(o.ped, g_door, 1.f))
      game::wander(o.ped);
    return true;
  }
  case Step::Back:
    if (bookrules::inside(now - o.since, now - o.seenAt, toDoor < 3.f, game::distTo(o.ped)))
    {
      takeAway(o.ped);
      return false;
    }
    if (now >= o.deadline)
    {
      letBe(o.ped);
      return false;
    }
    if (now >= o.next)
    {
      o.next = now + 5.0;
      if (!game::moveTo(o.ped, g_door, 1.f))
        game::wander(o.ped);
    }
    return true;
  }
  return true;
}

// ---- Yours, at the station ----
// Those by you on foot or in your car whom nobody else has.
std::vector<Ped> yours()
{
  std::vector<Ped> out;
  auto add = [&](const std::vector<Ped>& some, float range) {
    for (const Ped& p : some)
      if (alive(p) && !transport::carrying(p) && !backup::seeingTo(p) && game::distTo(p) < range &&
          std::find(out.begin(), out.end(), p) == out.end())
        out.push_back(p);
  };
  add(contacts::custodyInCar(), 45.f);
  add(contacts::custodyOnFoot(), 25.f);
  return out;
}

void autoTick(double now)
{
  if (now < g_nextAuto)
    return;
  g_nextAuto = now + 0.5;
  if (!duty::on() || contacts::custodyCount() == 0 || pursuit::active() || !duty::canBook())
  {
    g_stillSince = 0;
    return;
  }
  const Vehicle car = game::myVehicle();
  const bool foot = !game::exists(car);
  if (!foot && game::speed(car) > 0.5f)
    g_stillSince = 0;
  else if (g_stillSince == 0)
    g_stillSince = now;
  if (g_stillSince == 0 || !bookrules::parked(foot, now - g_stillSince) || (!g_hasDoor && now < g_noneUntil))
    return;
  for (const Ped& p : yours())
    if (!find(p))
    {
      g_prisoners.push_back({p});
      core::log("booking: at the station with %s: an officer comes out", game::ref(p).c_str());
      if (g_visit == 0)
        nextOne();
    }
}
} // namespace

bool hand(const Ped& p)
{
  const double now = core::now();
  if (!on() || !alive(p) || !duty::canBook() || (!g_hasDoor && now < g_noneUntil))
    return false;
  if (Prisoner* q = find(p))
    q->filed = true; // (an officer was on the way already)
  else
  {
    Prisoner n;
    n.ped = p;
    n.filed = true;
    g_prisoners.push_back(n);
  }
  game::keep(p);
  game::claim(p);
  game::ignoreWorld(p, true);
  if (!game::inVehicle(p))
  {
    game::clearTasks(p, false);
    game::standStill(p, -1);
  }
  core::log("booking: %s is booked: an officer comes out for them", game::ref(p).c_str());
  return true;
}

bool has(const Ped& p)
{
  return find(p) != nullptr;
}

std::string hudLine()
{
  int waiting = 0;
  float nearest = 1e9f; // the first one on the way
  for (const Officer& o : g_officers)
    if (o.step == Step::Coming && game::exists(o.ped))
      nearest = std::min(nearest, game::distTo(o.ped));
  for (const Prisoner& q : g_prisoners)
    waiting += std::none_of(g_officers.begin(), g_officers.end(),
                            [&](const Officer& o) { return o.who == q.ped && (o.step == Step::Take || o.step == Step::In); })
                   ? 1
                   : 0;
  if (waiting == 0)
    return "";
  return std::string(waiting == 1 ? "An officer is coming out for your prisoner" : "Officers are coming out for your prisoners") +
         (nearest < 1e8f ? "  " + core::distance(nearest) : std::string());
}

void tick(double now)
{
  if (!on())
    return;
  autoTick(now);
  if (g_prisoners.empty() && g_officers.empty())
  {
    if (g_hasDoor || g_visit > 0)
    {
      g_hasDoor = g_greeted = false; // (next time you may stand somewhere else)
      g_probe = -1;
      g_visit = 0;
    }
    return;
  }
  // You drive off with them: the officers go back in.
  const Vehicle car = game::myVehicle();
  const bool driving = game::exists(car) && game::speed(car) > 2.5f;
  if (!driving)
    g_drivingSince = 0;
  else if (g_drivingSince == 0)
    g_drivingSince = now;
  for (size_t i = g_prisoners.size(); i-- > 0;)
  {
    const Prisoner q = g_prisoners[i];
    if (!alive(q.ped))
    {
      core::log("booking: %s is %s", game::ref(q.ped).c_str(), game::exists(q.ped) ? "dead" : "gone");
      if (q.filed) // (not booked yet: still yours, and the medics' or the coroner's now)
      {
        game::unclaim(q.ped);
        if (game::exists(q.ped))
          game::release(q.ped);
      }
      drop(q.ped);
    }
    else if (!q.filed && (!contacts::inCustody(q.ped) || transport::carrying(q.ped) || !duty::on() || game::distTo(q.ped) > 60.f ||
                          (driving && now - g_drivingSince > 1.5)))
    {
      core::log("booking: %s stays with you: %s", game::ref(q.ped).c_str(), driving ? "you drove off" : "they're not here to be booked");
      drop(q.ped);
      g_stillSince = 0;
    }
    else if (q.filed && driving && now - g_drivingSince > 1.5 && game::inVehicle(q.ped) && game::vehicleOf(q.ped) == car)
    {
      core::log("booking: you drove off with %s, who is booked: taken off your hands", game::ref(q.ped).c_str());
      drop(q.ped);
      takeAway(q.ped);
    }
    else if (q.failed >= 2)
      without(q.ped, "two officers didn't make it");
    else if (q.filed && !game::kept(q.ped))
    {
      // (The call or the chase they were part of ended meanwhile, and let go of them.)
      core::log("booking: %s was let go of by a call that ended: still the station's", game::ref(q.ped).c_str());
      game::keep(q.ped);
      game::ignoreWorld(q.ped, true);
      game::clearTasks(q.ped, false);
      if (!game::inVehicle(q.ped) && !escort::held(q.ped))
        game::standStill(q.ped, -1);
    }
  }
  for (size_t i = 0; i < g_officers.size();)
    if (officerTick(g_officers[i], now))
      ++i;
    else
      g_officers.erase(g_officers.begin() + long(i));

  // More of them, one after the other.
  std::vector<Ped> waiting;
  for (const Prisoner& q : g_prisoners)
    if (std::none_of(g_officers.begin(), g_officers.end(), [&](const Officer& o) { return o.who == q.ped; }))
      waiting.push_back(q.ped);
  if (g_probe >= 0 && !look(now))
    return;
  if (waiting.empty())
    return;
  // One on the way back in turns round.
  for (Officer& o : g_officers)
    if (o.step == Step::Back && !waiting.empty())
    {
      o.who = waiting.front();
      waiting.erase(waiting.begin());
      setStep(o, Step::Coming, now, bookrules::walkTime(game::dist2d(game::pos(o.ped), game::pos(o.who))));
    }
  if (!g_hasDoor)
  {
    if (now < g_noneUntil)
      for (const Ped& p : waiting)
        without(p, "nowhere for one to come from");
    else if (g_probe < 0)
      startLooking();
    return;
  }
  if (now < g_nextOut || bookrules::more(int(waiting.size()), int(g_officers.size()), 0) == 0)
    return;
  if (!comeOut(now))
    return;
  g_nextOut = now + 1.2;
  Officer& o = g_officers.back();
  // The nearest of those waiting.
  o.who = *std::min_element(waiting.begin(), waiting.end(), [&](const Ped& a, const Ped& b) {
    return game::dist2d(game::pos(a), g_door) < game::dist2d(game::pos(b), g_door);
  });
  const float d = game::dist2d(g_door, game::pos(o.who));
  setStep(o, Step::Coming, now, bookrules::walkTime(d));
  core::log("booking: officer %s (%s) comes out for %s, %.0f m", game::ref(o.ped).c_str(), code().c_str(), game::ref(o.who).c_str(), d);
}

void clear()
{
  for (const Prisoner& q : g_prisoners)
    if (q.filed)
      letBe(q.ped);
  for (const Officer& o : g_officers)
    letBe(o.ped);
  g_prisoners.clear();
  g_officers.clear();
  g_hasDoor = g_greeted = false;
  g_probe = -1;
  g_visit = 0;
  g_stillSince = g_nextAuto = g_nextOut = g_noneUntil = g_drivingSince = 0;
}

void reload()
{
  g_on = -1;
}
} // namespace booking
