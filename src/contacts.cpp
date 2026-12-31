// People you deal with: stops on foot, traffic stops, questioning, searches, citations, arrests and booking.
#include "api.h"
#include "arrestscene.h"
#include "booking.h"
#include "carlook.h"
#include "codefive.h"
#include "chargelist.h"
#include "escort.h"
#include "evidence.h"
#include "evidencepages.h"
#include "footage.h"
#include "meeting.h"
#include "witness.h"
#include "police.h"
#include "radio.h"
#include "hud.h"
#include "fleet.h"
#include "handsup.h"
#include "mimic.h"
#include "plates.h"
#include "pullover.h"
#include "safespot.h"
#include "runrules.h"
#include "seatrules.h"
#include "sobriety.h"

namespace transport
{
// (transport.cpp) TRUE while the unit that is coming can still be sent back: nobody is in its car yet.
bool canCancel();
void cancel();
}

namespace contacts
{
void orderSurrender(const Ped& p);

namespace
{
enum class Pull
{
  None,
  Pulling, // driving to the side of the road
  Parked
};

// What someone in custody does: follow you (and get in your car), walk at your side held by the arm,
// or stay put where you left them.
enum class Hold
{
  Follow,
  Drag,
  Stay
};

// A felony stop once the person is out: just out of the car (hands up a moment), walking back to you, holding
// where they are with hands up, or on their knees.
enum class Felony
{
  None,
  Out,
  WalkBack,
  Hold,
  Knees
};

struct Contact
{
  Ped ped;
  Hold hold = Hold::Follow;
  Vehicle placedIn;      // a car you put them in (not yours): they stay there
  double boardUntil = 0; // walking to a car door; seated directly after this
  double walkInUntil = 0; // walking to your car to get in the back (seated after this if they haven't)
  bool byArm = false;    // Drag: your hand is on their arm (escort.cpp), not only walking at your side
  double armUntil = 0;   // Drag: too far off for that when you asked: once they're beside you, until this time
  bool rising = false;   // on the ground, being got back on their feet (arrestscene::keepUp)
  bool told = false;     // you told them to follow or to wait, or they walk with you already: that stands
  double nextDrag = 0;   // when the drag walk is given again anyway (0: at once)
  double dragAt = 0;     // when it was last given
  float dragPace = 0.f;  // the pace it was given at
  float dragOff = 0.f;   // how far from the spot beside you they were then
  Role role = Role::Stopped;
  bool idChecked = false, searched = false, cuffed = false, breathTested = false, vehicleChecked = false;
  bool vehicleSearched = false, engineOff = false, greeted = false;
  bool dealt = false; // you've had to do with them yourself: stopped by you, or you've been with them
  double since = 0, nextTask = 0;
  double arrestUntil = 0; // you're cuffing them (arrestscene.cpp), until this time at the latest
  // Or you're taking the cuffs off (for good: you're letting them go), or patting them down.
  enum class Hands
  {
    None,
    CuffsOff,
    LetGo,
    Search,
    Test,  // the field sobriety test (sobriety.cpp)
    Breath,
    Swab   // a DNA sample
  } hands = Hands::None;
  double handsUntil = 0;
  double nextSway = 0;
  double testUntil = 0; // told to get out for the field test: it begins once they're out (until then at the latest)
  bool cited = false, quiet = false; // (LetGo)
  Vehicle vehicle;        // the car this person was pulled over in
  bool carLocked = false; // that car was locked behind them (a felony stop): unlocked when they're dealt with
  Vehicle leftCar;        // the car they left running from you: theirs to search and tow once they're in custody
  Vehicle seatCar;        // the car they were told to get in, and the seat (nobody else is sent to that one)
  int seatTo = -2;
  double highRiskAt = 0;  // when they gave up
  Pull pull = Pull::None;
  double pullUntil = 0, pullStarted = 0, nextHold = 0;
  Vector3 pullSpot{};
  // Sent on to a better place to stop: on the way there, since when, where from, how far it was, and until when being far
  // from you doesn't count as left behind.
  bool moving = false;
  double movedAt = 0, stoodAt = 0, awayOk = 0;
  Vector3 movedFrom{};
  float moveLeft = 0.f;
  std::string badPlace; // what's wrong with where they stopped ("" nothing), looked at once they're parked
  pullover::Job job;    // the place they pull in at and the way there (pullover.cpp)
  bool asking = false, askSafer = false; // a place is being looked for, to send them on to
  bool copying = false; // they do what your car does (mimic.cpp)
  // Someone who went along with the stop may still run for it later, once you step away (rolled at the stop).
  bool mayBolt = false;
  double boltAfter = 0;
  bool refusedOut = false; // refused the first order out of the car
  // What they've made up their mind to do instead of going along with it (runrules.h): since when, since when they've been
  // on their feet, not before; whether your gun, your units and your partner have had their say.
  runrules::Do plan = runrules::Do::Comply;
  double planMade = 0, planSince = 0, planAt = 0;
  bool planAimed = false, planUnits = false, planSeen = false;
  float runUsed = 0.f;  // how much of the odds for this stop is behind them
  int talked = 0;       // questions you've asked them
  double handsUpTill = 0, nextUnits = 0;
  // Told to put their hands up: they stay up until you say otherwise (someone who gave up: always). With their back to you
  // once they've walked back to you.
  bool handsHigh = false, back = false;
  double nextInHand = 0; // when their hands are looked at again: nothing new in them
  bool unitsSeen = false;
  // A suspect who gave up in a car after a chase: a high-risk stop, not a traffic stop (no 10-11, no plate run, your
  // partner covers them with a gun out).
  bool highRisk = false;
  Felony felony = Felony::None;
  double felonyUntil = 0; // the current felony step ends by this time (0: not started)
  // A Code 5 stop (codefive.cpp): since when everybody knows what came back for the plate and for their name (0: nothing yet);
  // whether you called it, or called it off; the officer of your backup who gives them their orders (none: you).
  double plateHeardAt = 0, nameHeardAt = 0;
  bool fiveSaid = false, fiveOff = false;
  Ped calledBy;
  bool turning = false;   // turned to face you last time (stand still next)
};
std::vector<Contact> g_list;
bool g_quietRelease = false; // the caller already said something (a warning)
int g_moveBlip = 0;          // on the car of a driver sent on
Ped g_moveBlipFor;
Vehicle g_lastVehicle;
Ped g_cachedTarget;
double g_targetAt = -1;
std::string g_citedFor;      // what the ticket you're handing over is for
double g_lastTalk = -1e9;
bool g_byVoice = false;      // a row of the person page run by what you said: the menu has nothing to do with it
double g_notebookUntil = 0; // you're writing in it until then

const char* const kCiteDriving[] = {"Speeding",           "Running a red light", "Reckless driving",
                                    "Failure to signal",  "Expired registration", "No insurance",
                                    "Driving without a license", "Broken tail light", "Illegal U-turn",
                                    "Using a phone while driving", "Seatbelt violation", "Tinted windows"};
const char* const kCiteFoot[] = {"Jaywalking",         "Public intoxication", "Disorderly conduct", "Littering",
                                 "Loitering",          "Trespassing",         "Noise complaint",    "Open container",
                                 "Public urination"};

Contact* find(const Ped& p)
{
  for (Contact& c : g_list)
    if (c.ped == p)
      return &c;
  return nullptr;
}

Contact& ensure(const Ped& p, Role role)
{
  if (Contact* c = find(p))
    return *c;
  Contact c;
  c.ped = p;
  c.role = role;
  c.since = core::now();
  g_list.push_back(c);
  return g_list.back();
}

// Their car goes back to the game, unlocked and with its signals off. Not the one you drive, and not one the tow truck
// is there for (the tow keeps it).
void letCarGo(const Contact& c)
{
  if (game::exists(c.vehicle))
  {
    if (c.carLocked)
      VEHICLE::SET_VEHICLE_DOORS_LOCKED(c.vehicle, 1);
    game::indicators(c.vehicle, false, false);
  }
  for (const Vehicle& v : {c.vehicle, c.leftCar})
    if (game::exists(v) && v != game::myVehicle() && v != duty::patrolCar() && v != tow::target())
      game::release(v);
}

void forget(const Ped& p)
{
  escort::letGo(p, "no longer yours");
  // Their car isn't kept for good (booked, handed over, let go...).
  for (const Contact& c : g_list)
    if (c.ped == p)
      letCarGo(c);
  g_list.erase(std::remove_if(g_list.begin(), g_list.end(),
                              [&](const Contact& c) {
                                return c.ped == p;
                              }),
               g_list.end());
}

bool usable(const Ped& p)
{
  return game::isPed(p) && !game::dead(p) && !game::isPlayer(p) && game::isHuman(p) && !game::isCop(p);
}

// A free seat for WHO: not one another prisoner is on their way to (two walking to your car were both sent to the
// first seat, as it is free until the first one sits in it).
// Only the two back seats, and only when the car has them: asked for a seat that isn't there, the game says it is free
// (a prisoner sat in the trunk of a two-seater).
int freeRearSeat(const Vehicle& v, const Ped& who)
{
  const int seats = game::passengerSeats(v);
  for (int s : {1, 2})
  {
    if (!seatrules::realSeat(seats, s))
      continue;
    bool taken = false;
    for (const Contact& c : g_list)
      taken = taken || (c.ped != who && c.seatCar == v && c.seatTo == s && (c.boardUntil != 0 || c.walkInUntil != 0));
    if (!taken && game::seatFree(v, s))
      return s;
  }
  return -2;
}

std::string placeIsBad(const Vehicle& v);
bool overLoudspeaker(const Ped& p);
bool canMove(const Ped& p, std::string* why);
void movingStep(Contact& c, double now, float d);
void moveBlip();
bool nerves(const Ped& p, runrules::Moment m);
bool reachFor(const Ped& p, runrules::Moment m);
bool handsOn(const Contact& c);
bool bookedAway(const Ped& p);

bool seatedIn(const Ped& p, const Vehicle& v)
{
  return game::exists(v) && game::inVehicle(p) && game::vehicleOf(p) == v;
}

Vehicle carOf(const Ped& p, const Contact* c)
{
  // In custody they may sit in yours or a transport car: theirs is the one they were stopped in or left.
  if (c && c->role == Role::Custody)
    return game::exists(c->vehicle) ? c->vehicle : Vehicle{};
  if (game::inVehicle(p))
    return game::vehicleOf(p);
  return c && game::exists(c->vehicle) ? c->vehicle : Vehicle{};
}

constexpr float kFootRange = 10.f; // metres from you
constexpr float kPickCone = 22.f;  // degrees off the camera's line to pick someone new
constexpr float kKeepCone = 40.f;  // ... and to keep the one you have
constexpr float kSwitchBy = 8.f;   // a new one must score this much better to take over

// From how far off you can tell someone something on foot: someone you hold at hands up hears you from where you'd have
// them walk back to you.
float reachOf(const Contact& c)
{
  return c.role == Role::Stopped && (c.highRisk || c.handsHigh) && !game::inVehicle(c.ped) ? 30.f : kFootRange;
}

// How well P sits in your view: degrees off the camera's line, plus a little for distance; lower is better.
// 1e9 when P is out of reach or outside CONE degrees (wider when P is right next to you).
float footScore(const Ped& p, float cone, bool los = true)
{
  if (!game::exists(p) || game::dead(p))
    return 1e9f;
  const float d = game::distTo(p);
  const Contact* c = find(p);
  if (d > (c ? reachOf(*c) : kFootRange))
    return 1e9f;
  const Vector3 cam = game::camPos(), fwd = game::camForward();
  Vector3 at = game::pos(p);
  at.z += 0.4f; // the chest, not the hips
  const float dx = at.x - cam.x, dy = at.y - cam.y, dz = at.z - cam.z;
  const float len = std::max(0.1f, std::sqrt(dx * dx + dy * dy + dz * dz));
  const float dot = std::max(-1.f, std::min(1.f, (dx * fwd.x + dy * fwd.y + dz * fwd.z) / len));
  const float angle = std::acos(dot) * 57.2958f;
  const float limit = d < 2.5f ? std::max(cone, 45.f) : cone;
  if (angle > limit)
    return 1e9f;
  float score = angle + std::min(d, kFootRange) * 1.5f;
  if (c)
    score -= 3.f; // someone you are dealing with wins a near tie
  if (los && !game::clearLos(game::me(), p))
    score += 25.f; // behind a wall or a car (a raycast: only for the few best placed)
  return score;
}

Ped computeTarget()
{
  const Ped self = game::me();
  const Entity aimed = game::aimedAt();
  if (game::isPed(aimed) && usable(aimed) && game::distTo(aimed) < 30.f && !bookedAway(aimed))
    return aimed;

  const Vector3 here = game::pos(self);
  const Vehicle mine = game::myVehicle();
  if (game::exists(mine))
  {
    const Vector3 fwd = game::offset(mine, 0.f, 1.f, 0.f);
    const float fx = fwd.x - here.x, fy = fwd.y - here.y;
    Ped best;
    float bestScore = 1e9f;
    for (const Vehicle& v : game::nearbyVehicles(35.f, 24))
    {
      const Ped d = game::driverOf(v);
      if (!usable(d))
        continue;
      const Vector3 at = game::pos(v);
      const float dx = at.x - here.x, dy = at.y - here.y;
      const float len = std::sqrt(dx * dx + dy * dy);
      if (len < 1.f)
        continue;
      const float ahead = (dx * fx + dy * fy) / len;
      if (ahead < 0.6f)
        continue;
      const float score = len * (2.f - ahead);
      if (score < bestScore)
        bestScore = score, best = d;
    }
    return best;
  }

  // On foot: whoever is nearest the middle of the screen (the camera's line), not the way your body faces.
  // People you are dealing with (stopped, suspects, in custody) count too, but only when you look at them.
  std::vector<Ped> pool;
  for (const Ped& p : game::nearbyPeds(kFootRange, 24))
    if (usable(p) && !bookedAway(p))
      pool.push_back(p);
  for (const Contact& c : g_list)
    if (game::exists(c.ped) && !game::dead(c.ped) && game::distTo(c.ped) < reachOf(c) &&
        std::find(pool.begin(), pool.end(), c.ped) == pool.end())
      pool.push_back(c.ped);
  // Placed by angle and distance first; the line-of-sight raycast only for the two best of those.
  std::vector<std::pair<float, Ped>> ranked;
  for (const Ped& p : pool)
  {
    const float s = footScore(p, kPickCone, false);
    if (s < 1e8f)
      ranked.push_back({s, p});
  }
  std::sort(ranked.begin(), ranked.end(),
            [](const std::pair<float, Ped>& a, const std::pair<float, Ped>& b) { return a.first < b.first; });
  Ped best;
  float bestScore = 1e9f;
  for (size_t i = 0; i < ranked.size() && i < 2; ++i)
  {
    const float s = footScore(ranked[i].second, kPickCone);
    if (s < bestScore)
      bestScore = s, best = ranked[i].second;
  }
  return best;
}

std::string statusOf(const Ped& p)
{
  const Contact* c = find(p);
  if (pursuit::involves(p))
    return "Fleeing";
  if (!c)
    return game::inVehicle(p) ? "Driving" : "Not stopped";
  if (c->role == Role::Custody)
    return seatedIn(p, g_lastVehicle) ? "In custody (in your car)" : "In custody";
  if (c->role == Role::Suspect)
    return "Suspect";
  if (c->highRisk)
    return game::inVehicle(p) ? "Code 5 stop: in the car" : "Code 5 stop: hands up";
  if (c->pull == Pull::Pulling)
    return c->copying ? "Copying your car" : c->moving ? "Driving on to a better place to stop" : "Pulling over";
  if (game::exists(c->vehicle))
    return game::inVehicle(p) ? "Pulled over" : "Out of the car";
  return "Stopped";
}

// Their Leonida driver license (or state ID when they have no license), with the details a real one carries:
// the same for the same person every time.
hud::IdCard leonidaCard(const Ped& p, const persona::Record& r)
{
  uint64_t s = core::mix64(core::mix64(p.a) ^ p.b ^ 0x1D0CA2D5ull);
  auto roll = [&](int n) {
    s = core::mix64(s + 0x9E3779B97F4A7C15ull);
    return int(s % uint64_t(n));
  };
  static const char* const kStreets[] = {"Ocean Dr", "Collins Ave", "Washington Ave", "Biscayne Blvd", "Flagler St",
                                         "Alton Rd", "Lincoln Rd", "Coral Way", "Calle Ocho", "Brickell Ave",
                                         "Bayshore Dr", "NW 7th St", "Palm Ave", "Mangrove Ln", "Starfish Way",
                                         "Hibiscus Ct", "Seaview Blvd", "Flamingo Dr", "Coconut Grove Ave", "Kelly Rd"};
  static const char* const kCities[] = {"VICE CITY", "VICE CITY", "VICE CITY", "VICE BEACH", "PORT GELLHORN",
                                        "HAMLET", "KELLY COUNTY", "AMBROSIA"};
  static const char* const kEyes[] = {"BRO", "BRO", "BRO", "BLU", "GRN", "HAZ", "BLK"};
  hud::IdCard c;
  c.first = r.first;
  c.last = r.last;
  for (char& ch : c.first)
    ch = char(std::toupper(static_cast<unsigned char>(ch)));
  for (char& ch : c.last)
    ch = char(std::toupper(static_cast<unsigned char>(ch)));
  const char initial = c.last.empty() ? 'X' : c.last[0];
  c.number = core::fmt("%c%03d-%03d-%02d-%03d-%d", initial, roll(1000), roll(1000), roll(100), roll(1000), roll(10));
  c.street = core::fmt("%d %s", 100 + roll(19800), kStreets[roll(20)]);
  const std::string city = kCities[roll(8)];
  c.city = core::fmt("%s, LN %05d", city.c_str(), 33100 + roll(900));
  for (char& ch : c.street)
    ch = char(std::toupper(static_cast<unsigned char>(ch)));
  c.dob = core::fmt("%02d/%02d/%04d", r.month, r.day, r.year);
  const int expYear = 2027 + roll(7);
  c.expires = core::fmt("%02d/%02d/%04d", r.month, r.day, expYear);
  c.issued = core::fmt("%02d/%02d/%04d", 1 + roll(12), 1 + roll(28), expYear - 8);
  constexpr uint64_t kIsPedMale = 0x8B7745B99260A055ull;
  const bool male = !game::has(kIsPedMale) || PED::IS_PED_MALE(p) != FALSE;
  c.sex = male ? "M" : "F";
  const int inches = male ? 64 + roll(12) : 60 + roll(10);
  c.height = core::fmt("%d'-%02d\"", inches / 12, inches % 12);
  c.eyes = kEyes[roll(7)];
  c.cls = r.license == "None" ? "ID" : "E";
  c.donor = roll(100) < 45;
  c.status = r.license;
  c.document = core::fmt("%c%02d%04d%06d", initial, roll(100), roll(10000), roll(1000000));
  c.safe = roll(100) < 60;
  SYSTEMTIME today{};
  GetLocalTime(&today);
  const int from = (r.year + 21) * 10000 + r.month * 100 + r.day, day = today.wYear * 10000 + today.wMonth * 100 + today.wDay;
  if (from > day)
    c.until21 = core::fmt("%02d/%02d/%04d", r.month, r.day, r.year + 21);
  return c;
}

// Metres from you: to the car's window for someone sitting in one.
float awayFrom(const Ped& p)
{
  return game::inVehicle(p) ? game::dist(game::pos(game::me()), game::pos(game::vehicleOf(p))) - 1.5f : game::distTo(p);
}

// Hands-on things (cuffs, a pat down, a breath test, their ID) need you on foot and at arm's length (at the car
// window for a driver). Orders (stop, hands up, out of the car) carry from further.
bool within(const Ped& p, float reach = 3.5f)
{
  if (game::inVehicle(game::me()))
  {
    core::notify("Get out of your car first.");
    return false;
  }
  if (awayFrom(p) > reach)
  {
    core::notify("Walk up to %s first.", persona::name(p).c_str());
    return false;
  }
  return true;
}

void talk()
{
  g_lastTalk = core::now();
}

// Something you want to say while you're still saying the last thing: it waits its turn. One at a time, and forgotten after
// 9 s (nothing you say keeps the next one waiting longer) or when you walk off.
constexpr double kWaits = 9.5;
struct Waiting
{
  Ped who;
  std::string what;
  std::function<void()> run;
  double until = 0;
  float reach = 0.f;
};
Waiting g_waiting;
Ped g_saidTo; // the last one of these said, and to whom: pressed twice, it isn't asked twice
std::string g_said;

// TRUE: not now, it's asked in a moment.
bool waits(const Ped& p, const std::string& what, std::function<void()> run)
{
  if (!radio::asking())
  {
    g_saidTo = p, g_said = what;
    return false;
  }
  if (!(g_saidTo == p && g_said == what))
    g_waiting = {p, what, std::move(run), core::now() + kWaits, std::max(6.f, awayFrom(p) + 3.f)};
  return true;
}

void waitingTick(double now)
{
  if (!radio::asking()) // said and heard: the same one again is a new one
    g_saidTo = Ped{}, g_said.clear();
  if (g_waiting.until == 0)
    return;
  const Ped p = g_waiting.who;
  const char* why = now > g_waiting.until ? "too long ago" : !game::exists(p) || game::dead(p) || pursuit::involves(p) ? "they're gone"
                    : game::inVehicle(game::me()) || awayFrom(p) > g_waiting.reach ? "you walked off" : "";
  if (!*why && radio::asking())
    return;
  const Waiting w = std::move(g_waiting);
  g_waiting = Waiting();
  core::log("asked while you were still talking: \"%s\" %s%s", w.what.c_str(), *why ? "forgotten: " : "now", why);
  if (!*why)
    w.run();
}

// Someone in a car you haven't stopped: rolling, they have to be pulled over first; standing still, this stops them
// where they are. (Asking a driver on the move for their ID used to count them as stopped while they drove on, and
// they couldn't be pulled over any more.) TRUE when they can be dealt with.
bool stoppedFirst(const Ped& p)
{
  if (!game::inVehicle(p))
    return true;
  const Contact* c = find(p);
  if (c && c->role != Role::Suspect)
    return true;
  if (game::speed(game::vehicleOf(p)) > 1.f)
  {
    core::notify("Pull %s over first.", persona::name(p).c_str());
    return false;
  }
  stop(p, false);
  Contact* now = find(p);
  if (now && now->pull == Pull::Pulling && game::exists(now->vehicle))
  {
    // Not on to a better place: you're at their window, and they'd drive off instead of answering.
    game::haltVehicle(now->vehicle, p);
    now->job = {};
    now->pull = Pull::Parked;
    now->nextHold = core::now() + 15.0;
    now->badPlace = placeIsBad(now->vehicle);
  }
  return now && now->role == Role::Stopped;
}

// Degrees between where P faces and the way to TARGET (0..180).
float offFacing(const Ped& p, const Entity& target)
{
  const Vector3 a = game::pos(p), b = game::pos(target);
  const float want = std::atan2(-(b.x - a.x), b.y - a.y) * 57.29578f;
  return std::fabs(std::fmod(want - game::heading(p) + 540.f, 360.f) - 180.f);
}

// Hands up, facing you, until you say otherwise (handsup.cpp looks whether they really are).
void raiseHands(Contact& c)
{
  c.handsHigh = true;
  c.back = false;
  handsup::keep(c.ped, false);
  handsup::face(c.ped);
}

// Hold where they are, hands up: with their back to you if that's how they were walking, else facing you. (TASK_HANDS_UP
// keeps them on the spot, so it is the "stand still" too; handsup.cpp sees to it that the hands stay up.)
void felonyStay(const Ped& p, bool quiet = false)
{
  Contact* c = find(p);
  if (!c || c->role != Role::Stopped || game::inVehicle(p))
    return;
  if (!quiet)
    talk();
  if (handsup::walking(p))
    handsup::stay(p);
  else if (!handsup::backTurned(p))
  {
    if (!handsup::raised(p)) // (cleared, hands that are up would come down first)
      game::clearTasks(p, false);
    raiseHands(*c);
  }
  c->back = handsup::backTurned(p);
  c->handsHigh = true;
  if (c->highRisk)
    c->felony = Felony::Hold;
  c->felonyUntil = 0;
  c->nextTask = core::now() + 1.0;
  if (!quiet)
    core::notify("\"Stop right there! Hands where I can see them!\"");
}

// Their hands may come down again: they turn to you, and wait as anyone you've stopped.
void handsDown(Contact& c, const char* why)
{
  if (!c.handsHigh || c.highRisk)
    return;
  c.handsHigh = c.back = false;
  handsup::end(c.ped, why, true);
  c.nextTask = core::now() + 2.0;
}

// Whatever is in their hand falls first. Then they turn their back to you, hands up, and walk backwards until they're a
// step or two from you, ready to be cuffed (handsup.cpp).
void walkBack(const Ped& p)
{
  Contact* c = find(p);
  if (!c || c->role != Role::Stopped || game::inVehicle(p) || handsOn(*c) || arrestscene::busy(p) || handsup::walking(p))
    return;
  disarm(p);
  c->handsHigh = true;
  c->testUntil = 0;
  c->calledBy = Ped{}; // (yours now)
  if (c->highRisk)
    c->felony = Felony::WalkBack;
  c->nextTask = core::now() + 0.5;
  talk();
  if (handsup::walk(p))
    core::notify("\"Turn around! Keep your hands up and walk backwards to me!\"");
  else
    core::notify("\"Walk towards me, slowly! Keep your hands up!\"");
}

// The same, to the officer who told them to get out: they give the order (codefive.cpp).
void walkBackTo(Contact& c)
{
  if (game::inVehicle(c.ped) || handsOn(c) || arrestscene::busy(c.ped) || handsup::walking(c.ped))
    return;
  const Ped p = c.ped, by = c.calledBy;
  disarm(p);
  c.handsHigh = true;
  c.felony = Felony::WalkBack;
  c.nextTask = core::now() + 0.5;
  handsup::walk(p, by);
}

// On their knees: TASK_COWER is the nearest the game has (TASK_PLAY_ANIM isn't there). Its arguments in this build
// are a guess (ped, ms, from whom, flags), so it is logged as an experiment; without it they hold with hands up.
// AGAIN: the tick giving it again (no order shouted, not logged twice).
void felonyKneel(const Ped& p, bool again = false)
{
  Contact* c = find(p);
  if (!c || game::inVehicle(p))
    return;
  constexpr uint64_t kTaskCower = 0x716F71EAC14E0161ull;
  if (!again)
  {
    talk();
    core::notify("\"Get down on your knees!\"");
  }
  if (!game::has(kTaskCower))
  {
    core::log("felony stop %s: no TASK_COWER, hands up instead", game::ref(p).c_str());
    return felonyStay(p, true);
  }
  handsup::end(p, "on their knees");
  c->back = false;
  game::clearTasks(p, false);
  TASK::TASK_COWER(p, -1, game::me(), 0);
  if (!again)
    core::log("felony stop %s: experiment TASK_COWER(ped, -1, you, 0) for 'on your knees'", game::ref(p).c_str());
  c->felony = Felony::Knees;
  c->felonyUntil = 0;
  c->nextTask = core::now() + 20.0;
}

void showId(const Ped& p, Contact& c)
{
  if (!within(p, 6.f))
  {
    c.idChecked = false;
    return;
  }
  const persona::Record r = persona::of(p);
  if (game::exists(c.vehicle) && r.license != "Valid")
    persona::conduct(p).licenseIssue = true;
  // You read the name off the ID and over the radio; dispatch runs it and answers a few seconds later.
  persona::identify(p);
  hud::idCard(leonidaCard(p, r), 10.0);
  const Ped who = p;
  auto result = [who, r] {
    if (game::exists(who))
    {
      persona::identify(who);
      records::addPerson(who);
    }
    // The result comes over the radio (the radio card shows it as it's said).
    core::log("id check %s: license %s, warrant %s", (r.first + " " + r.last).c_str(), r.license.c_str(),
              r.warrant.empty() ? "none" : r.warrant.c_str());
    std::string spoken = core::fmt("%s, %s %s comes back", radio::callsignSpoken().c_str(), r.first.c_str(), r.last.c_str());
    if (r.license == "None")
      spoken += " with no license on file,";
    else if (r.license == "Expired")
      spoken += " with an expired license,";
    else if (r.license == "Suspended")
      spoken += " with a suspended license,";
    if (r.warrant.empty())
      spoken += r.priorArrests ? " no wants, prior arrests on file." : " clear, no wants or warrants.";
    else
      spoken += " with an active warrant for " + r.warrant + ". Use caution.";
    radio::say(spoken);
    if (Contact* cc = find(who))
      cc->nameHeardAt = core::now() + 1.0 + double(spoken.size()) * 0.06;
    // Beside them, they hear it too. (Back at your car they don't.)
    if (!r.warrant.empty())
      radio::later(4.0, [who] {
        if (game::exists(who) && game::distTo(who) < 6.f)
          nerves(who, runrules::Moment::WarrantHeard);
      });
  };
  radio::call(core::fmt("can you run a name for me? %s %s.", r.first.c_str(), r.last.c_str()), [result] {
    radio::chirp();
    radio::later(core::randFloat(2.5f, 4.0f), result);
  });
  radio::later(1.5, [who] {
    nerves(who, runrules::Moment::NameRun);
  });
}

// What was found on them stays known, for a judge (their car may be towed by then). WHERE: as the evidence list says it.
void foundOn(const Ped& p, const std::vector<std::string>& things, const std::string& where)
{
  evidence::foundOn(p, things, where);
  std::vector<std::string>& found = persona::conduct(p).found;
  for (const std::string& t : things)
    if (std::find(found.begin(), found.end(), t) == found.end())
      found.push_back(t);
}

// You have your hands on them already.
bool handsOn(const Contact& c)
{
  return c.arrestUntil != 0 || c.hands != Contact::Hands::None || c.rising;
}

// You stop writing in your notebook. (Before your hands are needed: ended once its time was up, it ended the search, the
// test or the cuffing you had begun meanwhile.)
void notebookAway()
{
  if (g_notebookUntil == 0)
    return;
  g_notebookUntil = 0;
  if (!game::inVehicle(game::me())) // (you've got in since: it's away)
    game::clearTasks(game::me(), false);
}

// Your hands go to it (the scene has begun): nobody gives them anything else to do.
void setHands(Contact& c, Contact::Hands what, double most = 25.0)
{
  c.hands = what;
  c.handsUntil = core::now() + most;
  c.nextTask = c.handsUntil;
  notebookAway();
}

// What the pat down turned up.
void patDown(const Ped& p)
{
  const persona::Record r = persona::of(p);
  // A wallet or ID in their pockets tells you who they are.
  if (std::find(r.pockets.begin(), r.pockets.end(), std::string("Wallet")) != r.pockets.end())
    persona::identify(p);
  std::vector<std::string> lines;
  for (const std::string& s : r.pockets)
    lines.push_back("- " + s);
  if (r.contraband)
  {
    lines.push_back(r.armed ? "You found a weapon: grounds for an arrest." : "You found contraband: grounds for an arrest.");
    persona::conduct(p).contrabandFound = true;
    if (r.armed)
      persona::conduct(p).weaponFound = true;
    foundOn(p, r.pockets, "On them");
  }
  ui::toast("Pat down: " + persona::name(p), lines, 9.0);
}

void runVehicle(const Ped& p, Contact* c)
{
  const Vehicle v = carOf(p, c);
  if (!game::exists(v))
    return core::notify("There is no vehicle to run.");
  const persona::VehicleRecord r = persona::vehicle(v, p);
  persona::vehicleRead(v, p);
  if (c)
    c->vehicleChecked = true;
  if (r.stolen)
    persona::conduct(p).stolenVehicle = true;
  // The plate as you read it off the car; dispatch's answer comes over the radio.
  hud::PlateCard card = plates::card(v, r.registration == "Valid");
  const std::string plate = card.text;
  if (!plate.empty())
  {
    card.design = plates::designOf(v);
    hud::plateCard(card, 9.0);
  }
  const Ped who = p;
  const Vehicle car = v;
  auto result = [who, car, r, plate] {
    records::addVehicleRecord(r, car, plate);
    // (Whole sentences, and none that ends in a name before the others: a translation finds each on its own then.)
    std::string spoken = core::fmt(r.stolen ? "%s, be advised, that vehicle is reported stolen. Code 5 stop." : "%s, no stolen report on that vehicle.",
                                   radio::callsignSpoken().c_str());
    if (r.registration != "Valid")
      spoken += " Registration: " + r.registration + ".";
    if (r.insurance != "Insured")
      spoken += " No insurance on file.";
    spoken += " Registered to " + r.owner + ".";
    if (!r.ownerWanted.empty())
    {
      spoken += " Be advised, the registered owner is wanted: " + r.ownerWanted + ".";
      spoken += " Check who is driving.";
    }
    radio::say(spoken);
    if (Contact* cc = find(who)) // (a stolen car is the first thing it says, a wanted owner the last)
      cc->plateHeardAt = core::now() + (r.stolen ? 4.0 : 1.0 + double(spoken.size()) * 0.06);
  };
  radio::call(plate.empty() ? std::string("run a car for me. It has no plate on it.") : "run a plate for me. " + radio::phonetic(plate) + ".", [result] {
    radio::chirp();
    radio::later(core::randFloat(2.5f, 4.0f), result);
  });
}

// A car the plate reader read before you stopped it: its plate has been run, and what was wrong with it comes back up.
void plateKnown(const Ped& p, Contact& c)
{
  std::string status, about;
  bool flagged = false;
  if (!platereader::known(c.vehicle, &status, &about, &flagged))
    return;
  c.vehicleChecked = true;
  const persona::VehicleRecord r = persona::vehicle(c.vehicle, p); // (as it is now: a call may have made it a stolen one since)
  if (r.stolen)
    persona::conduct(p).stolenVehicle = true;
  records::addVehicleRecord(r, c.vehicle, plateOf(c.vehicle));
  c.plateHeardAt = core::now();
  if (r.stolen || flagged)
    core::notify("Plate reader: %s. %s", plateOf(c.vehicle).c_str(),
                 r.stolen ? ("Reported stolen. Registered to " + r.owner + ".").c_str() : about.c_str());
}

void searchVehicle(const Ped& p, Contact* c)
{
  const Vehicle v = carOf(p, c);
  if (!game::exists(v))
    return core::notify("There is no vehicle to search.");
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your car to search the vehicle.");
  if (game::dist(game::pos(game::me()), game::pos(v)) > 6.f)
    return core::notify("Walk up to the vehicle to search it.");
  if (!game::inVehicle(p) && nerves(p, runrules::Moment::Search))
    return;
  const persona::VehicleRecord r = persona::vehicle(v, p);
  if (c)
    c->vehicleSearched = true;
  std::vector<std::string> lines;
  if (r.trunk.empty())
    lines.push_back("Nothing of note.");
  for (const std::string& s : r.trunk)
    lines.push_back("- " + s);
  if (r.contraband)
  {
    lines.push_back("You found contraband in the vehicle.");
    persona::conduct(p).contrabandFound = true;
    foundOn(p, r.trunk, "In their car");
  }
  ui::toast("Vehicle search", lines, 9.0);
}

// They were driving when you stopped them.
bool wasDriving(const Ped& p, const Contact& c)
{
  return game::exists(c.vehicle) || persona::conduct(p).driver;
}

// The sample is taken.
void swabbed(const Ped& p)
{
  const bool compared = evidence::swab(p) > 0;
  core::notify(compared ? "DNA sample taken. The lab calls in a minute or two." : "DNA sample taken. The lab compares it with whatever you find.");
}

// What the breathalyzer says.
void breathResult(const Ped& p, Contact& c)
{
  const persona::Record r = persona::of(p);
  c.breathTested = true;
  const bool over = r.bac >= 0.08f;
  persona::conduct(p).breathUnder = !over;
  if (over && wasDriving(p, c)) // (their car may be towed by now)
    persona::conduct(p).dui = true;
  if (over)
    evidence::blew(p);
  ui::toast("Breathalyzer: " + r.first + " " + r.last,
            {core::fmt("BAC %.3f", r.bac), over ? "Over the legal limit (0.08)." : r.bac > 0.f ? "Under the limit." : "No alcohol."},
            8.0);
}

void breathTest(const Ped& p)
{
  if (!within(p, 4.f) || !stoppedFirst(p))
    return;
  Contact& c = ensure(p, Role::Stopped);
  if (handsOn(c))
    return;
  talk();
  radio::react(p, radio::Line::Breathalyzer);
  handsDown(c, "the breath test");
  // On their feet: you hold it up to them. Through a car's window, or with their hands cuffed, it's just held out to them.
  if ((c.role == Role::Stopped && !game::inVehicle(p) && !c.highRisk && sobriety::breath(p)) || sobriety::holdOut(p))
    return setHands(c, Contact::Hands::Breath, 45.0);
  breathResult(p, c);
}

// A swab of their cheek for the lab. They're in cuffs: you step up in front of them, whoever had them by the arm lets go
// for that moment.
void takeDna(const Ped& p)
{
  if (!evidence::canSwab(p))
    return core::notify("You have their DNA already, or they aren't yours to take it from.");
  Contact* c = find(p);
  if (!within(p, 4.f) || !c || handsOn(*c))
    return;
  if (game::armed(game::me()))
    return core::notify("Put your weapon away first: you need your hands for this.");
  if (escort::held(p) && !(escort::by(p) == game::me()))
    return core::notify("Another officer has %s by the arm.", persona::name(p).c_str());
  if (c->boardUntil != 0) // (held up on the way they'd be put in the seat the moment you're done)
    return core::notify("Let %s get in the car first.", persona::name(p).c_str());
  c->walkInUntil = 0; // (they start for your car again, with time to get there)
  talk();
  const bool arm = c->hold == Hold::Drag;
  escort::letGo(p, "swab");
  if (arm)
    c->byArm = false, c->armUntil = core::now() + 25.0; // (yours again once it's done, see tick)
  if (sobriety::swab(p))
    return setHands(*c, Contact::Hands::Swab, 30.0);
  swabbed(p);
}

// The field sobriety test's result, on their record.
void testResult(const Ped& p, Contact& c, const sobrietyrules::Clues& k)
{
  using sobrietyrules::Result;
  const Result is = sobrietyrules::verdict(k);
  persona::Conduct& cd = persona::conduct(p);
  const bool driving = wasDriving(p, c);
  cd.fieldTest = is;
  cd.failedDriving = is == Result::Failed && driving;
  std::vector<std::string> lines = {core::fmt("Eyes: %d of %d clues", k.eyes, sobrietyrules::kEyesMost)};
  lines.push_back(k.walked ? core::fmt("Walk and turn: %d of %d clues", k.walk, sobrietyrules::kWalkMost)
                           : std::string("Walk and turn: no room for it here"));
  lines.push_back(core::fmt("One-leg stand: %d of %d clues", k.leg, sobrietyrules::kLegMost));
  lines.push_back(is == Result::Passed    ? "Passed. They seem sober."
                  : is == Result::Unclear ? "Not clear. A breathalyzer would settle it."
                  : driving               ? "Failed: enough to arrest them for DUI."
                                          : "Failed. They're drunk, but they weren't driving.");
  ui::toast("Field sobriety test: " + persona::name(p), lines, 11.0);
  core::log("sobriety %s: eyes %d, walk %d%s, one leg %d: %s (BAC %.3f, driving %d)", game::ref(p).c_str(), k.eyes, k.walk,
            k.walked ? "" : " (not done)", k.leg, is == Result::Passed ? "passed" : is == Result::Unclear ? "unclear" : "failed",
            persona::of(p).bac, driving ? 1 : 0);
}

// They're out of their car and you're with them: you ask, they agree or they don't, and it begins.
void beginTest(const Ped& p)
{
  talk();
  radio::youSay("I'd like you to do a few tests for me, to see if you're okay to drive.", [p] {
    Contact* c = find(p);
    if (!c || c->role != Role::Stopped || handsOn(*c) || !game::exists(p) || game::dead(p) || game::inVehicle(p))
      return;
    const persona::Record r = persona::of(p);
    if (sobriety::refuses(p))
    {
      static const char* const kNo[] = {"No. I'm not doing any tests.", "I know my rights. I don't have to do that.",
                                        "Not without my lawyer.", "I'm not doing your circus tricks."};
      radio::pedSay(p, kNo[core::randInt(0, 3)], true);
      persona::conduct(p).fieldTest = sobrietyrules::Result::Refused;
      ui::toast("Field sobriety test: " + persona::name(p), {"They refuse to do it.", "A breathalyzer still tells you."}, 8.0);
      core::log("sobriety %s: refused (attitude %d, BAC %.3f)", game::ref(p).c_str(), r.attitude, r.bac);
      return;
    }
    static const char* const kYes[] = {"Sure, whatever you need.", "Okay. I haven't had anything.", "Fine by me."};
    static const char* const kNervous[] = {"Um... okay. What do I have to do?", "I only had one, I swear. Okay.", "Okay... I'm a bit clumsy, just so you know."};
    static const char* const kHostile[] = {"Seriously? Fine.", "This is ridiculous. Go on, then.", "Whatever gets me out of here."};
    radio::pedSay(p, r.attitude >= 2 ? kHostile[core::randInt(0, 2)] : r.attitude == 1 ? kNervous[core::randInt(0, 2)] : kYes[core::randInt(0, 2)], true);
    handsDown(*c, "the field test");
    if (sobriety::start(p, c->vehicle))
      setHands(*c, Contact::Hands::Test, 240.0);
    else
      testResult(p, *c, sobriety::clues(p)); // (it can't be shown here)
  });
}

void orderOut(const Ped& p);
void fieldTest(const Ped& p)
{
  if (!within(p, 5.f) || !stoppedFirst(p) || waits(p, "Field sobriety test", [p] { fieldTest(p); }))
    return;
  Contact& c = ensure(p, Role::Stopped);
  if (c.role == Role::Suspect)
    c.role = Role::Stopped;
  if (handsOn(c) || c.role != Role::Stopped)
    return;
  if (persona::conduct(p).fieldTest == sobrietyrules::Result::Refused)
    return core::notify("%s won't do the field test. A breathalyzer still tells you.", persona::name(p).c_str());
  if (!game::inVehicle(p))
    return beginTest(p);
  orderOut(p);
  c.testUntil = core::now() + 40.0; // (once they're out and you're beside them)
}

// Told to get out for it: they're on their feet, and you're there.
void testWaiting(Contact& c, double now)
{
  if (now >= c.testUntil || c.role != Role::Stopped || c.highRisk)
  {
    core::log("sobriety %s: not begun: %s", game::ref(c.ped).c_str(), now >= c.testUntil ? "they didn't get out, or you weren't near" : "something else came up");
    c.testUntil = 0;
    return;
  }
  if (game::inVehicle(c.ped) || handsOn(c) || game::speed(c.ped) > 0.6f || game::distTo(c.ped) > 5.f || game::inVehicle(game::me()) ||
      radio::asking() || now < c.nextTask)
    return;
  c.testUntil = 0;
  beginTest(c.ped);
}

void searchPerson(const Ped& p)
{
  if (!within(p))
    return;
  Contact& c = ensure(p, Role::Stopped);
  if (handsOn(c) || reachFor(p, runrules::Moment::Search))
    return;
  talk();
  radio::react(p, radio::Line::PatDown);
  if (arrestscene::search(game::me(), p))
    return setHands(c, Contact::Hands::Search); // (what you find: once you're done)
  c.searched = true;
  patDown(p);
}

// You ask it out loud, and only then do they answer (and does what they said count).
void ask(const Ped& p, const questions::Question& q)
{
  if (waits(p, q.text, [p, q] { ask(p, q); }))
    return;
  talk();
  if (Contact* tc = find(p))
    ++tc->talked;
  bool changed = false;
  const std::string said = questions::deliver(p, q, &changed);
  core::log("question to %s: %s -> %s%s", persona::realName(p).c_str(), q.text.c_str(), said.c_str(),
            changed ? " (story changed)" : "");
  auto answered = [p, q, said, changed] {
    if (!game::exists(p) || game::dead(p))
      return;
    talk();
    std::vector<std::string> notes;
    if (changed)
      notes.push_back("(That's not what they said before.)");
    if (q.fact >= 0)
      for (const std::string& n : cases::heard(p, q.fact))
        notes.push_back(n);
    // A question about the call can change what they do next.
    if (q.topic >= 0)
    {
      const std::string after = callouts::questioned(p, q.topic);
      if (!after.empty())
        notes.push_back(after);
    }
    hud::dialogue(persona::name(p), persona::of(p).attitude, said, q.text, notes);
  };
  // The answer waits behind your question (its speech is fetched while you're talking).
  radio::youSay(q.text, answered);
  radio::pedSay(p, said, true); // the game has no lines for answers: always spoken
}

// You write in your notebook for a few seconds (on foot only).
void writeNotes(double seconds)
{
  const Ped self = game::me();
  if (game::inVehicle(self) || escort::busy(self)) // (your hand is on someone's arm)
    return;
  game::scenario(self, game::scene::kNotebook);
  g_notebookUntil = core::now() + seconds;
}

// ---- Booked at the station: they walk in ----
// (With an officer who comes out for them, booking.cpp. This is the way without one.)
// Someone booked used to vanish from your back seat (or from beside you) the moment you booked them. They now get
// out of your car and walk to the station's booking point, cuffed, and are taken out of the world once you can't see
// them (or two minutes later, standing at the door). The paperwork is done at once, as before.
// lpdfr.ini booking_walk_in = 0: taken away at once, as before.
struct Booked
{
  Ped ped;
  Vector3 to{};
  bool hasTo = false;
  double since = 0, nextTask = 0, arrivedAt = 0;
};
std::vector<Booked> g_booked;

// Booked, and on their way to jail or into the station: not yours anymore, and nobody to stop and arrest all over again.
// (A transport car books them as it pulls away, with you standing next to it.)
bool bookedAway(const Ped& p)
{
  return !inCustody(p) && (transport::carrying(p) || booking::has(p) ||
                           std::any_of(g_booked.begin(), g_booked.end(), [&](const Booked& b) { return b.ped == p; }));
}

bool bookingWalkIn()
{
  static int on = -1;
  if (on < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    on = ini.geti("booking_walk_in", 1) != 0 ? 1 : 0;
  }
  return on == 1;
}

void bookedTick(double now)
{
  for (size_t i = 0; i < g_booked.size();)
  {
    Booked& b = g_booked[i];
    const bool there = game::exists(b.ped) && b.hasTo && game::dist2d(game::pos(b.ped), b.to) < 4.f;
    if (there && b.arrivedAt == 0)
      b.arrivedAt = now;
    // Gone: out of your view (after a few seconds, so the one in your back seat gets out first), 20 s after reaching
    // the door, or two minutes after booking wherever they are.
    const bool gone = !game::exists(b.ped) || game::dead(b.ped) || (now - b.since > 4.0 && !game::inSight(b.ped)) ||
                      (b.arrivedAt != 0 && now - b.arrivedAt > 20.0) || now - b.since > 120.0;
    if (gone)
    {
      core::log("booking: %s %s after %.0f s", game::ref(b.ped).c_str(),
                !game::exists(b.ped) ? "is gone" : b.arrivedAt != 0 ? "walked to the booking point: taken inside"
                                                                    : "taken inside out of your sight",
                now - b.since);
      game::unclaim(b.ped);
      if (game::exists(b.ped) && !game::dead(b.ped))
        game::removePed(b.ped);
      else if (game::exists(b.ped))
        game::release(b.ped);
      g_booked.erase(g_booked.begin() + long(i));
      continue;
    }
    if (now >= b.nextTask)
    {
      b.nextTask = now + 4.0;
      if (game::inVehicle(b.ped))
        game::leaveVehicle(b.ped);
      else if (!there && !(b.hasTo && game::moveTo(b.ped, b.to, 1.f)))
        game::wander(b.ped);
    }
    ++i;
  }
}

// Someone booked goes in alone: walks to the booking point, or is gone at once where you can't see it.
void walkIn(const Ped& p)
{
  Ped copy = p;
  if (bookingWalkIn() && game::exists(copy) && !game::dead(copy) && (game::inSight(copy) || game::inVehicle(copy)))
  {
    Booked b;
    b.ped = copy;
    b.hasTo = duty::bookingPoint(&b.to, nullptr);
    b.since = core::now();
    game::claim(copy);
    game::ignoreWorld(copy, true);
    game::clearTasks(copy, false);
    g_booked.push_back(b);
    core::log("booking: %s walks in (%.0f m to the booking point)", game::ref(copy).c_str(),
              b.hasTo ? game::dist2d(game::pos(copy), b.to) : -1.f);
  }
  else
  {
    game::unclaim(copy);
    game::removePed(copy);
  }
}

// The arrest goes on file; they're no longer yours.
void paperwork(const Ped& p)
{
  persona::identify(p); // fingerprinted at booking
  radio::react(p, radio::Line::Booked);
  const std::string who = persona::name(p);
  const std::vector<std::string> list = persona::charges(p);
  court::file(who, list, persona::of(p).priorArrests, persona::proof(p), persona::conduct(p).filmed, evidence::handIn(p));
  ui::toast("Booked: " + who, chargelist::brief(list, 7), 10.0);
  criminals::booked(p, list);
  career::booked(list, who);
  core::log("booked %s: %d charge(s)", who.c_str(), int(list.size()));
  {
    std::string charges;
    for (const std::string& ch : list)
      charges += (charges.empty() ? "" : ",") + api::json(ch);
    api::emit("lpdfr.ped.booked", core::fmt("{\"name\":%s,\"charges\":[%s],\"how\":\"station\"}",
                                            api::json(who).c_str(), charges.c_str()));
  }
  forget(p);
  persona::forget(p);
  duty::countArrest();
  radio::say(core::fmt("%s, copy, %s booked at %s.", radio::callsignSpoken().c_str(), who.c_str(),
                       duty::shortName(duty::stationName()).c_str()));
}

void book(const Ped& p)
{
  const Ped copy = p;
  paperwork(copy);
  if (!booking::hand(copy))
    walkIn(copy);
}

// Would this driver rather run than pull over? A warrant, a stolen car, drugs or drink make it likelier.
bool wantsToRun(const Ped& p)
{
  const persona::Record r = persona::of(p);
  // Most people pull over and stay put, even with something to hide.
  int pct = game::inVehicle(p) ? 2 : 0;
  if (!r.warrant.empty())
    pct += game::inVehicle(p) ? 18 : 12;
  if (game::inVehicle(p) && persona::vehicle(game::vehicleOf(p), p).stolen)
    pct += 25;
  if (r.contraband)
    pct += 7;
  if (r.bac >= 0.08f && game::inVehicle(p))
    pct += 6;
  if (game::inVehicle(p) && (r.license == "Suspended" || r.license == "None"))
    pct += 4;
  if (r.attitude == 2)
    pct = pct * 5 / 4;
  return core::randInt(0, 99) < std::min(pct, 45);
}

// The menu goes, and you see what you started. (On the MDT: only back to the page you came from.)
void leaveMenu(int pages)
{
  if (g_byVoice || !ui::isOpen())
    return;
  if (ui::menuUp())
    return ui::close();
  while (pages-- > 0)
    ui::pop();
}

// What your checks turned up that a ticket can be for.
std::vector<std::string> citable(const Ped& p)
{
  std::vector<std::string> out;
  const Contact* c = find(p);
  if (!c)
    return out;
  std::string why;
  if (cases::grounds(p, &why) > 0 && !cases::charge(p).empty())
    out.push_back(cases::charge(p)); // what you found out they did
  const persona::Conduct& cd = persona::conduct(p);
  const Vehicle car = carOf(p, c);
  if (game::exists(car))
  {
    if (c->idChecked && cd.licenseIssue)
      out.push_back("Driving without a license");
    if (c->vehicleChecked)
    {
      const persona::VehicleRecord v = persona::vehicle(car, p);
      if (v.registration != "Valid")
        out.push_back(v.registration == "Expired" ? "Expired registration" : "Unregistered vehicle");
      if (v.insurance != "Insured")
        out.push_back("No insurance");
    }
  }
  else if (cd.fieldTest == sobrietyrules::Result::Failed || (c->breathTested && persona::of(p).bac >= 0.08f))
    out.push_back("Public intoxication");
  return out;
}

void cite(const Ped& p, const std::string& reason)
{
  talk();
  writeNotes(5.0);
  core::log("citation %s: %s", game::ref(p).c_str(), reason.c_str());
  g_citedFor = reason;
  release(p, true);
  g_citedFor.clear();
  leaveMenu(2);
}

void openCitation(const Ped& p)
{
  const bool driving = game::inVehicle(p) || (find(p) && game::exists(find(p)->vehicle));
  ui::push({"Write a citation", [p, driving](ui::Items& items) {
              // (Gone, running or under arrest since you opened this: nobody to hand it to.)
              const Contact* c = find(p);
              if (!c || c->role != Role::Stopped || !game::exists(p) || game::dead(p) || pursuit::involves(p))
              {
                items.push_back(ui::info("They aren't with you anymore", [] { return std::string(); }));
                return;
              }
              // What came up first, then everything else.
              std::vector<std::string> reasons = citable(p);
              const size_t known = reasons.size();
              auto more = [&](const char* r) {
                if (std::find(reasons.begin(), reasons.end(), r) == reasons.end())
                  reasons.push_back(r);
              };
              if (driving)
                for (const char* r : kCiteDriving)
                  more(r);
              else
                for (const char* r : kCiteFoot)
                  more(r);
              for (size_t i = 0; i < reasons.size(); ++i)
              {
                const std::string reason = reasons[i];
                items.push_back(ui::colored(ui::action(reason, "Write the ticket and let the person go.", [p, reason] { cite(p, reason); }),
                                            i < known ? ui::kAmber : 0u));
              }
            }});
}

void openQuestions(const Ped& p)
{
  ui::push({"Questions", [p](ui::Items& items) {
              if (!game::exists(p) || game::dead(p))
                return;
              const Contact* c = find(p);
              const bool custody = c && c->role == Role::Custody;
              const bool stopped = c && c->role == Role::Stopped;
              for (const questions::Question& q : questions::forPed(p, stopped, custody, carOf(p, c)))
                items.push_back(ui::colored(ui::action(q.text, "Ask and hear the answer.", [p, q] { ask(p, q); }), q.asked ? ui::kGrey : 0u));
            }});
}

void addCharge(const Ped& p, const std::string& charge)
{
  std::vector<std::string>& mine = persona::conduct(p).added;
  if (chargelist::on(persona::charges(p), charge))
    return;
  if (mine.size() >= chargelist::kMost)
    return core::notify("%d added charges is the most for one person. Take one off first.", int(chargelist::kMost));
  mine.push_back(charge);
  core::log("charges: you added \"%s\" to %s (%s)", charge.c_str(), game::ref(p).c_str(), persona::name(p).c_str());
}

void dropCharge(const Ped& p, const std::string& charge)
{
  std::vector<std::string>& mine = persona::conduct(p).added;
  const auto it = std::find(mine.begin(), mine.end(), charge);
  if (it == mine.end())
    return;
  mine.erase(it);
  core::log("charges: you took \"%s\" off %s (%s)", charge.c_str(), game::ref(p).c_str(), persona::name(p).c_str());
}

// Not once they're gone, dead or let go (a page can still be open then).
bool chargeable(const Ped& p, ui::Items& items)
{
  if (game::exists(p) && !game::dead(p) && find(p))
    return true;
  items.push_back(ui::info("They aren't with you anymore", [] { return std::string(); }));
  return false;
}

// What's on file as far as you know: a warrant only once you've run their name. With yours, or without.
std::vector<std::string> knownCharges(const Ped& p, bool yours = true)
{
  std::vector<std::string> list = persona::filed(p);
  const Contact* c = find(p);
  if (!list.empty() && !(c && c->idChecked) && list.front().rfind("Outstanding warrant", 0) == 0)
    list.erase(list.begin());
  if (yours)
    chargelist::join(list, persona::conduct(p).added);
  return list;
}

// What there is to see here and now that would back a charge up: who they hurt, that they were driving, what the call
// was about. Kept, for when they're booked.
void noteEvidence(const Ped& p)
{
  persona::Conduct& c = persona::conduct(p);
  c.driver = c.driver || game::exists(carOf(p, find(p)));
  const std::string call = callouts::chargeFor(callouts::reasonFor(p));
  if (!call.empty())
    c.call = call;
  const Contact* who = find(p);
  const Vehicle car = who ? who->vehicle : Vehicle{};
  auto by = [&](const Ped& v) { return game::damagedBy(v, p) || (game::exists(car) && game::damagedBy(v, car)); };
  const bool before[] = {c.hurtSomeone, c.killedSomeone, c.hurtOfficer};
  std::vector<Ped> people = game::casualties(game::pos(p), 300.f);
  for (const Ped& v : game::nearbyPeds(60.f, 48))
    if (std::find(people.begin(), people.end(), v) == people.end())
      people.push_back(v);
  people.push_back(game::me());
  for (const Ped& v : people)
  {
    if (v == p || !game::exists(v) || !game::isHuman(v) || !by(v))
      continue;
    (game::dead(v) ? c.killedSomeone : c.hurtSomeone) = true;
    c.hurtOfficer = c.hurtOfficer || v == game::me() || game::isCop(v);
  }
  if (c.hurtSomeone != before[0] || c.killedSomeone != before[1] || c.hurtOfficer != before[2])
    core::log("charges: %s hurt someone here: hurt %d, killed %d, an officer %d", game::ref(p).c_str(), int(c.hurtSomeone),
              int(c.killedSomeone), int(c.hurtOfficer));
  evidence::look(p);
}

// How a charge of yours would do in front of a judge (career mode only): what the menu says about it.
struct Backing
{
  chargelist::Proof proof;
  std::string says;
  uint32_t color;
  std::string level; // "Fair" ("": nobody weighs it)
};
std::string wouldHelp(const std::vector<std::string>& what)
{
  std::string list;
  for (const std::string& s : what)
  {
    std::string one = s;
    one[0] = char(std::tolower(static_cast<unsigned char>(one[0])));
    list += (list.empty() ? "" : ", ") + one;
  }
  return list.empty() ? list : " " + core::fmt("What would help: %s.", list.c_str());
}
Backing backing(const Ped& p, const std::string& charge, unsigned known)
{
  if (evidence::on())
  {
    using evidencerules::Level;
    const evidence::Weighed w = evidence::weighedAs(p, charge);
    const Level level = evidencerules::level(w.strength);
    const std::string help = wouldHelp(w.missing), name = level == Level::Nothing ? std::string() : evidencerules::levelName(level);
    if (w.nothing || level == Level::Nothing)
      return {chargelist::Proof::None, " You have nothing to back it up: a judge will throw it out, and may report you." + help, ui::kRed, name};
    if (level == Level::Thin)
      return {chargelist::Proof::Word, " There's too little to back it up: a judge will probably throw it out." + help, ui::kAmber, name};
    if (level == Level::Fair)
      return {chargelist::Proof::Word, " There's something to back it up, but a judge may still throw it out." + help, ui::kAmber, name};
    return {chargelist::Proof::Sure, " What you have on them backs it up.", ui::kGreen, name};
  }
  switch (career::enabled() ? chargelist::proof(charge, known) : chargelist::Proof::Sure)
  {
  case chargelist::Proof::Word:
    return {chargelist::Proof::Word, " It's only your word: a judge may throw it out.", ui::kAmber, ""};
  case chargelist::Proof::None:
    return {chargelist::Proof::None, " You have nothing to back it up: a judge will throw it out, and may report you.", ui::kRed, ""};
  default:
    return {chargelist::Proof::Sure, career::enabled() ? " What you have on them backs it up." : "", ui::kGreen, ""};
  }
}

void openChargeGroup(const Ped& p, const chargelist::Group& group)
{
  ui::push({group.name, [p, &group](ui::Items& items) {
              if (!chargeable(p, items))
                return;
              const std::vector<std::string> list = persona::charges(p);
              const std::vector<std::string>& mine = persona::conduct(p).added;
              const unsigned known = persona::against(p, knownCharges(p, false));
              for (const chargelist::Charge& one : group.charges)
              {
                const std::string charge = one.name;
                const Backing back = backing(p, charge, known);
                const bool added = std::find(mine.begin(), mine.end(), charge) != mine.end();
                if (!added && chargelist::on(list, charge))
                {
                  items.push_back(ui::info(charge, [] { return std::string("On file"); }, "Already on file from what happened."));
                  continue;
                }
                ui::Item it = ui::action(charge,
                                         std::string(added ? "Select it again to take it off." : "Add it to what they're booked for.") +
                                             back.says,
                                         [p, charge, added] { added ? dropCharge(p, charge) : addCharge(p, charge); });
                if (added)
                {
                  it.value = [] { return std::string("Added"); };
                  it.color = back.color;
                }
                else if (!back.level.empty())
                  it.value = [level = back.level] { return level; };
                items.push_back(it);
              }
            }});
}

// What they'll be booked for, and what you add to it. Yours can be taken off again; what happened stays.
void openCharges(const Ped& p)
{
  if (game::exists(p) && !game::dead(p) && find(p))
    noteEvidence(p);
  ui::push({"Charges", [p](ui::Items& items) {
              if (!chargeable(p, items))
                return;
              const std::vector<std::string>& mine = persona::conduct(p).added;
              items.push_back(ui::section(inCustody(p) ? "To be booked for" : "If you arrest them"));
              const std::vector<std::string> list = knownCharges(p);
              const Contact* who = find(p);
              const unsigned known = persona::against(p, knownCharges(p, false));
              if (list.empty())
                items.push_back(ui::info("Nothing on file", [] { return std::string(); },
                                         who && who->idChecked
                                             ? "Booked like this, they're released at the station. Add a charge below."
                                             : "You haven't run their name for warrants yet. You can add a charge below."));
              else
                for (const std::string& c : list)
                  if (std::find(mine.begin(), mine.end(), c) != mine.end())
                  {
                    const Backing back = backing(p, c, known);
                    ui::Item it = ui::action(c, std::string("You added this. Select it to take it off.") + back.says,
                                             [p, c] { dropCharge(p, c); });
                    it.value = [level = back.level] { return level.empty() ? std::string("Added") : level; };
                    it.color = back.color;
                    items.push_back(it);
                  }
                  else
                  {
                    const Backing back = evidence::on() ? backing(p, c, known) : Backing{};
                    items.push_back(ui::colored(ui::info(c, [level = back.level] { return level; }, "On file from what happened." + back.says),
                                                evidence::on() && back.color != ui::kGreen ? back.color : 0u));
                  }
              items.push_back(ui::section("Add a charge"));
              for (const chargelist::Group& g : chargelist::groups())
                items.push_back(ui::link(g.name, g.what, [p, &g] { openChargeGroup(p, g); }));
            }});
}
}

namespace
{
// A police car: one the game knows as such, yours, or one LPDFR built (plain cars to the game). Not its ambulances and
// tow trucks.
bool forPrisoners(const Vehicle& v)
{
  constexpr uint64_t kLawVehicle = 0x1A222320871FDED3ull; // _IS_LAW_ENFORCEMENT_VEHICLE
  if (!game::exists(v) || game::dead(v) || !carlook::road(v))
    return false;
  if (v == duty::patrolCar() || (game::has(kLawVehicle) && (vh::invoke<uint64_t>(kLawVehicle, v) & 0xFF)))
    return true;
  const uint64_t m = game::model(v);
  return fleet::madeHere(v) && m != fleet::ambulance().key && m != fleet::towTruck().key && m != fleet::helicopter().key;
}

// The car to put someone in: the police car you're standing next to (or sitting in). FULL: it has no back seat free.
Vehicle vehicleFor(const Ped& p, bool* full = nullptr)
{
  const Vector3 me = game::pos(game::me()), they = game::pos(p);
  std::vector<Vehicle> near_ = game::nearbyVehicles(14.f, 24);
  if (const Vehicle in = game::myVehicle(); game::exists(in) && std::find(near_.begin(), near_.end(), in) == near_.end())
    near_.push_back(in);
  std::vector<seatrules::Car> all;
  for (const Vehicle& v : near_)
  {
    seatrules::Car c;
    const Vector3 at = game::pos(v);
    c.police = std::fabs(at.z - me.z) < 3.f && forPrisoners(v);
    if (c.police)
    {
      const pullrules::Size z = pullover::sizeOf(v);
      roomrules::Box b;
      b.x = at.x, b.y = at.y, b.heading = game::heading(v), b.half = z.half, b.wide = z.wide;
      const Ped d = game::driverOf(v);
      c.driven = game::exists(d) && !game::isPlayer(d);
      c.seats = game::passengerSeats(v);
      const int seat = freeRearSeat(v, p); // (not one another prisoner is on their way to)
      c.free1 = seat == 1, c.free2 = seat == 2;
      c.fromYou = roomrules::away(b, me.x, me.y);
      c.fromThem = game::dist2d(at, they);
    }
    all.push_back(c);
  }
  const int best = seatrules::choose(all, full);
  return best < 0 ? Vehicle{} : near_[size_t(best)];
}

void putIn(const Ped& p)
{
  Contact* c = find(p);
  if (!c)
    return;
  bool full = false;
  const Vehicle v = vehicleFor(p, &full);
  const int seat = game::exists(v) ? freeRearSeat(v, p) : -2;
  if (seat < 0)
  {
    if (full)
      core::notify("There's no free back seat in the police car next to you.");
    else
      core::notify("Stand next to a police car to put %s in the back.", persona::name(p).c_str());
    return;
  }
  core::log("custody %s: told to get in the police car %.1f m from you, %.1f m from them (%s, %d passenger seat(s)), seat %d", game::ref(p).c_str(),
            game::distTo(v), game::dist2d(game::pos(v), game::pos(p)), carlook::describe(v).c_str(), game::passengerSeats(v), seat);
  c->hold = Hold::Follow;
  c->placedIn = v;
  c->walkInUntil = 0;
  c->seatCar = v;
  c->seatTo = seat;
  c->told = true;
  c->byArm = false;
  escort::letGo(p, "into the vehicle");
  game::clearTasks(p, false);
  if (game::enterVehicle(p, v, seat, 1.f))
    c->boardUntil = core::now() + 7.0 + double(game::dist2d(game::pos(v), game::pos(p)));
  else
    game::seatIn(p, v, seat);
  c->nextTask = std::max(core::now() + 7.0, c->boardUntil) + 1.0;
}

void takeOut(const Ped& p)
{
  Contact* c = find(p);
  game::leaveVehicle(p);
  if (c)
  {
    c->placedIn = Vehicle{};
    c->boardUntil = c->walkInUntil = 0;
    c->hold = Hold::Stay;
    c->told = true;
    c->nextTask = core::now() + 3.0;
  }
}

void setHold(const Ped& p, Hold h)
{
  Contact* c = find(p);
  if (!c)
    return;
  // By the arm means at arm's length (picked from the custody list they used to be put beside you from anywhere).
  if (h == Hold::Drag && !within(p))
    return;
  c->hold = h;
  c->told = true;
  c->walkInUntil = 0;
  c->boardUntil = 0; // (on their way to a car: not any more. Taken by the arm they were still put in it seconds later.)
  if (!game::inVehicle(p))
    c->placedIn = Vehicle{};
  c->nextDrag = 0;
  c->nextTask = core::now();
  const std::string n = persona::name(p);
  c->byArm = h == Hold::Drag && escort::take(game::me(), p);
  c->armUntil = h == Hold::Drag && !c->byArm ? core::now() + 10.0 : 0;
  if (h != Hold::Drag)
    escort::letGo(p);
  if (h == Hold::Stay)
  {
    game::clearTasks(p, false);
    game::standStill(p, -1);
    core::notify("%s waits here.", n.c_str());
  }
  else if (h == Hold::Follow)
    core::notify("%s follows you.", n.c_str());
}

void cuffsOff(Contact& c)
{
  if (game::cuffed(c.ped))
    game::uncuff(c.ped);
  game::showCuffs(c.ped, false);
  c.cuffed = false;
}

// They're no longer in custody, but still detained.
void uncuffed(Contact& c)
{
  cuffsOff(c);
  c.role = Role::Stopped;
  c.hold = Hold::Follow;
  c.placedIn = Vehicle{};
  c.nextTask = core::now() + 2.0;
  core::notify("You take the cuffs off %s. They're still detained.", persona::name(c.ped).c_str());
}

// You take the cuffs off with your own hands: on foot, at arm's length.
bool canUncuff(const Ped& p)
{
  return !game::inVehicle(p) && !game::inVehicle(game::me()) && game::distTo(p) < 3.5f;
}

// Takes the cuffs off; the person stays detained (stopped) until you let them go.
void uncuffPerson(const Ped& p)
{
  Contact* c = find(p);
  if (!c || c->role != Role::Custody)
    return;
  if (c->arrestUntil != 0)
    return core::notify("The cuffs are still going on.");
  if (handsOn(*c))
    return;
  c->boardUntil = c->walkInUntil = 0;
  if (canUncuff(p) && arrestscene::release(game::me(), p))
    return setHands(*c, Contact::Hands::CuffsOff);
  if (game::inVehicle(p))
    game::leaveVehicle(p);
  uncuffed(*c);
}

void idCheck(const Ped& p)
{
  if (!within(p, 4.f) || !stoppedFirst(p) || waits(p, "Ask for ID", [p] { idCheck(p); }))
    return;
  talk();
  radio::youSay("Can I see some ID, please?", [p] {
    if (!game::exists(p) || game::dead(p) || !within(p, 6.f))
      return;
    Contact& cc = ensure(p, Role::Stopped);
    talk();
    handsDown(cc, "asked for their ID"); // (they need a hand for it)
    cc.idChecked = true;
    writeNotes(4.0);
    showId(p, cc);
  });
}

void handsUpOrder(const Ped& p)
{
  if (pursuit::involves(p)) // (they may refuse)
    return orderSurrender(p);
  if (!stoppedFirst(p))
    return;
  // Going for you or someone else: that ends first, or it goes on under their raised hands.
  for (const Ped& h : callouts::hostiles())
    if (h == p && !game::inVehicle(p) && !game::ragdoll(p))
      game::clearTasks(p, true);
  talk();
  Contact& c0 = ensure(p, Role::Stopped);
  if (c0.role == Role::Suspect)
    c0.role = Role::Stopped; // a suspect told to put their hands up is stopped, as with stop()
  if (c0.highRisk && !game::inVehicle(p))
    c0.felony = Felony::Hold; // stops a walk back where they are
  game::keep(p);
  game::ignoreWorld(p, true);
  const bool dropped = disarm(p), inCar = game::inVehicle(p);
  if (inCar)
    game::handsUp(p, game::me(), 15000);
  else
    raiseHands(c0);
  if (!dropped)
    radio::react(p, radio::Line::HandsUp);
  if (Contact* cc = find(p))
  {
    cc->nextTask = core::now() + (inCar ? 15.0 : 1.0);
    cc->handsUpTill = core::now() + 20.0;
    if (cc->plan != runrules::Do::Comply && !game::inVehicle(p) && core::chance(0.5f))
    {
      core::log("run rules %s: %s: comes to nothing: hands up", game::ref(p).c_str(), runrules::name(cc->plan));
      cc->plan = runrules::Do::Comply;
    }
  }
}
} // namespace

bool takeCar(const Ped& p, const Vehicle& v);

namespace
{
// ---- Somebody with something to lose ----
// What somebody you've stopped does when it dawns on them how this ends (runrules.h has the odds): their name is run,
// they hear dispatch's answer, they're told to step out, they're about to be searched, you reach for the cuffs. Not
// for a high-risk stop, nor for the people of a call (callouts.cpp decides for those).
// lpdfr.ini suspects_run = 0: they all go along with it.
bool suspectsRun()
{
  static int on = -1;
  if (on < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    on = ini.geti("suspects_run", 1) != 0 ? 1 : 0;
  }
  return on == 1;
}

runrules::Do g_lastBreak = runrules::Do::Comply; // what the last one did: the next one does something else

// Swinging at you, or with a gun out.
struct Fight
{
  Ped ped;
  bool gun = false;
  double since = 0, nextTask = 0, downSince = 0, enough = 0;
};
std::vector<Fight> g_fights;

// Somebody else in the car who gets out and runs while you're busy with the driver.
struct Rider
{
  Ped ped;
  Vehicle car;
  double at = 0, until = 0; // gets out then; given up on after
  bool out = false;
};
std::vector<Rider> g_riders;

runrules::Facts factsOf(const Ped& p, const Contact* c)
{
  const persona::Record r = persona::of(p);
  runrules::Facts f;
  f.warrant = runrules::warrantLevel(r.warrant);
  f.drugs = r.contraband;
  f.weapon = r.armed;
  for (const std::string& s : r.pockets)
    f.gun = f.gun || runrules::isGun(s);
  f.drunk = r.bac >= 0.08f;
  f.priors = r.priorArrests;
  f.attitude = r.attitude;
  f.nerve = r.nerve;
  f.seated = game::inVehicle(p);
  f.driver = f.seated && game::driverOf(game::vehicleOf(p)) == p;
  f.passenger = c == nullptr;
  f.unitsNear = backup::nearestUnit(game::pos(p)) < 30.f;
  if (c)
  {
    const Vehicle car = carOf(p, c);
    if (game::exists(car))
    {
      const persona::VehicleRecord v = persona::vehicle(car, p);
      f.stolenCar = v.stolen;
      f.drugs = f.drugs || v.contraband;
      f.driver = f.driver || !f.seated;
    }
    f.engineOff = c->engineOff;
    f.handsUp = c->handsHigh || core::now() < c->handsUpTill;
    f.aimed = game::aimedAt() == p && game::armed(game::me());
    f.talked = c->talked;
  }
  return f;
}

std::string factsText(const runrules::Facts& f)
{
  return core::fmt("warrant %s%s%s%s%s, %d priors, attitude %d, nerve %d%s%s%s%s, %d questions",
                   f.warrant == 2 ? "serious" : f.warrant == 1 ? "petty" : "none", f.stolenCar ? ", stolen car" : "",
                   f.gun ? ", a gun" : f.weapon ? ", a weapon" : "", f.drugs ? ", drugs or the like" : "", f.drunk ? ", drunk" : "", f.priors,
                   f.attitude, f.nerve, f.unitsNear ? ", units near" : "", f.engineOff ? ", engine off" : "", f.handsUp ? ", hands up" : "",
                   f.aimed ? ", at gunpoint" : "", f.talked);
}

bool freeToRun(const Ped& p, const Contact& c)
{
  return c.role == Role::Stopped && !c.highRisk && !c.cuffed && c.pull != Pull::Pulling && !c.moving &&
         c.felony == Felony::None && c.plan == runrules::Do::Comply && !handsOn(c) && game::exists(p) && !game::dead(p) &&
         !game::ragdoll(p) && !sobriety::busy(p) && !pursuit::involves(p) && callouts::reasonFor(p).empty() && !cases::part(p) &&
         !backup::medicsWith(p) && !backup::medicHas(p) &&
         !persona::conduct(p).fled && !persona::conduct(p).fought; // (they've had their go, and gave up)
}

// Something you can see coming, if you're looking.
void telegraph(const Ped& p, const char* said, const char* seen)
{
  if (said)
    radio::pedSay(p, said, true);
  std::vector<std::string> lines;
  if (said)
    lines.push_back(std::string("\"") + said + "\"");
  if (seen)
    lines.push_back(seen);
  if (!lines.empty())
    ui::toast(persona::name(p), lines, 5.0);
}

const char* const kLooksAround[] = {"They keep looking down the street.", "They're looking past you, not at you.",
                                    "They shift from foot to foot."};

// The others in the car of somebody told to get out: one of them may have more to lose.
void ridersNerves(const Contact& c)
{
  if (!game::exists(c.vehicle))
    return;
  for (int seat : {0, 1, 2})
  {
    const Ped r = VEHICLE::GET_PED_IN_VEHICLE_SEAT(c.vehicle, seat);
    if (!game::exists(r) || !usable(r) || find(r) || pursuit::involves(r) || game::claimed(r) || r == c.ped ||
        !callouts::reasonFor(r).empty() || cases::part(r))
      continue;
    const runrules::Facts f = factsOf(r, nullptr);
    float used = 0.f;
    const float odds = runrules::odds(f, runrules::Moment::StepOut, used);
    const runrules::Do d = core::chance(odds) ? runrules::pick(f, runrules::Moment::StepOut, g_lastBreak, core::randFloat(0.f, 1.f))
                                              : runrules::Do::Comply;
    core::log("run rules %s: passenger: %s: odds %.1f%%, %s", game::ref(r).c_str(), factsText(f).c_str(), odds * 100.f, runrules::name(d));
    if (d == runrules::Do::Comply)
      continue;
    g_lastBreak = d;
    const double now = core::now();
    Rider n;
    n.ped = r;
    n.car = c.vehicle;
    n.at = now + (d == runrules::Do::BoltNow ? core::randFloat(1.f, 3.f) : core::randFloat(4.f, 9.f));
    n.until = n.at + 8.0;
    game::keep(r);
    g_riders.push_back(n);
    return; // (one is plenty)
  }
}

// One of those moments. TRUE: they won't do what you just asked of them (they do something else, tick).
bool nerves(const Ped& p, runrules::Moment m)
{
  using runrules::Do;
  using runrules::Moment;
  Contact* c = find(p);
  if (!suspectsRun() || !c || !freeToRun(p, *c))
    return false;
  const runrules::Facts f = factsOf(p, c);
  const float odds = runrules::odds(f, m, c->runUsed);
  const Do d = core::chance(odds) ? runrules::pick(f, m, g_lastBreak, core::randFloat(0.f, 1.f)) : Do::Comply;
  core::log("run rules %s: %s: %s: odds %.1f%% (%.0f%% for the stop), %s", game::ref(p).c_str(), runrules::name(m), factsText(f).c_str(),
            odds * 100.f, runrules::total(f) * 100.f, runrules::name(d));
  if (d == Do::Comply)
  {
    if (m == Moment::StepOut)
    {
      ridersNerves(*c);
      // (Nerves alone look the same: it isn't always a sign.)
      if ((f.attitude == 1 || runrules::hiding(f)) && core::chance(0.15f))
        telegraph(p, nullptr, kLooksAround[core::randInt(0, 2)]);
    }
    return false;
  }
  g_lastBreak = d;
  const double now = core::now();
  c->plan = d;
  c->planMade = now;
  c->planAimed = c->planUnits = false;
  c->planSeen = core::chance(0.65f);
  c->planSince = f.seated ? 0.0 : now;
  c->planAt = now + (d == Do::DriveOff ? core::randFloat(1.8f, 3.5f) : core::randFloat(0.2f, 0.7f));
  c->mayBolt = false;
  static const char* const kDrive[] = {"Yeah... yeah, hold on. One second.", "Okay, officer. Just let me... one second.",
                                       "Sure. Give me a second here."};
  static const char* const kSoon[] = {"Okay... okay. What's this about?", "Sure. Yeah. No problem.", "I've really got to be somewhere, man.",
                                      "Am I in some kind of trouble?"};
  static const char* const kSwing[] = {"You're making a big mistake.", "You really want to do this?", "Don't you touch me."};
  switch (d)
  {
  case Do::DriveOff:
    telegraph(p, kDrive[core::randInt(0, 2)], "Both hands on the wheel, eyes on the road ahead.");
    return true;
  case Do::BoltNow:
    if (f.seated && m == Moment::StepOut)
      telegraph(p, nullptr, "Their hand is on the door already.");
    break;
  case Do::BoltSoon:
    telegraph(p, kSoon[core::randInt(0, 3)], kLooksAround[core::randInt(0, 2)]);
    return false; // (does as asked, for now)
  case Do::Swing:
    telegraph(p, kSwing[core::randInt(0, 2)], "Their fists are clenched.");
    break;
  case Do::Gun:
    telegraph(p, nullptr, "One of their hands stays out of sight.");
    break;
  default:
    break;
  }
  if (f.seated && m != Moment::StepOut)
  {
    c->pull = Pull::None;
    game::leaveVehicle(p);
    c->nextTask = now + 3.0;
  }
  return !(f.seated && m == Moment::StepOut);
}

// You reach for them: somebody waiting for their chance goes now, or you were quicker. TRUE: hands off, they're going.
bool reachFor(const Ped& p, runrules::Moment m)
{
  Contact* c = find(p);
  if (!c || c->role != Role::Stopped)
    return false;
  if (c->plan == runrules::Do::Comply)
    return nerves(p, m);
  const bool goes = core::chance(c->plan == runrules::Do::BoltSoon ? 0.4f : 0.75f);
  core::log("run rules %s: you reach for them while they had it in mind (%s): %s", game::ref(p).c_str(), runrules::name(c->plan),
            goes ? "sets it off" : "you were quicker");
  if (!goes)
  {
    c->plan = runrules::Do::Comply;
    c->runUsed = 1.f;
    return false;
  }
  if (c->plan == runrules::Do::BoltSoon)
    c->plan = runrules::Do::BoltNow;
  c->planSince = core::now();
  c->planAt = core::now() + 0.2;
  return true;
}

enum class Step
{
  Nothing,
  Runs,
  Fights
};

// Somebody who has made up their mind, every frame until they do it.
Step planStep(Contact& c, double now)
{
  using runrules::Do;
  const Ped p = c.ped;
  const Ped self = game::me();
  auto drop = [&](const char* why) {
    core::log("run rules %s: %s: comes to nothing: %s", game::ref(p).c_str(), runrules::name(c.plan), why);
    c.plan = Do::Comply;
    return Step::Nothing;
  };
  if (c.role != Role::Stopped || c.cuffed || c.highRisk || pursuit::involves(p))
    return drop("you have them now");
  if (handsOn(c) || sobriety::busy(p) || game::ragdoll(p))
    return Step::Nothing;
  if (now - c.planMade > 45.0)
    return drop("they never got the chance");
  // Your gun comes up in time: mostly they think better of it.
  if (!c.planAimed && game::aimedAt() == p && game::armed(self))
  {
    c.planAimed = true;
    if (core::chance(0.7f))
      return drop("your gun is on them");
  }
  // So do your officers' (once: it was one of them who told them to get out).
  if (!c.planAimed && codefive::gunsOn(p))
  {
    c.planAimed = true;
    if (core::chance(0.5f))
      return drop("your backup's guns are on them");
  }
  const bool units = backup::nearestUnit(game::pos(p)) < 30.f;
  if (game::inVehicle(p))
  {
    if (c.plan != Do::DriveOff)
      return now - c.planMade > 14.0 ? drop("they never got out") : Step::Nothing;
    if (c.engineOff)
    {
      if (core::chance(0.6f))
        return drop("the engine is off");
      c.plan = Do::BoltNow; // out of the door, then
      c.planSince = 0;
      c.pull = Pull::None;
      game::leaveVehicle(p);
      c.nextTask = now + 3.0;
      return Step::Nothing;
    }
    if (now >= c.planAt)
      return Step::Runs;
    if (game::distTo(p) < 5.f && !game::inVehicle(self))
      prompt::offer("Engine off! Now!", [p] {
        if (Contact* cc = find(p))
        {
          cc->engineOff = true;
          game::engine(cc->vehicle, false);
          radio::react(p, radio::Line::EngineOff);
          core::log("run rules %s: you had them turn the engine off", game::ref(p).c_str());
        }
      });
    return Step::Nothing;
  }
  if (c.plan == Do::DriveOff)
    c.plan = Do::BoltSoon;
  if (c.planSince == 0)
  {
    c.planSince = now;
    c.planAt = now + (c.plan == Do::BoltNow ? core::randFloat(0.3f, 1.f) : core::randFloat(0.8f, 2.2f));
  }
  const float d = game::distTo(p);
  switch (c.plan)
  {
  case Do::BoltNow:
    return now >= c.planAt ? Step::Runs : Step::Nothing;
  case Do::BoltSoon:
    if (units && !c.planUnits)
    {
      c.planUnits = true;
      if (core::chance(0.5f))
        return drop("too many police here");
    }
    return runrules::chance(float(now - c.planSince), offFacing(self, p), d, game::inVehicle(self), units) ? Step::Runs : Step::Nothing;
  case Do::Swing:
    if (now < c.planAt)
      return Step::Nothing;
    return d < 4.f && !game::inVehicle(self) ? Step::Fights : now - c.planAt > 5.0 ? Step::Runs : Step::Nothing;
  case Do::Gun:
    return now >= c.planAt ? Step::Fights : Step::Nothing;
  default:
    return Step::Nothing;
  }
}

// They're off: a pursuit. The car they leave behind stays theirs, to search and tow once you have them.
void takeOff(const Ped& p, const char* why)
{
  const bool driving = game::inVehicle(p);
  const Contact* c = find(p);
  const Vehicle car = c ? c->vehicle : Vehicle{};
  forget(p);
  if (driving)
  {
    const Vehicle v = game::vehicleOf(p);
    game::engine(v, true);
    game::unhalt(p, v);
  }
  game::ignoreWorld(p, false);
  pursuit::start(p, why);
  if (!driving && game::exists(car) && car != game::myVehicle())
  {
    game::keep(car);
    if (!takeCar(p, car))
      game::release(car);
  }
}

void startFight(const Ped& p, bool gun)
{
  Contact* c = find(p);
  if (!c)
    return;
  const double now = core::now();
  c->plan = runrules::Do::Comply;
  c->role = Role::Suspect; // (nobody tells them to stand still any more)
  c->pull = Pull::None;
  game::ignoreWorld(p, true);
  persona::conduct(p).fought = true;
  c->handsHigh = c->back = false;
  handsup::end(p, "fights");
  if (gun)
  {
    game::armBasic(p);
    game::setAccuracy(p, 20);
  }
  game::fight(p, game::me());
  radio::react(p, radio::Line::Fighting);
  core::notify(gun ? "%s has a gun!" : "%s is swinging at you!", persona::name(p).c_str());
  core::log("run rules %s: %s, %.1f m from you", game::ref(p).c_str(), gun ? "pulls a gun" : "swings at you", game::distTo(p));
  Fight f;
  f.ped = p;
  f.gun = gun;
  f.since = now;
  f.nextTask = now + 4.0;
  f.enough = now + core::randFloat(16.f, 28.f);
  g_fights.push_back(f);
}

// Beaten or tased: they give up. The nearest officer cuffs them, else you do.
void fightOver(const Ped& p, const char* why)
{
  core::log("run rules %s: the fight is over: %s", game::ref(p).c_str(), why);
  const bool down = game::ragdoll(p) || game::knockedOut(p);
  game::clearTasks(p, !down); // (somebody who's down stays down until they get up)
  stop(p, false, true);
  const bool dropped = disarm(p); // (and says so)
  if (!down)
    game::handsUp(p, game::me(), -1); // (the tick sees to it that they stay up)
  hold(p, down ? 4.0 : 1.0);
  scene::calmed(p);
  if (!dropped)
    radio::react(p, radio::Line::Surrender);
  Ped nearest;
  float best = 25.f;
  for (const Ped& o : backup::officers())
    if (const float od = game::dist(game::pos(o), game::pos(p)); !game::inVehicle(o) && od < best)
      best = od, nearest = o;
  if (nearest.valid())
    backup::takeIntoCustody(nearest, p);
}

void fightsTick(double now)
{
  for (size_t i = 0; i < g_fights.size();)
  {
    Fight& f = g_fights[i];
    const Ped p = f.ped;
    // Gone, dead, in cuffs, or somebody has them already (your partner, a unit, your orders at gunpoint).
    if (!game::exists(p) || game::dead(p) || inCustody(p) || isStopped(p) || pursuit::involves(p) || !find(p))
    {
      g_fights.erase(g_fights.begin() + long(i));
      continue;
    }
    const float d = game::distTo(p);
    const bool down = game::ragdoll(p) || game::knockedOut(p);
    f.downSince = !down ? 0.0 : f.downSince == 0 ? now : f.downSince;
    const char* over = down && now - f.downSince > 0.8 && d < 25.f ? "they're down" : nullptr;
    bool runs = false;
    if (!over && !down && !f.gun)
    {
      if (now >= f.enough && core::chance(0.5f))
        over = "they've had enough";
      else
        runs = now >= f.enough || d > 25.f || (game::inVehicle(game::me()) && now - f.since > 5.0);
    }
    else if (!over && f.gun && d > 90.f)
      runs = true;
    if (over || runs)
    {
      g_fights.erase(g_fights.begin() + long(i));
      if (over)
        fightOver(p, over);
      else
      {
        core::log("run rules %s: breaks off the fight and runs (%.0f m from you)", game::ref(p).c_str(), d);
        takeOff(p, "Fled after assaulting an officer");
      }
      continue;
    }
    if (!down && now >= f.nextTask)
    {
      f.nextTask = now + 4.0;
      if ((PED::IS_PED_IN_COMBAT(p, game::me()) & 0xFF) == 0)
        game::fight(p, game::me());
    }
    ++i;
  }
}

void ridersTick(double now)
{
  for (size_t i = 0; i < g_riders.size();)
  {
    Rider& r = g_riders[i];
    const Ped p = r.ped;
    const bool gone = !game::exists(p) || game::dead(p) || find(p) || pursuit::involves(p);
    // (The car went: they're in the chase with the driver.)
    const bool off = !gone && !r.out && (!seatedIn(p, r.car) || game::speed(r.car) > 2.f);
    if (gone || off || now > r.until)
    {
      if (!gone)
      {
        core::log("run rules %s: the passenger stays after all", game::ref(p).c_str());
        game::release(p);
      }
      g_riders.erase(g_riders.begin() + long(i));
      continue;
    }
    if (!r.out && now >= r.at)
    {
      r.out = true;
      r.until = now + 8.0;
      game::leaveVehicle(p);
    }
    else if (r.out && !game::inVehicle(p))
    {
      g_riders.erase(g_riders.begin() + long(i));
      core::log("run rules %s: the passenger runs", game::ref(p).c_str());
      core::notify("The passenger is making a run for it!");
      pursuit::start(p, "Passenger ran from a traffic stop");
      continue;
    }
    ++i;
  }
}

// Not everyone gets out the first time: a hostile driver may refuse, a nervous one with something to hide may stall. Ask
// again and they comply. What they said, "" when they do as they're told.
std::string stalls(const Ped& p, Contact& cc)
{
  if (cc.refusedOut || cc.highRisk || !game::inVehicle(p))
    return "";
  const persona::Record r = persona::of(p);
  const bool hiding = r.contraband || !r.warrant.empty();
  const float odds = suspectsRun() ? runrules::stalls(factsOf(p, &cc))
                     : r.attitude == 2 ? 0.12f + float(r.nerve) / 400.f : r.attitude == 1 && hiding ? 0.08f : 0.f;
  if (!core::chance(odds))
    return "";
  cc.refusedOut = true;
  static const char* const kHostile[] = {"I'm not getting out.", "No. I know my rights.",
                                         "For what? I'm staying right here.", "Not happening.",
                                         "You'll have to drag me out."};
  static const char* const kNervous[] = {"Do I really have to?", "Can't we just do this here?",
                                         "Why? What did I do?", "I-I'd rather stay in the car.",
                                         "Can you tell me what this is about first?"};
  const char* said = r.attitude == 2 ? kHostile[core::randInt(0, 4)] : kNervous[core::randInt(0, 4)];
  core::log("run rules %s: told to step out: stalls (odds %.0f%%)", game::ref(p).c_str(), odds * 100.f);
  radio::pedSay(p, said, true);
  return said;
}

void orderOut(const Ped& p)
{
  if (!stoppedFirst(p))
    return;
  talk();
  Contact& cc = ensure(p, Role::Stopped);
  if (!game::exists(cc.vehicle))
    cc.vehicle = game::vehicleOf(p);
  cc.calledBy = Ped{};
  if (const std::string said = stalls(p, cc); !said.empty())
    return ui::toast(persona::name(p), {"\"" + said + "\"", "(Order them out again.)"}, 6.0);
  if (game::inVehicle(p) && nerves(p, runrules::Moment::StepOut))
    return;
  if (game::inVehicle(p) && cc.plan == runrules::Do::Comply && codefive::on(cc.vehicle))
    cc.highRisk = true; // (out with their hands up, and walked back to you)
  cc.pull = Pull::None;
  game::keep(p);
  game::ignoreWorld(p, true);
  if (cc.highRisk && game::exists(cc.vehicle))
  {
    game::engine(cc.vehicle, false); // felony stop: engine off first
    // Then out with hands up, and walked back to you (the tick does the steps).
    cc.felony = Felony::Out;
    cc.felonyUntil = 0;
  }
  game::leaveVehicle(p);
  if (cc.plan == runrules::Do::Comply) // (they've said something else)
    radio::react(p, radio::Line::OrderedOut);
  cc.nextTask = core::now() + 3.0;
}
}

std::string status(const Ped& p)
{
  const Contact* c = find(p);
  std::string s = statusOf(p);
  if (c && c->role == Role::Custody && !game::inVehicle(p))
    s += c->hold == Hold::Drag ? ", held by the arm" : c->hold == Hold::Stay ? ", waiting" : ", following";
  if (c && c->role == Role::Custody && evidence::on())
    if (const int id = evidence::folderOf(p, false))
      s += core::fmt(". Case: %s", evidence::levelText(id).c_str());
  return s;
}

// Someone giving up with something in their hand (a gun, a knife, a bat) lets go of it first, and says so, not "I'm not
// armed!". TRUE when they had something. (handsup.cpp watches it really leave their hand.)
bool disarm(const Ped& p)
{
  using handsup::Thing;
  if (handsup::dropping(p))
    return true;
  const Thing had = handsup::drop(p);
  if (had == Thing::None)
    return false;
  static const char* const kGun[] = {"Okay, okay! I'm dropping it!", "Alright, it's down! Don't shoot!", "Gun's down! My hands are up!"};
  static const char* const kKnife[] = {"Okay, okay! I'm dropping it!", "Alright! The knife's down!", "I dropped the knife! Don't shoot!"};
  static const char* const kIt[] = {"Okay, okay! I'm dropping it!", "Alright! I put it down!", "It's down, it's down! Don't shoot!"};
  radio::pedSay(p, (had == Thing::Gun ? kGun : had == Thing::Knife ? kKnife : kIt)[core::randInt(0, 2)], true);
  if (had == Thing::Other)
    return true; // (nothing for a judge)
  // (The thing itself lies on the ground: evidencescene::dropped, from handsup.cpp.)
  persona::conduct(p).found.push_back(had == Thing::Gun ? "Firearm in their hand" : had == Thing::Knife ? "Knife in their hand" : "Blunt weapon in their hand");
  if (had != Thing::Club)
    persona::conduct(p).weaponFound = true;
  return true;
}

// At gunpoint: "drop it, hands up". Runners and fighters may give up; anyone else complies.
void orderSurrender(const Ped& p)
{
  talk();
  core::notify("\"Police! Drop it! Hands up!\"");
  footage::saw(footagerules::Seen::Told, p);
  if (pursuit::involves(p))
  {
    if (!pursuit::demandSurrender(p))
      core::notify("%s won't give up!", persona::name(p).c_str());
    return;
  }
  for (const Ped& h : callouts::hostiles())
    if (h == p)
    {
      if (!callouts::demandSurrender(p))
        core::notify("%s won't give up!", persona::name(p).c_str());
      else
        disarm(p);
      return;
    }
  if (bool gaveUp = false; meeting::demandSurrender(p, &gaveUp))
  {
    if (!gaveUp)
      core::notify("%s won't give up!", persona::name(p).c_str());
    return;
  }
  Contact* c = find(p);
  if (c && c->role == Role::Custody)
    return;
  const bool gun = disarm(p);
  if (!handsup::raised(p)) // (cleared, hands that are up would come down first)
    game::clearTasks(p, !game::inVehicle(p));
  stop(p, false, true); // at gunpoint: a high-risk stop where they are (a driver stays put, no pulling over)
  if (Contact* now = find(p); now && !game::inVehicle(p))
  {
    raiseHands(*now);
    now->nextTask = core::now() + 1.0;
  }
  if (!gun)
    radio::react(p, radio::Line::HandsUp);
}

constexpr const char* kUncuff = "Uncuff"; // (always the last command: not next to one you use all the time)

// A weapon pointed at them, and they aren't yours already.
bool atGunpoint(const Ped& p)
{
  const Contact* c = find(p);
  return game::aimedAt() == p && game::armed(game::me()) && !(c && c->role == Role::Custody);
}

// On foot with their hands up and nothing in them, or on their knees: they've given up already. (High risk: after a chase
// or at gunpoint, their hands are kept up the whole time.)
bool gaveUp(const Ped& p)
{
  const Contact* c = find(p);
  return c && c->role == Role::Stopped && !game::inVehicle(p) && (c->highRisk || c->handsHigh) &&
         !handsup::weapon(handsup::inHand(p));
}

void letOffWithWarning(const Ped& p)
{
  talk();
  duty::countWarning();
  radio::react(p, radio::Line::Warned);
  g_quietRelease = true;
  release(p, false);
}

// Their own car, standing near you with nobody in it, and no tow truck at work: one can come for it.
bool towable(const Vehicle& car)
{
  if (!game::exists(car) || tow::busy() || car == g_lastVehicle || game::distTo(car) > 30.f || game::exists(game::driverOf(car)))
    return false;
  for (int seat = 0; seat < game::passengerSeats(car); ++seat)
    if (!game::seatFree(car, seat))
      return false;
  return true;
}

// Asked for on the person page (or in the LT panel), a transport unit or a tow truck, "Request" turns into "Cancel" where it
// stood. A second press within 2 s is still the first one's: it does nothing.
enum Asked
{
  Transport,
  Tow
};
constexpr double kTwice = 2.0;
double g_askedAt[2] = {-1e9, -1e9}, g_requestSeen[2] = {-1e9, -1e9}, g_turnedAt[2] = {-1e9, -1e9};
void askFor(Asked what, const Vehicle& car)
{
  const double now = core::now();
  if (now - g_askedAt[what] < kTwice)
    return;
  g_askedAt[what] = now;
  what == Transport ? transport::call() : tow::call(car);
}
void cancelRow(ui::Items& items, Asked what, const char* label, const char* desc, std::function<void()> cancel)
{
  const double now = core::now();
  if (now - g_requestSeen[what] < 0.5)
    g_turnedAt[what] = now;
  g_requestSeen[what] = -1e9;
  items.push_back(ui::action(label, desc, [what, cancel] {
    if (core::now() - std::max(g_askedAt[what], g_turnedAt[what]) >= kTwice)
      cancel();
  }));
}

void towRow(ui::Items& items, const Vehicle& car)
{
  if (!tow::busy())
  {
    g_requestSeen[Tow] = core::now();
    items.push_back(ui::action("Tow the vehicle", "A tow truck comes and takes their car away.", [car] { askFor(Tow, car); }));
  }
  else if (tow::target() == car)
  {
    if (tow::canCancel())
      cancelRow(items, Tow, "Cancel the tow truck", "The vehicle stays where it is.", [] { tow::cancel(); });
    else // (just asked for, or too late to send it back: the row keeps its place)
      items.push_back(ui::info("Tow the vehicle", [] { return std::string("called"); }));
  }
}

const char* const kFiveOn = "Make it a Code 5 stop";
const char* const kFiveOff = "Call off the Code 5";

std::vector<ContextAction> baseActions(const Ped& p)
{
  std::vector<ContextAction> out;
  if (!game::exists(p) || game::dead(p))
    return out;
  // A weapon pointed at them, or one in their own hand: the first command is to give up.
  if ((atGunpoint(p) && !gaveUp(p)) || (!game::inVehicle(p) && !inCustody(p) && !game::isCop(p) && handsup::weapon(handsup::inHand(p))))
    out.push_back({"Drop it! Hands up!", [p] { orderSurrender(p); }});
  if (pursuit::involves(p))
    return out;
  Contact* c = find(p);
  const bool inCar = game::inVehicle(p);
  if (!c || c->role == Role::Suspect)
  {
    out.push_back({inCar ? "Pull over" : "Stop", [p] { stop(p); }});
    if (!inCar)
      out.push_back({"Hands up", [p] { handsUpOrder(p); }});
    out.push_back({"Ask for ID", [p] { idCheck(p); }});
    out.push_back({"Ask questions", [p] { openQuestions(p); }});
    if (cases::canLook(p))
      out.push_back({"Look them over", [p] { cases::look(p); }});
    return out;
  }
  if (sobriety::busy(p))
    return {{"Stop the test", [p] { sobriety::cancel(p, ""); }}};
  if (handsOn(*c))
    return out; // being cuffed, uncuffed or searched
  if (c->role == Role::Stopped)
  {
    // Hands up: what you tell them next comes first. ("Walk back to me" is a suggestion, above these, while they're too
    // far off. Kept here once they've arrived, it took the highlight down with it, away from the arrest.)
    if (!inCar && (c->highRisk || c->handsHigh))
    {
      if (c->highRisk || handsup::walking(p))
        out.push_back({"Stay there", [p] { felonyStay(p); }});
      if (c->highRisk)
        out.push_back({"Get on your knees", [p] { felonyKneel(p); }});
      else
        out.push_back({"Hands down", [p] { if (Contact* cc = find(p)) handsDown(*cc, "you said so"); }});
    }
    out.push_back({"Ask for ID", [p] { idCheck(p); }});
    out.push_back({"Ask questions", [p] { openQuestions(p); }});
    if (cases::canLook(p))
      out.push_back({"Look them over", [p] { cases::look(p); }});
    if (inCar)
    {
      if (c->moving)
        out.insert(out.begin(), {"Stop right there", [p] { stopThere(p); }});
      if (!c->moving && canMove(p, nullptr))
      {
        out.push_back({"Move to a safer place", [p] { moveAlong(p, true); }});
        if (mimic::can(c->vehicle, nullptr))
          out.push_back({"Copy my car", [p] { copyCar(p); }});
      }
      out.push_back({"Order out", [p] { orderOut(p); }});
      out.push_back({"Run the plate", [p] { runVehicle(p, find(p)); }});
      if (codefive::on(c->vehicle))
        out.push_back({kFiveOff, [p] { codefive::callOff(p); }});
      else if (codefive::can(p))
        out.push_back({kFiveOn, [p] { codefive::declare(p); }});
    }
    else
    {
      out.push_back({"Cuff", [p] { arrest(p); }});
      out.push_back({"Pat down", [p] { searchPerson(p); }});
      if (!c->highRisk && wasDriving(p, *c) && persona::conduct(p).fieldTest == sobrietyrules::Result::None)
        out.push_back({"Field sobriety test", [p] { fieldTest(p); }});
    }
    if (!c->highRisk)
    {
      out.push_back({"Issue a citation", [p] { openCitation(p); }});
      if (game::exists(carOf(p, c)))
        out.push_back({"Let go with a warning", [p] { letOffWithWarning(p); }});
      else
        out.push_back({"Release", [p] { release(p, false); }});
    }
    return out;
  }
  // In custody.
  if (inCar)
  {
    out.push_back({"Take out", [p] { takeOut(p); }});
    return out;
  }
  out.push_back({c->hold == Hold::Drag ? "Let go of the arm" : "Take by the arm", [p] {
                   Contact* cc = find(p);
                   if (cc)
                     setHold(p, cc->hold == Hold::Drag ? Hold::Stay : Hold::Drag);
                 }});
  out.push_back({"Ask questions", [p] { openQuestions(p); }});
  out.push_back({"Charges", [p] { openCharges(p); }});
  if (game::exists(vehicleFor(p)))
    out.push_back({"Put in vehicle", [p] { putIn(p); }});
  else
    out.push_back({c->hold == Hold::Stay ? "Follow me" : "Stay here", [p] {
                     Contact* cc = find(p);
                     if (cc)
                       setHold(p, cc->hold == Hold::Stay ? Hold::Follow : Hold::Stay);
                   }});
  out.push_back({kUncuff, [p] { uncuffPerson(p); }});
  return out;
}

std::vector<Suggestion> suggestions(const Ped& p)
{
  std::vector<Suggestion> out;
  if (!game::exists(p) || game::dead(p) || pursuit::involves(p))
    return out;
  Contact* c = find(p);
  if (!c || c->role == Role::Suspect)
  {
    if (cases::part(p) && !cases::spokenTo(p) && !game::inVehicle(p))
      out.push_back({{"Ask questions", [p] { openQuestions(p); }}, "Get their side of what happened."});
    return out;
  }
  if (handsOn(*c))
    return out;
  const persona::Record r = persona::of(p);
  const persona::Conduct cd = persona::conduct(p);
  const Vehicle car = carOf(p, c);
  const bool driving = game::exists(car);
  const std::string call = callouts::reasonFor(p);
  size_t most = 3;
  auto add = [&](std::string label, std::function<void()> fn, std::string why) {
    if (out.size() < most)
      out.push_back({{std::move(label), std::move(fn)}, std::move(why)});
  };

  if (c->role == Role::Custody)
  {
    // In the order it's done. (At the station it's booking them, whatever hasn't been done yet.)
    most = 7;
    const bool inside = game::inVehicle(p), led = escort::held(p) && !(escort::by(p) == game::me());
    auto charges = [&] {
      if (knownCharges(p).empty())
        add("Charges", [p] { openCharges(p); },
            c->idChecked ? "Nothing on file: booked like this, they'd be released." : "Nothing on file that you know of yet.");
    };
    if (duty::canBook())
    {
      charges();
      add("Book suspect", [p] { book(p); }, "You're at the station.");
    }
    if (!c->searched && !inside && !led && !transport::loading(p))
      add("Pat down", [p] { searchPerson(p); }, "They haven't been searched yet.");
    if (!c->idChecked && !led && !transport::loading(p))
      add("Ask for ID", [p] { idCheck(p); }, "Their name hasn't been run yet.");
    if (std::string why; !led && !transport::loading(p) && c->boardUntil == 0 && game::distTo(p) < 6.f && evidence::worthSwabbing(p, &why))
      add("Take a DNA sample", [p] { takeDna(p); }, why);
    if (!duty::canBook())
      charges();
    if (!inside && game::exists(vehicleFor(p)))
      add("Put in vehicle", [p] { putIn(p); }, "There's a car right here.");
    if (!transport::carrying(p) && !duty::canBook())
      add("Request a transport unit", [] { askFor(Transport, Vehicle{}); }, "Hand them over and stay on patrol.");
    if (towable(car))
      add("Tow the vehicle", [car] { askFor(Tow, car); }, "Their car is still here.");
    return out;
  }

  // Hands up too far off to be cuffed: they come to you first (until they've stopped). Not with an officer at them.
  if ((c->highRisk || c->handsHigh) && !game::inVehicle(p) && !arrestscene::busy(p) &&
      (handsup::walking(p) || game::distTo(p) > 4.f))
    add("Walk back to me", [p] { walkBack(p); }, "They're too far off to cuff.");

  const bool seated = game::inVehicle(p);
  if (seated && codefive::on(car) && !backup::policeOut())
    add("Call backup", [] {
      radio::call("Code 5 stop. I need another unit.", [] { backup::request(backup::Type::Patrol3); }, true);
    }, "Code 5 stop: stay back, and they'll order the driver out.");

  // Grounds for an arrest come next: running from you or fighting you is enough on its own. Someone at the wheel has to get
  // out for it.
  bool getOut = false;
  auto ground = [&](std::string label, std::string because) {
    if (!seated)
      return add(std::move(label), [p] { arrest(p); }, std::move(because));
    if (!getOut && !codefive::working()) // (your backup is about to, from behind their guns)
      add("Order out", [p] { orderOut(p); }, std::move(because));
    getOut = true;
  };
  if (cd.fledVehicle || cd.fled)
    ground("Arrest: evading", cd.fledVehicle ? "They fled from you in a vehicle." : "They ran from you.");
  if (cd.fought || cd.attacked)
    ground("Arrest: assault", cd.fought ? "They fought you." : "They attacked someone.");
  if (c->idChecked && !r.warrant.empty())
    ground("Arrest: active warrant", "Dispatch says they're wanted for " + r.warrant + ".");
  if (cd.stolenVehicle)
    ground("Arrest: stolen vehicle", "The car they were driving is reported stolen.");
  if (cd.drunkDriving())
    ground("Arrest: DUI", cd.dui ? core::fmt("They blew %.3f, over the limit.", r.bac) : std::string("They failed the field sobriety test."));
  if (cd.weaponFound || cd.contrabandFound)
    ground("Arrest: contraband found", cd.weaponFound ? "You found a weapon on them." : "You found contraband.");
  if (!cd.added.empty())
    ground("Arrest: " + cd.added.front(), "You're charging them with it.");

  std::string why;
  const int grounds = cases::grounds(p, &why);
  if (grounds == 2)
    ground("Arrest: " + (cases::charge(p).empty() ? std::string("what you found out") : cases::charge(p)), why);
  if (c->highRisk && seated && !getOut && !codefive::working())
    add("Order out", [p] { orderOut(p); }, "Code 5 stop: get them out where you can see their hands.");
  if (grounds == 1)
    add("Issue a citation", [p] { openCitation(p); }, why);

  if (!c->badPlace.empty() && !c->moving && !c->idChecked && canMove(p, nullptr))
    add("Move to a safer place", [p] { moveAlong(p, true); }, "They've stopped " + c->badPlace + ".");

  // Then what you haven't checked yet.
  if (cases::part(p) && !cases::spokenTo(p))
    add("Ask questions", [p] { openQuestions(p); }, "Get their side of what happened.");
  if (!c->idChecked)
  {
    const std::string wanted = driving && c->vehicleChecked ? persona::vehicle(c->vehicle, p).ownerWanted : std::string();
    add("Ask for ID", [p] { idCheck(p); },
        wanted.empty() ? std::string("You don't know who they are yet.") : "The car's owner is wanted (" + wanted + "): see if it's them.");
  }
  if (driving && !c->vehicleChecked)
    add("Run the plate", [p] { runVehicle(p, find(p)); }, "Check the car's owner, registration and stolen status.");
  const bool smells = r.bac > 0.04f || call == "dui" || call == "drunk";
  if (driving && smells && !c->highRisk && !c->breathTested && cd.fieldTest == sobrietyrules::Result::None)
    add("Field sobriety test", [p] { fieldTest(p); }, "You can smell alcohol.");
  if (driving && smells && !c->breathTested)
    add("Breathalyzer", [p] { breathTest(p); },
        cd.fieldTest == sobrietyrules::Result::Failed    ? "They failed the field test. A number makes it stick in court."
        : cd.fieldTest == sobrietyrules::Result::Refused ? "They refused the field test."
        : cd.fieldTest == sobrietyrules::Result::Unclear ? "The field test wasn't clear."
                                                         : "You can smell alcohol.");
  if (!c->searched && !game::inVehicle(p) && (r.attitude == 1 || r.armed))
    add("Pat down", [p] { searchPerson(p); },
        r.armed ? "Something about the way they hold their jacket." : "They seem nervous.");
  if (driving && !c->vehicleSearched && !game::inVehicle(p) && (r.attitude == 1 || r.contraband))
    add("Search the vehicle", [p] { searchVehicle(p, find(p)); }, "They keep glancing at the car.");

  // Everything checked and nothing serious: finish the stop (not for someone who ran or fought).
  if (!c->highRisk && !cd.fled && !cd.fledVehicle && !cd.fought && !cd.attacked && c->idChecked &&
      (!driving || c->vehicleChecked) && r.warrant.empty() && !cd.drunkDriving() && !cd.stolenVehicle && !cd.contrabandFound &&
      !cd.weaponFound && cd.added.empty())
  {
    const persona::VehicleRecord v = driving ? persona::vehicle(car, p) : persona::VehicleRecord{};
    const bool unlicensed = cd.licenseIssue && grounds != 1;
    const char* bad = unlicensed ? "They were driving without a valid license."
                      : !driving ? "" : v.registration != "Valid" ? "The registration isn't valid."
                      : v.insurance != "Insured" ? "There's no insurance on the car." : "";
    if (*bad && grounds != 1)
      add("Issue a citation", [p] { openCitation(p); }, bad);
    if (driving && !unlicensed) // (nobody drives on without a license: that warning is further down)
      add("Let go with a warning", [p] { letOffWithWarning(p); },
          *bad || grounds == 1 ? "Or leave it at a warning." : "They're clean. A warning will do.");
    else if (!unlicensed)
      add("Release", [p] { release(p, false); }, "Nothing on them. Let them go.");
  }
  return out;
}

// The suggestions first, then the rest of what fits (without repeats).
std::vector<ContextAction> contextActions(const Ped& p)
{
  std::vector<ContextAction> base = baseActions(p);
  if (sobriety::busy(p))
    return base; // (nothing else to press by accident)
  std::vector<ContextAction> out;
  // "Drop it" (at gunpoint) stays first.
  if (!base.empty() && base.front().label == "Drop it! Hands up!")
  {
    out.push_back(base.front());
    base.erase(base.begin());
  }
  // Someone who remembers you and came over: what you can say to them. With a hand in their jacket, nothing else.
  for (const ContextAction& a : meeting::actions(p))
    out.push_back(a);
  // Someone who saw what you did, and is filming it or reporting it.
  for (const ContextAction& a : witness::actions(p))
    out.push_back(a);
  if (meeting::threat(p))
    return out;
  for (const Suggestion& sg : suggestions(p))
    out.push_back(sg.action);
  ContextAction last;
  if (!base.empty() && base.back().label == kUncuff)
  {
    last = base.back();
    base.pop_back();
  }
  for (const ContextAction& a : base)
  {
    bool dup = false;
    for (const ContextAction& o : out)
      dup = dup || o.label == a.label || (o.label.rfind("Arrest", 0) == 0 && a.label == "Cuff");
    if (!dup)
      out.push_back(a);
  }
  // (Not while they're being cuffed or searched: the only row then, it kept the highlight when the others came back, and
  // the next press called a medic.)
  const Contact* c = find(p);
  if (game::exists(p) && p != game::me() && !pursuit::involves(p) && !(c && handsOn(*c)))
    out.push_back({inCustody(p) ? "Call medic (hospital)" : "Call medic", [p] { backup::medic(p); }});
  if (last.run)
    out.push_back(last);
  return out;
}

void offerSurrender(const Ped& p)
{
  if (game::exists(p) && !game::dead(p) && atGunpoint(p))
    prompt::offer("Drop it! Hands up!", [p] { orderSurrender(p); });
}

void fileBooking(const Ped& p)
{
  paperwork(p);
}

void walkInAlone(const Ped& p)
{
  walkIn(p);
}

void bookAll()
{
  // Those with you: in your car or within 25 m (not one left on "stay" across the map).
  for (const Ped& p : custody())
    if (game::distTo(p) < 25.f || seatedIn(p, g_lastVehicle))
      book(p);
}

bool trafficStop(Vehicle* car, Ped* driver, bool* pulling)
{
  for (const Contact& c : g_list)
    if (c.role == Role::Stopped && c.pull != Pull::None && !c.highRisk && game::exists(c.vehicle) && game::exists(c.ped) &&
        game::driverOf(c.vehicle) == c.ped)
    {
      *car = c.vehicle;
      *driver = c.ped;
      *pulling = c.pull == Pull::Pulling;
      return true;
    }
  return false;
}

bool known(const Ped& p)
{
  return find(p) != nullptr;
}

bool inCustody(const Ped& p)
{
  const Contact* c = find(p);
  return c && c->role == Role::Custody;
}

bool isSuspect(const Ped& p)
{
  const Contact* c = find(p);
  return c && c->role == Role::Suspect;
}

bool isStopped(const Ped& p)
{
  const Contact* c = find(p);
  return c && c->role == Role::Stopped;
}

void addSuspect(const Ped& p)
{
  Contact& c = ensure(p, Role::Suspect);
  if (c.role == Role::Stopped)
    c.role = Role::Suspect;
}

void setCar(const Ped& p, const Vehicle& v)
{
  if (Contact* c = find(p))
    c->vehicle = v;
}

void letGo(const Ped& p)
{
  forget(p);
}

// (For pursuit.cpp.) The car someone who gave up on foot left behind in the chase: kept, and theirs to search, run
// and tow once they're in custody. FALSE: they aren't yours or have a car already.
bool takeCar(const Ped& p, const Vehicle& v)
{
  Contact* c = find(p);
  if (!c || !game::exists(v) || game::exists(c->vehicle) || game::exists(c->leftCar) || v == game::myVehicle())
    return false;
  c->leftCar = v;
  if (c->role == Role::Custody)
    c->vehicle = v;
  return true;
}

void dropSuspect(const Ped& p)
{
  if (Contact* c = find(p))
    if (c->role == Role::Suspect)
      forget(p);
}

void stop(const Ped& p, bool mayFlee, bool parked)
{
  if (!usable(p))
    return;
  const Contact* before = find(p);
  if (mayFlee && (!before || before->role == Role::Suspect) && wantsToRun(p))
  {
    duty::countStop();
    core::log("stop %s: runs instead", game::ref(p).c_str());
    forget(p);
    pursuit::start(p, game::inVehicle(p) ? "Failed to yield" : "Fled from a stop");
    return;
  }
  bool onTraffic = false; // on a traffic stop already (the second car of the same one): dispatch knows
  stoppedCount(&onTraffic);
  Contact& c = ensure(p, Role::Stopped);
  if (c.role == Role::Suspect)
    c.role = Role::Stopped;
  if (parked)
    c.highRiskAt = core::now();
  else
  {
    c.dealt = true;
    talk();
  }
  game::keep(p);
  game::ignoreWorld(p, true);
  const double now = core::now();
  {
    const persona::Record r = persona::of(p);
    const bool hiding = r.contraband || !r.warrant.empty() ||
                        (game::inVehicle(p) && persona::vehicle(game::vehicleOf(p), p).stolen);
    int pct = !hiding ? 1 : suspectsRun() ? 3 : 8; // (what they do when you ask something of them comes on top: runrules.h)
    if (r.nerve < 30)
      pct += 4;
    if (r.attitude == 2)
      pct += 3;
    c.mayBolt = mayFlee && core::randInt(0, 99) < pct;
    c.boltAfter = now + double(core::randInt(20, 75));
    if (c.mayBolt)
      core::log("stop %s: may run later (after %.0f s)", game::ref(p).c_str(), c.boltAfter - now);
  }
  if (game::inVehicle(p) && parked)
  {
    const Vehicle v = game::vehicleOf(p);
    c.highRisk = true;
    c.vehicle = v;
    plateKnown(p, c);
    game::keep(v);
    game::haltVehicle(v, p);
    c.pull = Pull::Parked;
    c.greeted = false;
  }
  else if (game::inVehicle(p))
  {
    const Vehicle v = game::vehicleOf(p);
    c.vehicle = v;
    plateKnown(p, c);
    game::keep(v);
    c.pull = Pull::Pulling;
    c.pullStarted = now;
    c.pullUntil = now + 8.0;
    // Drivers differ: most signal, some forget; some ease over slowly, some brake right where they are.
    if (!core::chance(0.12f))
      game::indicators(v, false, true);
    const float pace = 0.4f + float(core::randInt(0, 30)) / 100.f;
    // Pull over somewhere safe: the roadside a little way ahead, at a calm speed. A driver who is already
    // stopping, or who has nowhere to go, just stops where they are.
    // (pullover.cpp: a place where the whole car is clear of the lanes, and it's checked once they stand there.)
    const bool smart = pullover::on();
    const bool stood = smart && game::speed(v) < 0.6f;
    const pullrules::Stand now_ = stood ? pullover::stand(v) : pullrules::Stand{};
    Vector3 spot;
    const bool found = !smart && game::speed(v) >= 2.f && !core::chance(0.12f) && game::roadsideSpot(v, &spot);
    if (smart && (!stood || now_.grade > 2))
    {
      pullover::begin(c.job, p, v, false, false, 0.f, 140.f + game::speed(v) * 8.f, now);
      c.pullUntil = now + 60.0; // (15 s is what it should take; pullride.h sees to that)
      c.awayOk = now + 60.0;
      core::log("traffic stop %s: told to pull over at %.0f km/h%s%s", game::ref(p).c_str(), game::speed(v) * 3.6f, stood ? ", stands " : "",
                stood ? pullover::describe(now_).c_str() : "");
    }
    else if (!found || !game::driveTo(p, v, spot, std::min(8.f, std::max(4.f, game::speed(v) * pace)),
                                 game::drive::kNormal | 0x3C, 2.f)) // (0x3C: steer round what's in the way)
    {
      game::haltVehicle(v, p);
      c.pull = Pull::Parked;
    }
    else
    {
      c.pullUntil = now + 16.0;
      c.pullSpot = spot;
      core::log("traffic stop %s: pulling over %.0f m ahead", game::ref(p).c_str(), game::dist(game::pos(v), spot));
    }
    core::notify("You signaled %s to pull over.", persona::name(p).c_str());
    if (!onTraffic)
    {
      radio::call("traffic stop.");
      radio::say(core::fmt("Copy %s, show you ten eleven, traffic stop in %s.", radio::callsignSpoken().c_str(),
                           radio::district(game::pos(v)).c_str()));
    }
    // 10-11: a call that was waiting for you goes to another unit.
    if (callouts::pending())
      callouts::decline();
  }
  else if (parked)
  {
    // Gave up on foot (a chase, a fight, at gunpoint): hands up, a high-risk contact, not a friendly stop.
    c.highRisk = true;
    c.greeted = true;
  }
  else
  {
    game::clearTasks(p, false);
    game::standStill(p, -1);
    core::log("stop %s: on foot, %.1f m from you", game::ref(p).c_str(), game::distTo(p));
    radio::react(p, radio::Line::Stopped);
    c.greeted = true;
  }
  c.nextTask = now + 4.0;
  if (!parked)
    duty::countStop();
  // Someone stopped or detained (on foot too): a call that was waiting for you goes to another unit.
  if (callouts::pending())
    callouts::decline();
  api::emit("lpdfr.ped.stopped", core::fmt("{\"ped\":%s,\"name\":%s,\"traffic\":%s}", api::entity(p).c_str(),
                                           api::json(persona::name(p)).c_str(), game::inVehicle(p) ? "true" : "false"));
}

// ---- Sent on to a better place to stop ----
namespace
{
// What's wrong with stopping here; "" nothing much.
std::string placeIsBad(const Vehicle& v)
{
  if (pullover::on())
    return pullrules::wrong(pullover::stand(v));
  safespot::Node n;
  const Vector3 at = game::pos(v);
  if (!fleet::roadNode(at, &n) || game::dist2d(game::vec(n.x, n.y, n.z), at) > 14.f)
    return {}; // off the road already
  if (n.flags & safespot::kTunnel)
    return "in a tunnel";
  if (safespot::highway(n))
    return "on a highway";
  if (n.flags & safespot::kJunction)
    return "at a junction";
  if (n.mph >= 44.f && n.density >= 5)
    return "on a fast, busy road";
  return {};
}

// You're in your police car, or beside it and further from them than from its microphone.
bool overLoudspeaker(const Ped& p)
{
  const Ped self = game::me();
  if (game::inVehicle(self))
    return lightbar::policeCar(game::vehicleOf(self));
  const float d = game::distTo(p);
  return d > 7.f && game::exists(g_lastVehicle) && game::distTo(g_lastVehicle) < 6.f && lightbar::policeCar(g_lastVehicle);
}

bool canMove(const Ped& p, std::string* why)
{
  auto no = [&](const char* text) {
    if (why)
      *why = text;
    return false;
  };
  const Contact* c = find(p);
  if (!c || c->role != Role::Stopped || c->highRisk || c->cuffed || c->pull == Pull::None || !game::exists(c->vehicle) ||
      !(game::driverOf(c->vehicle) == p) || pursuit::involves(p))
    return no("They aren't at the wheel of a car you've stopped.");
  if (c->pull == Pull::Pulling && !c->moving)
    return no("They're still pulling over.");
  if (game::dead(c->vehicle) || game::engineHealth(c->vehicle) < 0.15f)
    return no("Their car won't drive.");
  if (tow::target() == c->vehicle)
    return no("A tow truck is taking their car.");
  if (game::distTo(p) > (overLoudspeaker(p) ? 80.f : 20.f)) // (20: as far as the LT panel opens)
    return no("They can't hear you from here: get closer, or use your police car's loudspeaker.");
  return true;
}

// Off at the side, near where they are now.
void pullIn(Contact& c, double now)
{
  Vector3 spot;
  c.moving = false;
  c.awayOk = now + 60.0;
  c.pullStarted = now;
  c.pullUntil = now + 10.0;
  game::indicators(c.vehicle, false, true);
  if (pullover::on())
  {
    c.pull = Pull::Pulling;
    c.pullUntil = now + 60.0;
    pullover::begin(c.job, c.ped, c.vehicle, false, false, 0.f, 90.f, now);
    return;
  }
  if (game::speed(c.vehicle) >= 2.f && game::roadsideSpot(c.vehicle, &spot) &&
      game::driveTo(c.ped, c.vehicle, spot, std::min(7.f, std::max(4.f, game::speed(c.vehicle) * 0.6f)), game::drive::kNormal | 0x3C, 2.f))
    c.pullSpot = spot;
  else
  {
    game::haltVehicle(c.vehicle, c.ped);
    c.pullSpot = game::pos(c.vehicle);
    c.pull = Pull::Parked;
    c.nextHold = now + 15.0;
    c.badPlace = placeIsBad(c.vehicle);
  }
}

void arrived(Contact& c, double now, const char* how)
{
  game::haltVehicle(c.vehicle, c.ped);
  c.moving = false;
  c.job = {};
  c.pull = Pull::Parked;
  c.nextHold = now + 15.0;
  c.awayOk = now + 60.0;
  c.badPlace = placeIsBad(c.vehicle);
  core::log("move along %s: %s after %.0f m, %.0f s; %.0f m from the place, %.0f m from you%s%s", game::ref(c.ped).c_str(), how,
            game::dist2d(game::pos(c.vehicle), c.movedFrom), now - c.movedAt, game::dist2d(game::pos(c.vehicle), c.pullSpot),
            game::distTo(c.ped), c.badPlace.empty() ? "" : "; still not a good place: ", c.badPlace.c_str());
  core::notify("%s has stopped. Pull in behind them.", persona::name(c.ped).c_str());
}

// On the way: there, stuck, lost, or taking too long.
void movingStep(Contact& c, double now, float d)
{
  if (!game::exists(c.vehicle) || !seatedIn(c.ped, c.vehicle))
  {
    c.moving = false;
    c.pull = Pull::Parked;
    return;
  }
  const bool smart = pullover::busy(c.job);
  if (smart)
  {
    const pullover::Do r = pullover::step(c.job, c.ped, c.vehicle, now);
    c.pullUntil += c.job.away, c.stoodAt += c.job.away; // (the game was paused)
    if (r == pullover::Do::Parked || r == pullover::Do::NoPlace)
      return arrived(c, now, r == pullover::Do::Parked ? "there" : "no place left: stops there");
    const pullrules::P& to = c.job.ride.slot.at;
    if (to.x != 0.f || to.y != 0.f)
      c.pullSpot = game::vec(to.x, to.y, to.z);
  }
  const Vector3 at = game::pos(c.vehicle);
  const float left = game::dist2d(at, c.pullSpot), speed = game::speed(c.vehicle);
  c.awayOk = now + 60.0;
  c.moveLeft = std::min(c.moveLeft, left);
  if (left < 40.f && !smart)
    game::indicators(c.vehicle, false, true);
  if (speed > 1.f)
    c.stoodAt = now;
  if (!smart && (left < 4.5f || (left < 14.f && now - c.stoodAt > 2.0)))
    return arrived(c, now, "there");
  const bool gone = game::dist2d(at, c.movedFrom) > 6.f;
  // Not out of the parking spot at all: something is in front of them. (A red light can take a while.)
  if (now - c.stoodAt > (gone ? 40.0 : 18.0))
  {
    if (gone)
      return arrived(c, now, "held up: stops there");
    core::log("move along %s: can't get out (stood %.0f s), you're %.0f m away", game::ref(c.ped).c_str(), now - c.stoodAt, d);
    core::notify("%s can't pull out: something is in the way.", persona::name(c.ped).c_str());
    game::haltVehicle(c.vehicle, c.ped);
    c.job = {};
    c.moving = false;
    c.pull = Pull::Parked;
    c.nextHold = now + 15.0;
    return;
  }
  const bool wrongWay = !smart && left > c.moveLeft + 110.f;
  if (wrongWay || now >= c.pullUntil)
  {
    core::log("move along %s: %s (%.0f m left, it was %.0f m at best): pulls in at the next place", game::ref(c.ped).c_str(),
              wrongWay ? "the way there leads round" : "takes too long", left, c.moveLeft);
    core::notify("%s is pulling over. Pull in behind them.", persona::name(c.ped).c_str());
    pullIn(c, now);
  }
}

// A place to send them on to has been looked for (a few frames): now they're told, and go once you've said it.
void askStep(Contact& c, double now)
{
  const Ped p = c.ped;
  const pullover::Do r = pullover::step(c.job, p, c.vehicle, now);
  const bool safer = c.askSafer;
  if (r == pullover::Do::NoPlace)
  {
    c.asking = false;
    core::log("move along %s: nowhere better than here (stands %s)", game::ref(p).c_str(), pullover::describe(c.job.ride.stand).c_str());
    core::notify(mimic::on() ? "There's nowhere better near here. Use Copy my car to show them where to stop."
                             : "There's nowhere better for them to go from here.");
    return;
  }
  if (r != pullover::Do::Ready)
    return;
  c.asking = false;
  const pullrules::Slot s = c.job.ride.slot;
  const bool horn = overLoudspeaker(p);
  const char* sideWord = s.turn < 0 ? "left" : "right";
  std::string words, where;
  if (!safer)
  {
    where = "a little further up the road";
    words = horn ? "Driver, pull a little further ahead for me, and stop on the right." : "Pull a little further ahead for me, and stop on the right.";
  }
  else if (s.turn != 0)
  {
    where = core::fmt("a quieter spot off the road, on the %s", sideWord);
    words = core::fmt("%s this isn't a safe place to stop. Drive on slowly, turn off to the %s up ahead, and stop there. I'm right behind you.",
                      horn ? "Driver," : "Listen,", sideWord);
  }
  else
  {
    where = "a better place further along the road";
    words = core::fmt("%s this isn't a safe place to stop. Drive on slowly, and pull over on the right where there's more room. I'm right behind you.",
                      horn ? "Driver," : "Listen,");
  }
  core::log("move along %s: %s: %s, %.0f m on, %s", game::ref(p).c_str(), safer ? "a safer place" : "further ahead", where.c_str(), s.along,
            horn ? "over the loudspeaker" : "said to them");
  radio::youSay(words, [p, where] {
    Contact* cc = find(p);
    if (!cc || cc->copying || !canMove(p, nullptr))
      return;
    const double t = core::now();
    const Vehicle car = cc->vehicle;
    const pullrules::Slot& to = cc->job.ride.slot;
    cc->engineOff = false;
    game::unhalt(p, car);
    game::ignoreWorld(p, true);
    game::indicators(car, true, false);
    pullover::go(cc->job, t);
    cc->pull = Pull::Pulling;
    cc->moving = true;
    cc->pullSpot = game::vec(to.at.x, to.at.y, to.at.z);
    cc->movedFrom = game::pos(car);
    cc->moveLeft = game::dist2d(cc->movedFrom, cc->pullSpot);
    cc->movedAt = cc->stoodAt = cc->pullStarted = t;
    cc->pullUntil = t + std::min(160.0, 60.0 + double(to.along) / 3.0);
    cc->awayOk = t + 60.0;
    cc->badPlace.clear();
    // One who had it in mind to run: this is the moment.
    if (cc->mayBolt)
      cc->boltAfter = t + double(core::randInt(6, 14));
    core::notify("%s is driving on to %s. Follow them.", persona::name(p).c_str(), where.c_str());
  }, horn);
}

// ---- Copy my car ----
void copied(Contact& c, double now, const std::string& why)
{
  mimic::stop("");
  game::haltVehicle(c.vehicle, c.ped);
  c.copying = c.moving = false;
  c.pull = Pull::Parked;
  c.nextHold = now + 15.0;
  c.awayOk = now + 60.0;
  const pullrules::Stand s = pullover::stand(c.vehicle);
  c.badPlace = pullrules::wrong(s);
  core::log("copy my car: %s stands %s%s%s", game::ref(c.ped).c_str(), pullover::describe(s).c_str(), c.badPlace.empty() ? "" : "; not a good place: ",
            c.badPlace.c_str());
  if (!why.empty())
    core::notify("%s", why.c_str());
  else
    core::notify("%s stays here.", persona::name(c.ped).c_str());
}

void copyStep(Contact& c, double now)
{
  c.awayOk = now + 60.0;
  std::string why;
  if (!mimic::step(now, &why))
    copied(c, now, why);
}

// The car you're to follow, on the map while it moves.
void moveBlip()
{
  const Contact* c = nullptr;
  for (const Contact& o : g_list)
    if (o.moving && game::exists(o.vehicle))
      c = &o;
  if (!c || !(c->ped == g_moveBlipFor))
    game::blipRemove(g_moveBlip);
  g_moveBlipFor = c ? c->ped : Ped{};
  if (!c)
    return;
  if (!g_moveBlip)
    g_moveBlip = game::blipAdd(game::pos(c->vehicle), "blip_style_heat_vehicle", "blip_car");
  game::blipMove(g_moveBlip, game::pos(c->vehicle));
}

// Those who gave up, or were cuffed by your backup, away from you: on the map until they're with you.
struct Mark
{
  Ped ped;
  int blip = 0;
};
std::vector<Mark> g_marks;
void markAway()
{
  auto away = [](const Ped& p, float from) {
    const Contact* c = find(p);
    return c && game::exists(p) && !game::dead(p) && !game::inVehicle(p) && !transport::carrying(p) && !callouts::marked(p) && game::distTo(p) > from &&
           (c->role == Role::Custody ? backup::escorting(p) : c->role == Role::Stopped && c->highRiskAt > 0);
  };
  for (size_t i = 0; i < g_marks.size();)
    if (!away(g_marks[i].ped, 30.f))
    {
      game::blipRemove(g_marks[i].blip);
      g_marks.erase(g_marks.begin() + long(i));
    }
    else
      game::blipMove(g_marks[i].blip, game::pos(g_marks[i].ped)), ++i;
  for (const Contact& c : g_list)
    if (away(c.ped, 45.f) && std::none_of(g_marks.begin(), g_marks.end(), [&](const Mark& m) { return m.ped == c.ped; }))
      g_marks.push_back({c.ped, game::blipAdd(game::pos(c.ped), "blip_style_heat_vehicle", "blip_npc_target")});
}
} // namespace

Ped loudspeakerTarget(bool* moving)
{
  Ped best;
  float bestD = 80.f;
  for (const Contact& c : g_list)
  {
    const float d = game::exists(c.ped) ? game::distTo(c.ped) : 1e9f;
    if (d < bestD && canMove(c.ped, nullptr) && overLoudspeaker(c.ped))
    {
      bestD = d, best = c.ped;
      if (moving)
        *moving = c.moving;
    }
  }
  return best;
}

void moveAlong(const Ped& p, bool safer)
{
  std::string why;
  if (!canMove(p, &why))
  {
    core::notify("%s", why.c_str());
    return;
  }
  talk();
  if (pullover::on())
  {
    Contact* c = find(p);
    if (c->moving || c->asking)
      return;
    c->asking = true, c->askSafer = safer;
    pullover::begin(c->job, p, c->vehicle, safer, true, safer ? 25.f : 20.f, safer ? 450.f : 150.f, core::now());
    return;
  }
  const Contact* was = find(p);
  const Vehicle v = was->vehicle;
  const Vector3 from = game::pos(v);
  auto nearest = [](float x, float y, float z, safespot::Node* n) { return fleet::roadNode(game::vec(x, y, z), n); };
  const std::vector<safespot::Spot> road = safespot::follow(from.x, from.y, from.z, game::heading(v), safer ? 420.f : 120.f, nearest);
  safespot::Spot s;
  const bool found = safer ? safespot::safer(road, nearest, &s) : safespot::further(road, &s);
  Vector3 at;
  if (found)
  {
    // At its side: right of the way they drive (off the road: where the lane runs, or a little to its right).
    at = game::vec(s.node.x, s.node.y, s.node.z);
    if (s.side == 0)
    {
      alignas(16) float side[4] = {0, 0, 0, 0};
      const float rx = s.dirY, ry = -s.dirX;
      const bool curb = game::has(0x737FF61BE90B904Eull) &&
                        PATHFIND::GET_POSITION_BY_SIDE_OF_ROAD(at, -1, Any(reinterpret_cast<uintptr_t>(side))) != FALSE &&
                        game::dist2d(game::vec(side[0], side[1], side[2]), at) < 16.f &&
                        (side[0] - at.x) * rx + (side[1] - at.y) * ry > 0.5f;
      at = curb ? game::vec(side[0], side[1], side[2]) : game::vec(at.x + rx * 3.5f, at.y + ry * 3.5f, at.z);
    }
    else if (!safespot::lot(s.node))
    {
      // In from the main road: the way they come in is away from it.
      const float a = s.node.h * 0.0174533f;
      const float hx = -std::sin(a), hy = std::cos(a), ox = s.dirY * float(s.side), oy = -s.dirX * float(s.side);
      const float way = hx * ox + hy * oy >= 0.f ? 1.f : -1.f;
      at = game::vec(at.x + hy * way * 2.2f, at.y - hx * way * 2.2f, at.z);
    }
  }
  else if (!game::roadsideSpot(v, &at))
  {
    core::log("move along %s: nowhere to go (road followed for %.0f m)", game::ref(p).c_str(), road.empty() ? 0.f : road.back().along);
    core::notify("There's nowhere better for them to go from here.");
    return;
  }
  const bool horn = overLoudspeaker(p);
  const char* sideWord = s.side < 0 ? "left" : "right";
  std::string words, where;
  if (found && safer && s.side != 0)
  {
    where = core::fmt("a quieter spot off the road, on the %s", sideWord);
    words = core::fmt("%s this isn't a safe place to stop. Drive on slowly, turn off to the %s up ahead, and stop there. I'm right behind you.",
                      horn ? "Driver," : "Listen,", sideWord);
  }
  else if (safer)
  {
    where = "a better place further along the road";
    words = core::fmt("%s this isn't a safe place to stop. Drive on slowly, and pull over on the right where there's more room. I'm right behind you.",
                      horn ? "Driver," : "Listen,");
  }
  else
  {
    where = "a little further up the road";
    words = horn ? "Driver, pull a little further ahead for me, and stop on the right." : "Pull a little further ahead for me, and stop on the right.";
  }
  const float along = found ? s.along : game::dist2d(from, at);
  core::log("move along %s: %s: %s, %.0f m on (road followed for %.0f m; node limit %.0f mph, density %d, flags %X), %s", game::ref(p).c_str(),
            safer ? "a safer place" : "further ahead", where.c_str(), along, road.empty() ? 0.f : road.back().along, s.node.mph, s.node.density,
            s.node.flags, horn ? "over the loudspeaker" : "said to them");
  radio::youSay(words, [p, at, along, where] {
    Contact* c = find(p);
    if (!c || !canMove(p, nullptr))
      return;
    const double now = core::now();
    const Vehicle car = c->vehicle;
    c->engineOff = false;
    game::unhalt(p, car);
    game::ignoreWorld(p, true);
    game::indicators(car, true, false);
    if (!game::driveTo(p, car, at, 10.f, game::drive::kNormal, 2.5f))
    {
      game::haltVehicle(car, p);
      core::notify("They can't drive on.");
      return;
    }
    c->pull = Pull::Pulling;
    c->moving = true;
    c->pullSpot = at;
    c->movedFrom = game::pos(car);
    c->moveLeft = game::dist2d(c->movedFrom, at);
    c->movedAt = c->stoodAt = c->pullStarted = now;
    c->pullUntil = now + std::min(140.0, 30.0 + double(along) / 4.0);
    c->awayOk = now + 60.0;
    c->badPlace.clear();
    // One who had it in mind to run: this is the moment.
    if (c->mayBolt)
      c->boltAfter = now + double(core::randInt(6, 14));
    core::notify("%s is driving on to %s. Follow them.", persona::name(p).c_str(), where.c_str());
  }, horn);
}

void stopThere(const Ped& p)
{
  Contact* c = find(p);
  if (!c || !c->moving)
    return;
  talk();
  const bool horn = overLoudspeaker(p);
  if (c->copying)
  {
    // At once: you've put them exactly there.
    copied(*c, core::now(), "");
    radio::youSay("That's good right there. Stop the vehicle.", nullptr, horn);
    return;
  }
  if (!horn && game::distTo(p) > 25.f)
  {
    core::notify("They can't hear you from here.");
    return;
  }
  radio::youSay(horn ? "Driver, that's good right there. Stop the vehicle." : "That's good right there. Stop the car.", [p] {
    Contact* cc = find(p);
    if (!cc || !cc->moving)
      return;
    core::log("move along %s: told to stop where they are, %.0f m on", game::ref(p).c_str(),
              game::dist2d(game::pos(cc->vehicle), cc->movedFrom));
    pullIn(*cc, core::now());
  }, horn);
}

bool copying(Ped* who)
{
  if (!mimic::active())
    return false;
  if (who)
    *who = mimic::who();
  return true;
}

void copyCar(const Ped& p)
{
  Contact* c = find(p);
  if (c && c->copying)
    return stopThere(p);
  std::string why;
  if (!canMove(p, &why) || !mimic::can(c->vehicle, &why))
  {
    core::notify("%s", why.c_str());
    return;
  }
  if (c->moving || mimic::active())
    return;
  talk();
  const bool horn = overLoudspeaker(p);
  const bool line = mimic::linesUp(c->vehicle);
  radio::youSay(line ? (horn ? "Driver, pull out in front of me, then do exactly what I do." : "Pull out in front of me, then do exactly what I do.")
                     : (horn ? "Driver, copy my car. Do exactly what I do." : "Copy my car. Do exactly what I do."), [p] {
    Contact* cc = find(p);
    if (!cc || cc->moving || mimic::active() || !canMove(p, nullptr) || !mimic::can(cc->vehicle, nullptr))
      return;
    const double now = core::now();
    cc->job = {};
    cc->asking = false;
    cc->engineOff = false;
    cc->copying = cc->moving = true;
    cc->pull = Pull::Pulling;
    cc->pullSpot = cc->movedFrom = game::pos(cc->vehicle);
    cc->movedAt = cc->stoodAt = cc->pullStarted = now;
    cc->awayOk = now + 60.0;
    cc->badPlace.clear();
    if (cc->mayBolt)
      cc->boltAfter = now + double(core::randInt(6, 14));
    mimic::start(p, cc->vehicle, now);
    if (mimic::lining())
      core::notify("%s pulls out in front of you. Wait until they're lined up.", persona::name(p).c_str());
    else
      core::notify("%s copies your car from where they stand. Park behind them, facing their way, and they line up with you first.",
                   persona::name(p).c_str());
  }, horn);
}

void releaseNow(const Ped& p, bool cited);

// One line about how it ended.
void releasedNotice(const Ped& p, bool cited, bool onFoot)
{
  const std::string who = persona::name(p);
  if (cited && !g_citedFor.empty())
    core::notify(onFoot ? "%s was cited and released, on foot: %s. Their car is being towed." : "%s was cited and released: %s.",
                 who.c_str(), g_citedFor.c_str());
  else if (onFoot)
    core::notify(cited ? "%s was cited and released, on foot: their car is being towed."
                       : "%s was released, on foot: their car is being towed.", who.c_str());
  else
    core::notify(cited ? "%s was cited and released." : "%s was released.", who.c_str());
}

void release(const Ped& p, bool cited)
{
  const Contact* c = find(p);
  const bool trafficStop = c && c->role == Role::Stopped && game::exists(c->vehicle);
  cases::dealt(p, cited ? cases::Deal::Cited : cases::Deal::LetGo);
  api::emit("lpdfr.ped.released", core::fmt("{\"ped\":%s,\"name\":%s,\"cited\":%s}", api::entity(p).c_str(),
                                            api::json(persona::name(p)).c_str(), cited ? "true" : "false"));
  releaseNow(p, cited);
  // The last person of a traffic stop let go, and nothing else on (no one else stopped or in custody, no call,
  // no chase): the units who came for it go back to patrol, the K9 too.
  std::string t, w;
  float d = 0;
  bool c3 = false;
  if (trafficStop && stoppedCount() == 0 && custodyCount() == 0 && !pursuit::active() &&
      callouts::status(&t, &d, &w, &c3) < 2)
  {
    if (backup::count() > 0)
      backup::dismiss(true); // medics finish what they're doing first
    if (k9::onScene())
      k9::dismiss();
  }
}

// Let go without a car to go back to (the tow truck is there for it): they get out if they're in it and walk off.
void walkOff(const Ped& who)
{
  if (game::inVehicle(who))
    game::leaveVehicle(who);
  core::log("released %s: the tow truck has their car, they walk off", game::ref(who).c_str());
  radio::later(3.0, [who] {
    if (!game::exists(who) || find(who) || pursuit::involves(who))
      return;
    if (!game::inVehicle(who))
      game::wander(who);
    game::ignoreWorld(who, false);
    game::release(who);
  });
}

// A driver let go at the roadside: after `wait` seconds, once you're not standing at their car (up to ~20 s more),
// the left signal, a moment, then away at a calm pace; the signal goes off and the game has them again.
void leaveAfter(const Ped& who, const Vehicle& car, double wait, int tries)
{
  radio::later(wait, [who, car, tries] {
    if (find(who) || pursuit::involves(who))
      return; // stopped again (or running) since: theirs is a new story
    if (game::exists(who) && !game::dead(who) && game::exists(car) && car == tow::target())
      return walkOff(who);
    if (!game::exists(who) || !game::exists(car) || game::dead(who) || !game::inVehicle(who) ||
        game::vehicleOf(who) != car)
    {
      game::release(who);
      game::release(car);
      return;
    }
    if (game::distTo(car) < 4.5f && tries < 10)
    {
      leaveAfter(who, car, 2.0, tries + 1); // you're at the car: they wait
      return;
    }
    game::indicators(car, true, false);
    radio::later(2.0, [who, car] {
      if (find(who) || pursuit::involves(who))
        return;
      if (game::exists(who) && !game::dead(who) && game::exists(car) && car == tow::target())
        return walkOff(who);
      if (game::exists(who) && game::exists(car))
        game::resumeDriving(who, car);
      radio::later(6.0, [who, car] {
        if (find(who) || pursuit::involves(who))
          return;
        if (game::exists(car))
          game::indicators(car, false, false);
        game::release(who);
        game::release(car);
      });
    });
  });
}

void releaseNow(const Ped& p, bool cited)
{
  // Out of their cuffs first (the tick below comes back here once they're off).
  if (Contact* c = find(p))
    if (c->cuffed && (c->hands == Contact::Hands::CuffsOff || c->hands == Contact::Hands::LetGo ||
                      (!handsOn(*c) && canUncuff(p) && arrestscene::release(game::me(), p))))
    {
      if (c->hands == Contact::Hands::None)
        setHands(*c, Contact::Hands::LetGo);
      c->hands = Contact::Hands::LetGo;
      c->cited = cited;
      c->quiet = g_quietRelease;
      g_quietRelease = false;
      return;
    }
  arrestscene::cancel(p);
  sobriety::cancel(p, "You let them go.");
  sobriety::sway(p, false);
  criminals::letGo(p, cited); // while we still know who they are
  town::released(p, cited);
  if (!g_quietRelease && game::exists(p))
    radio::react(p, cited ? radio::Line::Cited : radio::Line::Released);
  g_quietRelease = false;
  Contact* c = find(p);
  const Vehicle car = c ? c->vehicle : Vehicle{};
  const bool towed = game::exists(car) && car == tow::target();
  const bool placed = c && c->role == Role::Custody && seatedIn(p, c->placedIn);
  if (c && c->cuffed)
  {
    game::uncuff(p);
    game::showCuffs(p, false);
  }
  if (game::exists(p))
  {
    if (seatedIn(p, g_lastVehicle) || placed)
      game::leaveVehicle(p);
    else if (towed)
    {
      walkOff(p);
      if (cited)
        duty::countCitation();
      releasedNotice(p, cited, true);
      forget(p);
      persona::forget(p);
      callouts::released(p);
      return;
    }
    else if (game::exists(car) && seatedIn(p, car))
    {
      // Not off the moment the ticket is handed over: they sit a while (reading it, putting it away; less for a
      // warning), wait for you to step back from the car, signal and pull out gently. Theirs again only once moving.
      const Ped who = p;
      const Vehicle theirs = car;
      leaveAfter(who, theirs, cited ? core::randFloat(9.f, 13.f) : core::randFloat(4.f, 7.f), 0);
      if (cited)
        duty::countCitation();
      releasedNotice(p, cited, false);
      forget(p);
      persona::forget(p);
      callouts::released(p);
      return;
    }
    else if (game::exists(car) && !game::inVehicle(p) && game::dist(game::pos(p), game::pos(car)) < 25.f)
    {
      // Back to their car, then away: checked for a while until they are in.
      game::enterVehicle(p, car, -1, 1.f);
      const Ped who = p;
      const Vehicle theirs = car;
      for (double t : {4.0, 8.0, 12.0, 16.0})
        radio::later(t, [who, theirs] {
          if (find(who) || pursuit::involves(who) || theirs == tow::target())
            return;
          if (game::exists(who) && game::exists(theirs) && game::inVehicle(who) && game::vehicleOf(who) == theirs &&
              game::speed(theirs) < 1.f)
            game::resumeDriving(who, theirs);
        });
    }
    else
      game::clearTasks(p, false);
    game::ignoreWorld(p, false);
    game::release(p);
  }
  if (cited)
    duty::countCitation();
  releasedNotice(p, cited, false);
  forget(p);
  persona::forget(p);
  callouts::released(p);
}

void callInArrest(bool yours)
{
  if (yours)
    radio::call("one in custody.");
  radio::say(core::fmt("Copy %s, one in custody.", radio::callsignSpoken().c_str()));
}

void arrest(const Ped& p, bool byOfficer, bool bringing, const char* who)
{
  if (!game::exists(p) || game::dead(p))
    return;
  // You cuff them yourself: out of your car, at arm's length, and they out of theirs.
  if (!byOfficer)
  {
    if (game::inVehicle(p))
      return core::notify("Order %s out of the vehicle first.", persona::name(p).c_str());
    if (!within(p) || reachFor(p, runrules::Moment::Cuffs))
      return;
    talk();
  }
  api::emit("lpdfr.ped.arrested", core::fmt("{\"ped\":%s,\"name\":%s,\"by_officer\":%s}", api::entity(p).c_str(),
                                            api::json(persona::name(p)).c_str(), byOfficer ? "true" : "false"));
  // A suspect of the call you're on: charged with what the call was about (a shoplifter with theft, not "no charges").
  {
    const std::string charge = cases::part(p) ? cases::charge(p) : callouts::chargeFor(callouts::reasonFor(p));
    std::vector<std::string>& extra = persona::conduct(p).extra;
    if (!charge.empty() && std::find(extra.begin(), extra.end(), charge) == extra.end())
      extra.push_back(charge);
  }
  persona::conduct(p).filmed = footage::recording() || (byOfficer && footage::officersRecording()); // (for the judge)
  cases::dealt(p, cases::Deal::Arrested);
  Contact& c = ensure(p, Role::Custody);
  noteEvidence(p);
  c.role = Role::Custody;
  c.pull = Pull::None;
  if (!game::exists(c.vehicle) && game::exists(c.leftCar))
    c.vehicle = c.leftCar; // the car they left in the chase: to search and tow
  game::keep(p);
  game::ignoreWorld(p, true);
  if (game::exists(c.vehicle))
    game::indicators(c.vehicle, false, false);
  // You take hold of them and put the cuffs on. (Off their knees first.)
  const Ped self = game::me();
  const bool kneeling = c.felony == Felony::Knees;
  c.felony = Felony::None; // (out of the cuffs again, they'd have gone on with it)
  c.felonyUntil = 0;
  c.hands = Contact::Hands::None;
  c.testUntil = 0;
  c.handsHigh = c.back = false; // (they hold them up until they're taken hold of)
  sobriety::cancel(p, "You're arresting them.");
  sobriety::sway(p, false);
  const bool down = !byOfficer && arrestscene::arresting(self, p); // (you brought them down and are at it)
  if (!down)
    arrestscene::cancel(p); // (an officer still at it: called away, or you take over)
  if (down)
    g_notebookUntil = 0; // (it went when you jumped at them)
  else if (!byOfficer)
    notebookAway();
  const bool played = down || (!byOfficer && game::distTo(p) < 6.f && arrestscene::start(self, p, kneeling ? 1.5 : 0.0));
  if (game::inVehicle(p) && !seatedIn(p, g_lastVehicle))
    game::leaveVehicle(p);
  else if (!down && (played ? kneeling : !game::cuffed(p)))
    game::clearTasks(p, !played);
  if (played)
  {
    c.arrestUntil = core::now() + 35.0;
    c.nextTask = c.arrestUntil;
    core::log("arrest %s: you're cuffing them", game::ref(p).c_str());
  }
  else
  {
    if (!game::cuffed(p))
      game::cuff(p);
    game::showCuffs(p, true);
    c.cuffed = game::cuffed(p);
    core::log("arrest %s: cuffed %d", game::ref(p).c_str(), c.cuffed ? 1 : 0);
    c.nextTask = core::now() + (game::inVehicle(p) ? 3.0 : 1.0);
  }
  if (bringing)
    core::notify("%s has %s in cuffs and is bringing them to you, %s away.", who, persona::name(p).c_str(),
                 core::distance(game::distTo(p)).c_str());
  else if (byOfficer)
    core::notify("%s has %s in cuffs: they're in your custody.", who, persona::name(p).c_str());
  radio::react(p, radio::Line::Arrested);
  if (!played) // (your hands are full: you call it in once the cuffs are on)
    callInArrest(!byOfficer);
}

void hold(const Ped& p, double seconds)
{
  if (Contact* c = find(p))
    c->nextTask = core::now() + seconds;
}

void handOver(const Ped& p)
{
  forget(p);
  persona::forget(p);
}

bool highRisk(const Ped& p)
{
  const Contact* c = find(p);
  return c && c->highRisk;
}

// ---- Code 5 stops ----
bool carStop(CarStop* out)
{
  const Contact* best = nullptr;
  float bestD = 150.f;
  for (const Contact& c : g_list)
    if (c.role == Role::Stopped && game::exists(c.vehicle) && game::exists(c.ped) && !game::dead(c.ped) && seatedIn(c.ped, c.vehicle) &&
        !pursuit::involves(c.ped))
      if (const float d = game::distTo(c.ped); d < bestD)
        bestD = d, best = &c;
  if (!best)
    return false;
  const double now = core::now();
  auto heard = [now](double at) { return at != 0 && now >= at; };
  out->driver = best->ped;
  out->car = best->vehicle;
  out->parked = best->pull != Pull::Pulling && !best->moving && !best->copying;
  out->plate = best->vehicleChecked && heard(best->plateHeardAt);
  out->name = best->idChecked && heard(best->nameHeardAt);
  out->fled = best->highRisk && best->highRiskAt > 0;
  out->said = best->fiveSaid;
  out->off = best->fiveOff;
  return true;
}

void codeFive(const Ped& driver, bool on)
{
  Contact* c = find(driver);
  if (!c)
    return;
  c->fiveSaid = on;
  c->fiveOff = !on;
  if (!on && c->highRisk && c->highRiskAt == 0 && game::inVehicle(driver)) // (told to get out, and still in there)
    c->highRisk = false, c->felony = Felony::None, c->calledBy = Ped{};
}

bool shutOff(const Ped& driver)
{
  Contact* c = find(driver);
  if (!c || c->role != Role::Stopped || !game::exists(c->vehicle))
    return false;
  if (nerves(driver, runrules::Moment::StepOut))
    return false; // (they'd rather drive off)
  c->engineOff = true;
  game::engine(c->vehicle, false);
  radio::react(driver, radio::Line::EngineOff);
  return true;
}

Answer calledOut(const Ped& p, const Vehicle& car, const Ped& by)
{
  if (!game::exists(p) || game::dead(p) || pursuit::involves(p) || !game::exists(car))
    return Answer::No;
  const bool isNew = !find(p);
  Contact& c = ensure(p, Role::Stopped);
  if (c.role == Role::Suspect)
    c.role = Role::Stopped;
  if (c.role != Role::Stopped || c.cuffed || handsOn(c))
    return Answer::No;
  if (isNew)
  {
    c.greeted = true;
    core::log("code 5 %s: a passenger, stopped with the car", game::ref(p).c_str());
  }
  game::keep(p);
  game::ignoreWorld(p, true);
  if (c.plan != runrules::Do::Comply)
    return Answer::Plans;
  const bool seated = game::inVehicle(p);
  if (!stalls(p, c).empty())
    return Answer::Stalls;
  if (seated && nerves(p, runrules::Moment::StepOut))
    return Answer::Plans;
  c.pull = Pull::None;
  c.calledBy = by;
  if (seated)
    game::leaveVehicle(p);
  c.nextTask = core::now() + (seated ? 3.0 : 0.0);
  if (c.plan != runrules::Do::Comply)
    return Answer::Plans; // (they get out, and then they do something else)
  c.highRisk = true;
  c.felony = Felony::Out;
  c.felonyUntil = 0;
  if (seated)
    radio::react(p, radio::Line::OrderedOut);
  return Answer::Comes;
}

At calledTo(const Ped& p)
{
  const Contact* c = find(p);
  if (!c || !game::exists(p) || game::dead(p) || pursuit::involves(p) || c->role == Role::Suspect)
    return At::Gone;
  if (c->role == Role::Custody)
    return At::Custody;
  if (game::inVehicle(p))
    return At::InCar;
  if (handsOn(*c))
    return At::Yours;
  if (c->plan != runrules::Do::Comply || !c->highRisk)
    return At::Out;
  if (!c->calledBy.valid())
    return At::Yours;
  return c->felony == Felony::Out || c->felony == Felony::WalkBack ? At::Coming : At::Here;
}

void nameRun(const Ped& p)
{
  Contact* c = find(p);
  if (!c)
    return;
  c->idChecked = true;
  c->nameHeardAt = core::now();
  persona::identify(p);
  if (game::exists(c->vehicle) && persona::of(p).license != "Valid")
    persona::conduct(p).licenseIssue = true;
  records::addPerson(p);
}

bool nameKnown(const Ped& p)
{
  const Contact* c = find(p);
  return c && c->idChecked;
}

void standEasy(const Ped& p)
{
  Contact* c = find(p);
  if (!c || c->role != Role::Stopped)
    return;
  c->highRisk = false;
  c->felony = Felony::None;
  c->felonyUntil = 0;
  c->calledBy = Ped{};
  handsDown(*c, "nothing on them");
  c->nextTask = core::now() + 2.0;
}

bool aboutToRun(const Ped& p)
{
  const Contact* c = find(p);
  return c && c->plan != runrules::Do::Comply && c->planSeen && core::now() - c->planMade > 0.7;
}

bool plateRun(const Ped& p)
{
  const Contact* c = find(p);
  return c && c->vehicleChecked;
}

Ped ownerOf(const Vehicle& v)
{
  for (const Contact& c : g_list)
    if (c.vehicle == v && game::exists(c.ped))
      return c.ped;
  return Ped{};
}

int stoppedCount(bool* traffic)
{
  // Those you stopped and haven't let go yet (still around: someone left far behind doesn't count).
  int n = 0;
  if (traffic)
    *traffic = false;
  for (const Contact& c : g_list)
    if (c.role == Role::Stopped && game::exists(c.ped) && !game::dead(c.ped) && game::distTo(c.ped) < 150.f)
    {
      ++n;
      if (traffic && game::exists(c.vehicle) && !c.highRisk)
        *traffic = true;
    }
  return n;
}

std::vector<Ped> gaveUpAway(float from)
{
  std::vector<Ped> out;
  for (const Contact& c : g_list)
    if (c.role == Role::Stopped && c.highRiskAt > 0 && !c.cuffed && game::exists(c.ped) && !game::dead(c.ped) &&
        !game::inVehicle(c.ped) && game::distTo(c.ped) > from)
      out.push_back(c.ped);
  return out;
}

int custodyCount()
{
  int n = 0;
  for (const Contact& c : g_list)
    n += c.role == Role::Custody ? 1 : 0;
  return n;
}

std::vector<Ped> withYou()
{
  std::vector<Ped> out;
  for (const Contact& c : g_list)
    if (c.role != Role::Suspect && game::exists(c.ped) && !game::dead(c.ped))
      out.push_back(c.ped);
  return out;
}

std::string plateOf(const Vehicle& v)
{
  return plates::of(v);
}

void runPlateOnScreen(const Vehicle& v)
{
  if (!game::exists(v))
    return core::notify("That car is gone.");
  // Whose stop it is, else whoever is at the wheel: as it would be over the radio.
  const Ped owner = ownerOf(v);
  const Ped p = owner.valid() ? owner : game::driverOf(v);
  const persona::VehicleRecord r = persona::vehicle(v, p);
  persona::vehicleRead(v, p);
  if (Contact* c = find(p))
    c->vehicleChecked = true, c->plateHeardAt = core::now();
  if (r.stolen && p.valid())
    persona::conduct(p).stolenVehicle = true;
  const std::string plate = plateOf(v);
  records::addVehicleRecord(r, v, plate);
  core::log("mdt: plate %s: %s, %s, %s%s", plate.c_str(), r.owner.c_str(), r.registration.c_str(), r.insurance.c_str(),
            r.stolen ? ", STOLEN" : "");
  const std::string which = plate.empty() ? std::string("that car") : plate;
  if (r.stolen)
    core::notify("MDT: %s is reported stolen.", which.c_str());
  else if (!r.ownerWanted.empty())
    core::notify("MDT: the owner of %s is wanted: %s.", which.c_str(), r.ownerWanted.c_str());
}

void runOnScreen(const Ped& p)
{
  if (!game::exists(p))
    return core::notify("They're gone.");
  if (!persona::identified(p))
    return core::notify("You don't know who this is yet: ask for their ID first.");
  const persona::Record r = persona::of(p);
  if (Contact* c = find(p))
  {
    c->idChecked = true;
    c->nameHeardAt = core::now();
    if (game::exists(c->vehicle) && r.license != "Valid")
      persona::conduct(p).licenseIssue = true;
  }
  records::addPerson(p);
  core::log("mdt: name %s %s: license %s, warrant %s", r.first.c_str(), r.last.c_str(), r.license.c_str(),
            r.warrant.empty() ? "none" : r.warrant.c_str());
  if (!r.warrant.empty())
    core::notify("MDT: %s %s has an ACTIVE WARRANT for %s.", r.first.c_str(), r.last.c_str(), r.warrant.c_str());
}

std::vector<Ped> custody()
{
  std::vector<Ped> out;
  for (const Contact& c : g_list)
    if (c.role == Role::Custody)
      out.push_back(c.ped);
  return out;
}

std::vector<Ped> custodyOnFoot()
{
  std::vector<Ped> out;
  for (const Contact& c : g_list)
    if (c.role == Role::Custody && !handsOn(c) && !seatedIn(c.ped, g_lastVehicle) && !backup::medicHas(c.ped) && !backup::medicWaiting(c.ped))
      out.push_back(c.ped);
  return out;
}

std::vector<Ped> custodyInCar()
{
  std::vector<Ped> out;
  for (const Contact& c : g_list)
    if (c.role == Role::Custody && !handsOn(c) && seatedIn(c.ped, g_lastVehicle) && !backup::medicHas(c.ped) && !backup::medicWaiting(c.ped))
      out.push_back(c.ped);
  return out;
}

// Prisoners nobody has in hand: on foot, waiting or not told anything yet, and those sitting in the car you left.
std::vector<Ped> leftBehind()
{
  std::vector<Ped> out;
  for (const Contact& c : g_list)
  {
    if (c.role != Role::Custody || !game::exists(c.ped) || game::dead(c.ped) || handsOn(c) || c.boardUntil != 0 || escort::held(c.ped) ||
        transport::loading(c.ped) || backup::seeingTo(c.ped) || backup::medicHas(c.ped))
      continue;
    const Vehicle in = seatedIn(c.ped, c.placedIn) ? c.placedIn : g_lastVehicle; // (one of yours they were put in)
    if (game::inVehicle(c.ped) ? seatedIn(c.ped, in) && game::myVehicle() != in
                               : c.hold == Hold::Stay || (c.hold == Hold::Follow && !c.told))
      out.push_back(c.ped);
  }
  return out;
}

void waitHere(const Ped& p)
{
  Contact* c = find(p);
  if (!c || c->role != Role::Custody || game::inVehicle(p))
    return;
  c->hold = Hold::Stay;
  c->told = true;
  c->nextTask = core::now() + 2.0;
  game::clearTasks(p, false);
  game::standStill(p, -1);
}

Ped interactionTarget()
{
  const double now = core::now();
  const bool onFoot = !game::inVehicle(game::me());
  if (g_cachedTarget.valid() && bookedAway(g_cachedTarget)) // (booked while you looked at them)
    g_cachedTarget = Ped{};
  const bool held = game::exists(g_cachedTarget) && !game::dead(g_cachedTarget);
  // Holding LT on someone keeps them until you let go (or walk away), whatever crosses the screen.
  if (onFoot && held && input::contextHeld() && game::distTo(g_cachedTarget) < 20.f)
    return g_cachedTarget;
  if (now - g_targetAt > 0.15)
  {
    g_targetAt = now;
    const Entity aimed = game::aimedAt();
    Ped next = computeTarget();
    // On foot the one you have stays while you still look roughly at them, unless someone else is clearly
    // more in the middle of the screen; aiming your gun at someone always takes them.
    if (onFoot && held && next != g_cachedTarget && !(game::isPed(aimed) && Ped(aimed) == next))
    {
      const float keep = footScore(g_cachedTarget, kKeepCone);
      if (keep < 1e8f && (!next.valid() || footScore(next, kPickCone) > keep - kSwitchBy))
        next = g_cachedTarget;
    }
    // In your car: nobody in front for a moment (a bend, a car between) doesn't lose the one you were behind.
    static double s_ahead = -100;
    if (next.valid())
      s_ahead = now;
    else if (!onFoot && held && now - s_ahead < 0.8 && game::distTo(g_cachedTarget) < 45.f)
      next = g_cachedTarget;
    g_cachedTarget = next;
  }
  if (!game::exists(g_cachedTarget) || game::dead(g_cachedTarget))
    return Ped{};
  return g_cachedTarget;
}

Ped vehicleToSearch(Vehicle* car)
{
  // On foot beside the car of someone you stopped or arrested, whoever is in it now: their car, them.
  if (game::inVehicle(game::me()))
    return Ped{};
  const Vector3 me = game::pos(game::me());
  float best = 6.f;
  Ped owner;
  for (const Contact& c : g_list)
  {
    if (!game::exists(c.vehicle) || !game::exists(c.ped) || game::vehicleOf(c.ped) == c.vehicle)
      continue;
    const float d = game::dist(me, game::pos(c.vehicle));
    if (d >= best)
      continue;
    best = d, owner = c.ped;
    if (car) // (the menu only asks whose it is)
      *car = c.vehicle;
  }
  return owner;
}

void searchVehicleHere()
{
  Vehicle car;
  const Ped owner = vehicleToSearch(&car);
  if (!owner.valid())
    return core::notify("Walk up to the car of someone you stopped to search it.");
  searchVehicle(owner, find(owner));
}

Ped stoppedDriverNear(float radius)
{
  Ped best;
  float bestD = radius;
  for (const Contact& c : g_list)
    if (c.role == Role::Stopped && game::exists(c.vehicle) && game::exists(c.ped))
    {
      const float d = game::distTo(c.ped);
      if (d < bestD)
        bestD = d, best = c.ped;
    }
  return best;
}

Vehicle carOfStop(const Ped& p)
{
  const Contact* c = find(p);
  return c && game::exists(c->vehicle) ? c->vehicle : Vehicle{};
}

Vehicle lastVehicle()
{
  return g_lastVehicle;
}

// A row that starts something you want to see (cuffs going on, a pat down, a test, letting them go): the menu goes with it.
// Not when nothing came of it ("Walk up to them first").
std::function<void()> watching(const Ped& p, std::function<void()> fn)
{
  return [p, fn] {
    const Contact* c = find(p);
    const bool had = c != nullptr, busy = c && handsOn(*c), custody = c && c->role == Role::Custody, asking = radio::asking();
    const bool test = c && c->testUntil != 0; // (one that waits for them to get out: not begun by this row)
    fn();
    c = find(p);
    if ((!c && had) || (c && !busy && c->hands == Contact::Hands::LetGo))
      leaveMenu(1); // (let go, or out of their cuffs for it)
    else if (c && ui::menuUp() && ((!busy && handsOn(*c)) || (!custody && c->role == Role::Custody) || (!test && c->testUntil != 0) ||
                                   (!asking && radio::asking())))
      leaveMenu(0);
  };
}

// The person page: everything you can do with this person now (also what voice commands run).
void buildPerson(const Ped& p, ui::Items& items)
{
  if (!game::exists(p) || game::dead(p))
  {
    items.push_back(ui::info("This person is gone", [] {
      return std::string();
    }));
    return;
  }
  Contact* c = find(p);
  const bool custody = c && c->role == Role::Custody;
  const bool stopped = c != nullptr && c->role == Role::Stopped;
  const bool inCar = game::inVehicle(p);
  const Vehicle car = carOf(p, c);
  const bool fleeing = pursuit::involves(p);
  const persona::Record r = persona::of(p);

  items.push_back(ui::info("Status", [p] {
    return statusOf(p);
  }));
  items.push_back(ui::info("Distance", [p] {
    return core::distance(game::distTo(p));
  }));
  if (const int id = custody && evidence::on() ? evidence::folderOf(p) : 0)
  {
    items.push_back(ui::link("Case", "What you have on them, how strong it is, and what would help.", [id] { evidencepages::openFolder(id); }));
    items.back().value = [id] { return evidence::levelText(id); };
  }
  if (c && c->idChecked)
    items.push_back(ui::colored(
        ui::info(
            "Identity",
            [r] {
              return core::fmt("%s, %d", (r.first + " " + r.last).c_str(), r.age);
            },
            r.warrant.empty() ? "No outstanding warrants." : ("Wanted for " + r.warrant + ".")),
        r.warrant.empty() ? 0u : ui::kRed));

  // What to do next, from what you know so far.
  const std::vector<Suggestion> sugg = suggestions(p);
  if (!sugg.empty())
  {
    items.push_back(ui::section("Suggested"));
    static const char* const kStay[] = {"Ask for ID", "Ask questions", "Run the plate", "Move to a safer place", "Book suspect"};
    for (const Suggestion& sg : sugg)
    {
      const bool stay = std::find(std::begin(kStay), std::end(kStay), sg.action.label) != std::end(kStay);
      items.push_back(ui::colored(ui::action(sg.action.label, sg.why, stay ? sg.action.run : watching(p, sg.action.run)), ui::kAmber));
    }
  }

  if (fleeing)
  {
    items.push_back(ui::section("Pursuit"));
    items.push_back(ui::action("Request pursuit units", "Police cars nearby join the chase.", [] {
      radio::call("I need more units on this pursuit!", [] { pursuit::requestUnits(); }, true);
    }));
    return;
  }

  if (stopped && c->highRisk && !inCar)
  {
    items.push_back(ui::section("Code 5 stop"));
    items.push_back(ui::action("Walk back to me", "They turn around, hands up, and walk backwards to you.", [p] { walkBack(p); }));
    items.push_back(ui::action("Stay there", "They stop where they are, hands up.", [p] { felonyStay(p); }));
    items.push_back(ui::action("Get on your knees", "They get down where they are (hands up if they can't).",
                               [p] { felonyKneel(p); }));
  }

  if (!custody)
  {
    items.push_back(ui::section(inCar || game::exists(car) ? "Traffic stop" : "Stop"));
    if (!stopped)
      items.push_back(ui::action(inCar ? "Pull over" : "Stop", "Order this person to stop and wait.",
                                 [p] {
                                   stop(p);
                                 }));
    if (game::exists(car))
    {
      items.push_back(ui::action("Run the plate", "Owner, registration, insurance and stolen check.",
                                 [p] {
                                   runVehicle(p, find(p));
                                 }));
      if (canMove(p, nullptr))
      {
        const bool horn = overLoudspeaker(p);
        if (c->moving)
          items.push_back(ui::action("Stop right there", "They pull in where they are now.", [p] { stopThere(p); }));
        else
        {
          items.push_back(ui::action("Move to a safer place",
                                     horn ? "Over your loudspeaker: they drive on to a side street or a lot near by, and you follow."
                                          : "They drive on to a side street or a lot near by, and you follow.",
                                     [p] { moveAlong(p, true); }));
          items.push_back(ui::action("Pull a little further ahead", "A bit further up this road, at the side.", [p] { moveAlong(p, false); }));
          if (mimic::on())
            items.push_back(ui::action("Copy my car",
                                       "They do what your patrol car does: drive and they drive, turn and they turn, back up and they back up.",
                                       [p] { copyCar(p); }));
        }
      }
      if (inCar && stopped)
        items.push_back(ui::action("Turn off the engine", "The driver switches the engine off.", [p] {
          if (Contact* cc = find(p))
          {
            talk();
            game::engine(cc->vehicle, false);
            cc->engineOff = true;
            radio::react(p, radio::Line::EngineOff);
            core::notify("%s turns off the engine.", persona::name(p).c_str());
          }
        }));
      if (inCar)
        items.push_back(ui::action("Order out", "The person gets out and waits beside it.",
                                   [p] {
                                     orderOut(p);
                                   }));
      if (inCar && stopped && codefive::on(car))
        items.push_back(ui::action(kFiveOff, "Your backup puts their guns away.", [p] { codefive::callOff(p); }));
      else if (inCar && stopped && codefive::can(p))
        items.push_back(ui::action(kFiveOn, "Your backup takes cover, guns out, and orders everyone out of the car.",
                                   [p] { codefive::declare(p); }));
      if (!inCar)
      {
        items.push_back(ui::action("Search the vehicle", "Look through the car and the trunk.", [p] {
          searchVehicle(p, find(p));
        }));
        towRow(items, car);
      }
    }
  }

  items.push_back(ui::section("Talk"));
  items.push_back(ui::action("Ask for ID", "Check their ID and run their name for warrants.",
                             [p] {
                               idCheck(p);
                             }));
  items.push_back(ui::link("Ask questions", "Where they're going, drinking, anything illegal...", [p] {
    openQuestions(p);
  }));
  if (cases::canLook(p))
    items.push_back(ui::action("Look them over", "Their hands, their clothes, their car: anything that fits the call.",
                               [p] { cases::look(p); }));
  if (sobriety::busy(p))
    items.push_back(ui::action("Stop the test", "They stay where they are, and nothing is put on file.", [p] {
      sobriety::cancel(p, "");
    }));
  else if (!custody && !(c && c->highRisk))
    items.push_back(ui::action("Field sobriety test",
                               inCar ? "They get out, then: the eyes, walk and turn, standing on one leg."
                                     : "The eyes, walk and turn, standing on one leg.",
                               watching(p, [p] { fieldTest(p); })));
  items.push_back(ui::action("Breathalyzer", "Test their blood alcohol.", watching(p, [p] { breathTest(p); })));
  if (!custody)
    items.push_back(ui::action("Hands up", inCar ? "Order the person to raise their hands."
                                                 : "They drop what they're holding and keep their hands up.", [p] {
      handsUpOrder(p);
    }));
  if (stopped && !inCar && !c->highRisk)
  {
    items.push_back(ui::action("Walk back to me", "They turn around, hands up, and walk backwards to you.", [p] { walkBack(p); }));
    if (handsup::walking(p))
      items.push_back(ui::action("Stay there", "They stop where they are, hands up.", [p] { felonyStay(p); }));
    if (c->handsHigh)
      items.push_back(ui::action("Hands down", "They put their hands down and wait.", [p] {
        if (Contact* cc = find(p))
          handsDown(*cc, "you said so");
      }));
  }
  if (!inCar)
    items.push_back(ui::action("Pat down", "Search the person for weapons and contraband.", watching(p, [p] { searchPerson(p); })));
  if (evidence::canSwab(p))
    items.push_back(ui::action("Take a DNA sample", "A swab of their cheek. The lab compares it with the blood and the weapons you find.",
                               watching(p, [p] { takeDna(p); })));

  items.push_back(ui::action("Call a medic for them",
                             custody ? "An ambulance takes them to the hospital with a police escort; they're booked there."
                                     : "An ambulance for this person.",
                             [p] {
                               backup::medic(p);
                               ui::close();
                             }));
  items.push_back(ui::section(custody ? "Custody" : "Decide"));
  if (!custody)
  {
    items.push_back(ui::action("Arrest", "Take the person into custody. They follow you.", watching(p, [p] { arrest(p); })));
    if (stopped)
      items.push_back(ui::link("Charges", "What you'd arrest them for. Add your own.", [p] {
        openCharges(p);
      }));
    if (stopped && !(c && c->highRisk))
    {
      items.push_back(ui::link("Issue a citation", "Pick a violation and write a ticket.", [p] {
        openCitation(p);
      }));
      items.push_back(ui::action("Let go with a warning", "No ticket this time.", watching(p, [p] { letOffWithWarning(p); })));
      items.push_back(ui::action("Release", "End the stop and let the person go.", watching(p, [p] { release(p, false); })));
    }
  }
  else
  {
    items.push_back(ui::link("Charges", "What they'll be booked for. Add your own.", [p] {
      openCharges(p);
    }));
    if (!game::inVehicle(p) && !handsOn(*c))
    {
      const Hold h = c->hold;
      if (h != Hold::Drag)
        items.push_back(ui::action("Take by the arm", "Hold them by the arm: they walk with you wherever you go.", [p] {
          setHold(p, Hold::Drag);
        }));
      else
        items.push_back(ui::action("Let go of the arm", "They wait where they are.", [p] {
          setHold(p, Hold::Stay);
        }));
      if (h != Hold::Follow)
        items.push_back(ui::action("Follow me", "They follow a few steps behind you.", [p] {
          setHold(p, Hold::Follow);
        }));
      if (h == Hold::Follow)
        items.push_back(ui::action("Stay here", "They wait where they are.", [p] {
          setHold(p, Hold::Stay);
        }));
      items.push_back(ui::action("Put in vehicle", "Seat them in the back of the police car you're standing next to.",
                                 [p] {
                                   putIn(p);
                                 }));
    }
    if (!handsOn(*c))
      items.push_back(ui::action("Uncuff", "Take the cuffs off. They stay detained until you let them go.", [p] {
        uncuffPerson(p);
      }));
    if (game::exists(car))
    {
      items.push_back(ui::action("Run the plate", "Owner, registration, insurance and stolen check.",
                                 [p] {
                                   runVehicle(p, find(p));
                                 }));
      towRow(items, car);
    }
    const bool seated = seatedIn(p, g_lastVehicle) || seatedIn(p, c->placedIn);
    if (seated)
      items.push_back(ui::action("Take out of your vehicle", "The suspect gets out and follows you.", [p] {
        game::leaveVehicle(p);
        if (Contact* cc = find(p))
          cc->nextTask = core::now() + 3.0;
      }));
    if (duty::canBook())
      items.push_back(ui::action("Book suspect", "Hand the suspect over at the station.", [p] {
        book(p);
        ui::pop();
      }));
    else
      items.push_back(ui::info("Book suspect", [] {
        return "drive to " + duty::stationName() + " (" + duty::stationDistance() + ")";
      }));
    if (!transport::carrying(p))
    {
      g_requestSeen[Transport] = core::now();
      items.push_back(ui::action("Request a transport unit", "Another unit takes the suspect to jail.", [] { askFor(Transport, Vehicle{}); }));
    }
    else if (transport::canCancel())
      cancelRow(items, Transport, "Cancel transport", "The transport unit goes back; your prisoners stay with you.",
                [] { radio::call("cancel that transport, I'll take them in.", [] { transport::cancel(); }); });
    if (!handsOn(*c))
      items.push_back(ui::action("Release", "Remove the handcuffs and let the person go.", watching(p, [p] { release(p, false); })));
  }
}

void openFor(const Ped& target)
{
  const Ped p = target;
  if (Contact* c = find(p))
    if (!c->greeted && !c->highRisk && c->role == Role::Stopped && game::exists(c->vehicle) && game::distTo(p) < 12.f)
    {
      c->greeted = true;
      radio::react(p, radio::Line::PulledOver);
    }
  ui::push({persona::name(p), [p](ui::Items& items) { buildPerson(p, items); }});
}

// ---- Voice ----
Ped voiceTarget()
{
  // Who you're talking to: someone right in front of you on foot, someone you're already dealing with, or the
  // driver you stopped. Anyone else around (a passer-by) doesn't take what you say off the radio.
  const Ped self = game::me();
  const Ped t = interactionTarget();
  if (game::exists(t) && !game::dead(t))
  {
    const float d = game::distTo(t);
    const Contact* c = find(t);
    if ((d < 6.f && !game::inVehicle(self)) || (c && d < std::max(10.f, reachOf(*c))))
      return t;
  }
  return stoppedDriverNear(8.f);
}

std::vector<std::string> voiceQuestions(const Ped& p)
{
  std::vector<std::string> out;
  if (!game::exists(p) || game::dead(p))
    return out;
  const Contact* c = find(p);
  const bool custody = c && c->role == Role::Custody;
  const bool stopped = c && c->role == Role::Stopped;
  for (const questions::Question& q : questions::forPed(p, stopped, custody, carOf(p, c)))
    out.push_back(q.text);
  return out;
}

double lastTalk()
{
  if (radio::asking()) // (you're still saying it)
    talk();
  return g_lastTalk;
}

bool voiceAsk(const Ped& p, const std::string& text)
{
  if (!game::exists(p) || game::dead(p))
    return false;
  const Contact* c = find(p);
  const bool custody = c && c->role == Role::Custody;
  const bool stopped = c && c->role == Role::Stopped;
  for (const questions::Question& q : questions::forPed(p, stopped, custody, carOf(p, c)))
    if (q.text == text)
    {
      ask(p, q);
      return true;
    }
  return false;
}

bool voiceAction(const Ped& p, const std::vector<std::string>& labels)
{
  if (!game::exists(p))
    return false;
  ui::Items items;
  buildPerson(p, items);
  for (const std::string& want : labels)
    for (const ui::Item& it : items)
      if (!it.header && it.select && it.label == want)
      {
        g_byVoice = true;
        it.select();
        g_byVoice = false;
        return true;
      }
  return false;
}

namespace
{
bool g_bookingWaypoint = false; // LPDFR set the map waypoint to the station for booking
double g_nextBookingCheck = 0;

// Someone in custody sitting in your car: the waypoint goes to the nearest station for booking (once), and
// it's taken off again when nobody's left to book.
void bookingWaypointTick(double now)
{
  if (now < g_nextBookingCheck)
    return;
  g_nextBookingCheck = now + 1.0;
  if (pursuit::active())
    return; // the map is the chase's: the way to the station comes after it
  static int s_routes = 0;
  if (s_routes != pursuit::routes())
  {
    s_routes = pursuit::routes();
    g_bookingWaypoint = false; // the chase's route took its place
  }
  bool seated = false, anyone = false;
  for (const Contact& c : g_list)
    if (c.role == Role::Custody && game::exists(c.ped))
    {
      anyone = true;
      seated = seated || (game::exists(g_lastVehicle) && seatedIn(c.ped, g_lastVehicle)) ||
               (game::exists(c.placedIn) && seatedIn(c.ped, c.placedIn));
    }
  if (seated && !g_bookingWaypoint && !duty::canBook())
  {
    Vector3 at;
    std::string name;
    if (duty::bookingPoint(&at, &name))
    {
      game::setWaypoint(at);
      g_bookingWaypoint = true;
      core::notify("Waypoint set to %s for booking (%s).", name.c_str(), duty::stationDistance().c_str());
      core::log("custody: booking waypoint set to %s", name.c_str());
    }
  }
  else if (g_bookingWaypoint && (!anyone || duty::canBook()))
  {
    game::clearWaypoint();
    g_bookingWaypoint = false;
  }
}
}

void tick(double now)
{
  waitingTick(now);
  bookingWaypointTick(now);
  bookedTick(now);
  booking::tick(now);
  if (now >= g_notebookUntil)
    notebookAway();
  const Vehicle mine = game::myVehicle();
  if (game::exists(mine))
    g_lastVehicle = mine;

  const Ped self = game::me();
  if (mimic::active())
    if (const Contact* cc = find(mimic::who()); !cc || !cc->copying)
      mimic::stop("no longer stopped");
  std::vector<Ped> bolting;
  std::vector<std::pair<Ped, bool>> swinging; // (TRUE: a gun)
  for (size_t i = 0; i < g_list.size();)
  {
    Contact& c = g_list[i];
    // Went along with the stop, but runs for it once you step away (back to your car, or busy elsewhere).
    if (c.mayBolt && c.role == Role::Stopped && !c.cuffed && now >= c.boltAfter && game::exists(c.ped) &&
        !game::dead(c.ped))
    {
      if (game::distTo(c.ped) > 7.f || game::inVehicle(self))
      {
        c.mayBolt = false;
        bolting.push_back(c.ped);
      }
      else
        c.boltAfter = now + 4.0; // you're right there: wait for a better moment
    }
    if (!game::exists(c.ped) || game::dead(c.ped))
    {
      if (game::exists(c.ped))
      {
        game::noteCasualty(c.ped);
        game::release(c.ped);
      }
      letCarGo(c);
      // Callouts see for themselves that the suspect is dead or gone.
      g_list.erase(g_list.begin() + long(i));
      continue;
    }
    // More police pulling up is something to think about too.
    if (c.role == Role::Stopped && now >= c.nextUnits)
    {
      c.nextUnits = now + 1.0;
      if (!c.unitsSeen && backup::nearestUnit(game::pos(c.ped)) < 30.f)
      {
        c.unitsSeen = true;
        if (now - c.since > 5.0)
          nerves(c.ped, runrules::Moment::UnitsArrive);
      }
    }
    if (c.plan != runrules::Do::Comply)
    {
      const bool gun = c.plan == runrules::Do::Gun;
      const Step step = planStep(c, now);
      if (step != Step::Nothing)
      {
        c.plan = runrules::Do::Comply;
        if (step == Step::Runs)
          bolting.push_back(c.ped);
        else
          swinging.push_back({c.ped, gun});
        ++i;
        continue;
      }
    }
    // A prisoner who lies there (knocked out, knocked over) is got back on their feet, whoever has them. (Not while a medic
    // is on their knees beside them, who does that.)
    if (backup::medicsWith(c.ped) || backup::medicHas(c.ped))
    {
      if (c.rising)
        arrestscene::cancel(c.ped);
      c.rising = false;
    }
    else if (c.role == Role::Custody && c.arrestUntil == 0 && c.hands == Contact::Hands::None)
    {
      if (arrestscene::keepUp(c.ped, now))
      {
        c.rising = true;
        ++i;
        continue;
      }
      if (c.rising)
      {
        c.rising = false;
        c.nextTask = now + 0.3;
        if (c.boardUntil != 0 && game::exists(c.placedIn) && !game::inVehicle(c.ped)) // (told to get in while they lay there)
        {
          if (const int seat = freeRearSeat(c.placedIn, c.ped); seat >= -1)
            game::enterVehicle(c.ped, c.placedIn, seat, 1.f);
          c.boardUntil = now + 7.0;
        }
        else if (c.hold == Hold::Stay && !transport::carrying(c.ped) && !game::inVehicle(c.ped))
          game::standStill(c.ped, -1);
      }
    }
    if (transport::carrying(c.ped) || backup::medicHas(c.ped))
    {
      ++i;
      continue;
    }
    if (c.arrestUntil != 0)
    {
      const arrestscene::State state = arrestscene::state(c.ped);
      if (state == arrestscene::State::Busy && now < c.arrestUntil)
      {
        ++i;
        continue;
      }
      // Broken off (you were shot at, one of you fell): the cuffs go on all the same.
      arrestscene::cancel(c.ped);
      if (!game::cuffed(c.ped))
        game::cuff(c.ped);
      game::showCuffs(c.ped, true);
      c.cuffed = game::cuffed(c.ped);
      core::log("arrest %s: %s, cuffed %d", game::ref(c.ped).c_str(),
                state == arrestscene::State::Done ? "done" : "the cuffs went on without the rest of it", c.cuffed ? 1 : 0);
      callInArrest(true);
      c.arrestUntil = 0;
      c.nextTask = now + 0.5;
    }
    if (c.hands == Contact::Hands::Swab)
    {
      const sobriety::State state = sobriety::state(c.ped);
      if (state == sobriety::State::Busy && now < c.handsUntil)
      {
        ++i;
        continue;
      }
      if (state == sobriety::State::Busy)
        sobriety::cancel(c.ped, "It took too long.");
      c.hands = Contact::Hands::None;
      c.nextTask = now + 0.5;
      if (state == sobriety::State::Done)
        swabbed(c.ped);
      else
        core::notify("You didn't get the sample. %s", sobriety::why(c.ped).c_str());
    }
    if (c.hands == Contact::Hands::Test || c.hands == Contact::Hands::Breath)
    {
      const sobriety::State state = sobriety::state(c.ped);
      if (state == sobriety::State::Busy && now < c.handsUntil)
      {
        ++i;
        continue;
      }
      const bool test = c.hands == Contact::Hands::Test;
      if (state == sobriety::State::Busy)
        sobriety::cancel(c.ped, "It took too long.");
      c.hands = Contact::Hands::None;
      c.nextTask = now + (test ? 0.5 : 4.5); // (you're putting the breathalyzer away, right in front of them)
      if (state == sobriety::State::Done)
        test ? testResult(c.ped, c, sobriety::clues(c.ped)) : breathResult(c.ped, c);
      else
        core::notify(test ? "The field test was stopped. %s" : "The breath test was stopped. %s", sobriety::why(c.ped).c_str());
    }
    if (c.testUntil != 0)
      testWaiting(c, now);
    // Drunk, and on their feet: it shows. (Not in handcuffs: they're led then.)
    if (now >= c.nextSway)
    {
      c.nextSway = now + 1.5;
      sobriety::sway(c.ped, c.role == Role::Stopped && !c.cuffed && !game::inVehicle(c.ped));
    }
    if (c.hands != Contact::Hands::None)
    {
      const arrestscene::State state = arrestscene::state(c.ped);
      if (state == arrestscene::State::Busy && now < c.handsUntil)
      {
        ++i;
        continue;
      }
      arrestscene::cancel(c.ped);
      const Contact::Hands what = c.hands;
      const bool done = state == arrestscene::State::Done;
      c.hands = Contact::Hands::None;
      c.nextTask = now + 0.5;
      const Ped who = c.ped;
      if (what == Contact::Hands::Search)
      {
        c.searched = c.searched || done;
        if (!c.highRisk)
          c.handsHigh = false; // (they turn round to you again)
        if (done)
          patDown(who);
        else
          core::notify("You didn't get to search %s.", persona::name(who).c_str());
      }
      else if (what == Contact::Hands::CuffsOff)
        uncuffed(c); // (broken off or not: they're off)
      else
      {
        const bool cited = c.cited;
        g_quietRelease = c.quiet;
        cuffsOff(c);
        releaseNow(who, cited);
      }
      continue; // (they may be off the list now)
    }
    const float d = game::distTo(c.ped);
    c.dealt = c.dealt || d < 10.f;
    // Left behind: let go. Not someone who has just given up far from you (your units caught them): the officer is
    // still cuffing them, and what they did in the chase has to stay on their record.
    // (An officer on the way to them, or five minutes to get there yourself: they're on your map.)
    // (Someone in the call you're working waits: you may be after the other one.)
    if (c.role == Role::Stopped && d > (now < c.awayOk || cases::part(c.ped) || pursuit::active() ? 600.f : 120.f) &&
        !(c.highRiskAt > 0 && (now - c.highRiskAt < 300.0 || backup::seeingTo(c.ped))))
    {
      if (c.dealt && !pursuit::active())
        core::notify("You left %s behind: they've gone.", persona::name(c.ped).c_str());
      core::log("stop %s: %.0f m from you, let go%s", game::ref(c.ped).c_str(), d, c.dealt ? "" : " (you never were with them)");
      game::ignoreWorld(c.ped, false);
      game::release(c.ped);
      letCarGo(c);
      persona::forget(c.ped);
      g_list.erase(g_list.begin() + long(i));
      continue;
    }

    // Traffic stop: the driver pulls in, then stays put until you are done.
    if (c.role == Role::Stopped && c.asking)
    {
      if (c.pull == Pull::Parked && game::exists(c.vehicle) && seatedIn(c.ped, c.vehicle))
        askStep(c, now);
      else
        c.asking = false;
    }
    if (c.role == Role::Stopped && c.copying)
      copyStep(c, now);
    else if (c.role == Role::Stopped && c.pull == Pull::Pulling && c.moving)
      movingStep(c, now, d);
    else if (c.role == Role::Stopped && c.pull == Pull::Pulling && game::exists(c.vehicle))
    {
      const bool smart = pullover::busy(c.job) && seatedIn(c.ped, c.vehicle);
      const pullover::Do did = smart ? pullover::step(c.job, c.ped, c.vehicle, now) : pullover::Do::Nothing;
      const bool done = did == pullover::Do::Parked || did == pullover::Do::NoPlace;
      if (smart)
        c.awayOk = now + 60.0, c.pullUntil += c.job.away;
      const bool slow = !smart && now - c.pullStarted > 2.5 && game::speed(c.vehicle) < 0.6f;
      const bool there = !smart && (c.pullSpot.x != 0.f || c.pullSpot.y != 0.f) &&
                         game::dist(game::pos(c.vehicle), c.pullSpot) < 4.f;
      if (slow || there || done || now >= c.pullUntil)
      {
        game::haltVehicle(c.vehicle, c.ped);
        c.job = {};
        c.pull = Pull::Parked;
        c.nextHold = now + 15.0;
        c.badPlace = placeIsBad(c.vehicle);
        core::log("traffic stop %s: parked (%s)%s%s", game::ref(c.ped).c_str(),
                  did == pullover::Do::Parked ? "in place" : done ? "found no place: where they were" : slow ? "stopped" : "timed out",
                  c.badPlace.empty() ? "" : ", not a good place: ", c.badPlace.c_str());
        std::string why;
        const bool can = canMove(c.ped, &why);
        core::log("traffic stop %s: can be sent on to another place: %s (%.0f m from you, %s, engine %.2f)", game::ref(c.ped).c_str(),
                  can ? "yes" : why.c_str(), d, overLoudspeaker(c.ped) ? "over the loudspeaker" : "by voice", game::engineHealth(c.vehicle));
      }
    }
    else if (c.role == Role::Stopped && c.pull == Pull::Parked && seatedIn(c.ped, c.vehicle) && now >= c.nextHold)
    {
      game::haltVehicle(c.vehicle, c.ped);
      c.nextHold = now + 15.0;
    }

    // Walking to a car you put them in: seat them if it takes too long (cuffed peds can be slow at doors).
    if (c.role == Role::Custody && c.boardUntil != 0)
    {
      if (game::exists(c.placedIn) && seatedIn(c.ped, c.placedIn))
        c.boardUntil = 0;
      else if (now >= c.boardUntil)
      {
        c.boardUntil = 0;
        if (game::exists(c.placedIn))
        {
          const int s = freeRearSeat(c.placedIn, c.ped);
          if (s >= -1)
            game::seatIn(c.ped, c.placedIn, s);
        }
      }
      ++i;
      continue;
    }
    // An officer of the backup or the transport unit has them by the arm.
    if (c.role == Role::Custody && escort::held(c.ped) && !(escort::by(c.ped) == self))
    {
      ++i;
      continue;
    }
    if (c.role == Role::Custody && c.hold == Hold::Drag && !game::inVehicle(c.ped))
    {
      const Vector3 here = game::pos(c.ped);
      const Vector3 want = game::offset(self, 0.45f, 0.55f, 0.f);
      const float off = game::dist2d(here, want);
      // (You asked from a few steps off, and they've come over. Not when that hand has someone else by now.)
      if (now < c.armUntil && off < 1.5f && !game::inVehicle(self) && !escort::busy(self))
      {
        c.armUntil = 0;
        c.byArm = escort::take(self, c.ped);
      }
      if (game::inVehicle(self))
      {
        // You got in a car: they come along as usual.
        escort::letGo(c.ped, "you're in a vehicle");
        c.byArm = false;
        c.hold = Hold::Follow;
      }
      else if (c.byArm && escort::held(c.ped))
      {
        ++i; // your hand is on their arm: they go where you go
        continue;
      }
      else if (c.byArm || off > 25.f)
      {
        // You needed your hands (a gun, a ladder, a fight), or lost them: they stand there until you come back for them.
        c.byArm = false;
        c.hold = Hold::Stay;
        c.nextTask = now + 1.0;
        game::clearTasks(c.ped, false);
        game::standStill(c.ped, -1);
        core::notify("You've let go of %s: they wait there.", persona::name(c.ped).c_str());
        ++i;
        continue;
      }
      else
      {
        // Without the arm (the clips aren't there, or escort_by_arm = 0): they walk at your side at your pace, and run to
        // catch up. The follow task keeps going on its own; giving it again restarts it (a stutter), so only when the pace
        // changes, when they drift further from your side than when it was given, or every 2 s anyway.
        if (off > 0.5f)
        {
          const float sp = game::speed(self);
          const float pace = (sp > 5.f || off > 3.f) ? 3.f : (sp > 1.8f || off > 1.5f) ? 2.f : 1.f;
          const bool settled = now - c.dragAt > 0.75;
          const bool paceChanged = pace != c.dragPace && settled;
          const bool drifting = off > c.dragOff + 0.75f && off > 1.2f && settled;
          if (c.nextDrag == 0 || now >= c.nextDrag || paceChanged || drifting)
          {
            game::follow(c.ped, self, game::vec(0.45f, 0.55f, 0.f), pace);
            c.nextDrag = now + 2.0;
            c.dragAt = now;
            c.dragPace = pace;
            c.dragOff = off;
          }
        }
        ++i;
        continue;
      }
    }
    // Hands up: they're really up, and stay up until you cuff them or say otherwise, with nothing in them. (Someone just
    // out of a car gets a moment to stand.)
    if (c.role == Role::Stopped && !c.cuffed && !game::inVehicle(c.ped))
    {
      const bool out = c.felony == Felony::Out && c.felonyUntil == 0;
      if ((c.highRisk ? c.felony != Felony::Knees && !out : c.handsHigh) && !backup::medicsWith(c.ped))
      {
        if (now >= c.nextInHand && c.plan == runrules::Do::Comply)
        {
          c.nextInHand = now + 0.5;
          if (handsup::weapon(handsup::inHand(c.ped)))
            disarm(c.ped);
        }
        handsup::keep(c.ped, c.back);
        c.back = handsup::backTurned(c.ped);
      }
    }
    else if (c.role == Role::Stopped && !c.highRisk)
      c.handsHigh = c.back = false;
    if (now >= c.nextTask)
    {
      if (c.role == Role::Stopped && !game::inVehicle(c.ped) && c.highRisk)
      {
        // High-risk: out of the car, walked back to you, hands up facing you until you cuff them; their car is
        // locked behind them (so they can't climb back in).
        if (game::exists(c.vehicle) && !c.carLocked && !codefive::working()) // (there may be more of them in it)
        {
          VEHICLE::SET_VEHICLE_DOORS_LOCKED(c.vehicle, 2);
          c.carLocked = true;
        }
        switch (c.felony)
        {
        case Felony::Out:
          // Just out of the car: hands up a moment beside it, then walked back to you.
          if (c.felonyUntil == 0)
          {
            raiseHands(c);
            c.felonyUntil = now + 2.5;
            c.nextTask = c.felonyUntil;
          }
          else if (c.calledBy.valid())
            walkBackTo(c);
          else
            walkBack(c.ped);
          break;
        case Felony::WalkBack:
          // (handsup.cpp has them stop a step or two from you, or when they can't get any nearer.)
          if (!handsup::walking(c.ped))
          {
            core::log("felony stop %s: walked back, %.1f m from you", game::ref(c.ped).c_str(), d);
            c.felony = Felony::Hold;
          }
          c.nextTask = now + 0.5;
          break;
        case Felony::Knees:
          felonyKneel(c.ped, true);
          break;
        default:
          c.nextTask = now + 2.0; // (hands up: above)
          break;
        }
      }
      else if (c.role == Role::Stopped && !game::inVehicle(c.ped))
      {
        // They face you while you deal with them: turned when you're close and they look away, then left
        // standing (the turn task ends on its own and they'd otherwise stand idle).
        if (c.handsHigh)
          c.nextTask = now + 1.0; // (hands up: above)
        else if (c.back)
        {
          c.back = false;
          c.turning = true;
          handsup::turnToYou(c.ped);
          c.nextTask = now + 2.0;
        }
        else if (c.turning)
        {
          c.turning = false;
          game::standStill(c.ped, -1);
          c.nextTask = now + 3.0;
        }
        else if (d < 8.f && !game::inVehicle(self) && offFacing(c.ped, self) > 35.f)
        {
          game::turnToFace(c.ped, self);
          c.turning = true;
          c.nextTask = now + 2.0;
        }
        else
        {
          game::standStill(c.ped, -1);
          c.nextTask = now + (d < 8.f ? 3.0 : 6.0);
        }
      }
      else if (c.role == Role::Custody)
      {
        const bool placed = game::exists(c.placedIn) && seatedIn(c.ped, c.placedIn);
        // Not walking to your car (any more): the next walk to it gets its own time.
        if (placed || c.hold == Hold::Stay || !game::exists(mine) || d >= 15.f || game::inVehicle(c.ped))
          c.walkInUntil = 0;
        if (placed || c.hold == Hold::Stay)
          c.nextTask = now + 2.0; // where you left them
        else if (game::exists(mine) && !seatedIn(c.ped, mine) && d < 15.f && !game::inVehicle(c.ped) && forPrisoners(mine))
        {
          // They walk to your car and get in the back (not put in from 15 m away); only if that stalls for 8 s
          // are they seated.
          const int s = freeRearSeat(mine, c.ped);
          if (s >= -1)
          {
            if (c.walkInUntil == 0)
            {
              c.walkInUntil = now + 8.0;
              c.seatCar = mine;
              c.seatTo = s;
              game::enterVehicle(c.ped, mine, s, 1.f);
            }
            else if (now > c.walkInUntil)
            {
              game::seatIn(c.ped, mine, s);
              c.walkInUntil = 0;
            }
          }
          c.nextTask = now + 1.0;
        }
        else if (game::inVehicle(c.ped) && !seatedIn(c.ped, g_lastVehicle))
        {
          // Still in their own car: get out first.
          game::leaveVehicle(c.ped);
          c.nextTask = now + 3.0;
        }
        else if (!game::inVehicle(c.ped) && !c.told && d > 2.5f && backup::canWatch(c.ped))
        {
          // You walk off without having them by the arm or telling them to come: they stay with your units.
          c.hold = Hold::Stay;
          c.nextTask = now + 2.0;
          game::clearTasks(c.ped, false);
          game::standStill(c.ped, -1);
        }
        else if (!game::inVehicle(c.ped))
        {
          c.told = c.told || d > 6.f; // (on the way with you: that goes on)
          if (d > 2.5f)
            game::follow(c.ped, self, game::vec(0.6f, -1.4f, 0.f), d > 12.f && !backup::escorting(c.ped) ? 3.f : 2.f);
          c.nextTask = now + 5.0;
        }
        else
          c.nextTask = now + 2.0;
      }
      else
        c.nextTask = now + 2.0;
    }
    ++i;
  }
  moveBlip();
  markAway();
  for (const Ped& p : bolting)
  {
    if (!find(p))
      continue;
    const bool driving = game::inVehicle(p);
    core::log("stop %s: runs for it mid-stop, %s, %.1f m from you", game::ref(p).c_str(), driving ? "in the car" : "on foot", game::distTo(p));
    core::notify("%s is making a run for it!", persona::name(p).c_str());
    takeOff(p, driving ? "Fled a traffic stop" : "Fled from a stop");
  }
  for (const auto& s : swinging)
    startFight(s.first, s.second);
  fightsTick(now);
  ridersTick(now);
}

// What has been looked at so far, for what would still help their case (evidence.cpp).
struct Looked
{
  bool searched = false, breath = false, car = false, carHere = false;
};
Looked looked(const Ped& p)
{
  Looked l;
  if (const Contact* c = find(p))
  {
    l.searched = c->searched, l.breath = c->breathTested, l.car = c->vehicleSearched;
    l.carHere = game::exists(carOf(p, c));
  }
  return l;
}

void clearAll()
{
  mimic::stop("all let go");
  g_fights.clear();
  for (const Rider& r : g_riders)
    if (game::exists(r.ped))
      game::release(r.ped);
  g_riders.clear();
  for (Contact& c : g_list)
  {
    if (game::exists(c.ped))
    {
      if (c.cuffed)
      {
        game::uncuff(c.ped);
        game::showCuffs(c.ped, false);
      }
      game::ignoreWorld(c.ped, false);
      game::clearTasks(c.ped, false);
      game::release(c.ped);
    }
    letCarGo(c);
  }
  g_list.clear();
  g_waiting = Waiting();
  notebookAway(); // (only forgetting it left you writing for good)
  if (g_bookingWaypoint && !pursuit::active()) // (nobody left to book. Kept, it took a waypoint of your own off next shift.)
    game::clearWaypoint();
  g_bookingWaypoint = false;
  game::blipRemove(g_moveBlip);
  for (Mark& m : g_marks)
    game::blipRemove(m.blip);
  g_marks.clear();
  persona::clearAll();
  // Anyone still on their way into the station goes now (in your view they are only let go).
  for (Booked& b : g_booked)
  {
    game::unclaim(b.ped);
    if (!game::exists(b.ped))
      continue;
    if (game::inSight(b.ped))
    {
      game::ignoreWorld(b.ped, false);
      game::release(b.ped);
    }
    else
      game::removePed(b.ped);
  }
  g_booked.clear();
  booking::clear();
}
}

namespace evidence
{
void takeSample(const Ped& p)
{
  contacts::takeDna(p);
}
} // namespace evidence
