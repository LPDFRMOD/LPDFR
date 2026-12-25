// People you deal with: stops on foot, traffic stops, questioning, searches, citations, arrests and booking.
#include "api.h"
#include "chargelist.h"
#include "police.h"
#include "radio.h"
#include "hud.h"
#include "fleet.h"
#include "safespot.h"

namespace transport
{
// (transport.cpp) TRUE while the unit that is coming can still be sent back: nobody is in its car yet.
bool canCancel();
void cancel();
}

namespace contacts
{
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
  double nextDrag = 0;   // when the drag walk is given again anyway (0: at once)
  double dragAt = 0;     // when it was last given
  float dragPace = 0.f;  // the pace it was given at
  float dragOff = 0.f;   // how far from the spot beside you they were then
  Role role = Role::Stopped;
  bool idChecked = false, searched = false, cuffed = false, breathTested = false, vehicleChecked = false;
  bool vehicleSearched = false, engineOff = false, greeted = false;
  double since = 0, nextTask = 0;
  double arrestUntil = 0; // the arrest animation runs until this time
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
  // Someone who went along with the stop may still run for it later, once you step away (rolled at the stop).
  bool mayBolt = false;
  double boltAfter = 0;
  bool refusedOut = false; // refused the first order out of the car
  // A suspect who gave up in a car after a chase: a high-risk stop, not a traffic stop (no 10-11, no plate run, your
  // partner covers them with a gun out).
  bool highRisk = false;
  Felony felony = Felony::None;
  double felonyUntil = 0; // the current felony step ends by this time (0: not started)
  bool turning = false;   // turned to face you last time (stand still next)
};
std::vector<Contact> g_list;
bool g_quietRelease = false; // the caller already said something (a warning)
int g_moveBlip = 0;          // on the car of a driver sent on
Ped g_moveBlipFor;
Vehicle g_lastVehicle;
Ped g_cachedTarget;
double g_targetAt = -1;
int g_citeReason = 0;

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
int freeRearSeat(const Vehicle& v, const Ped& who)
{
  for (int s : {1, 2, 0, 3, 4})
  {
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

// How well P sits in your view: degrees off the camera's line, plus a little for distance; lower is better.
// 1e9 when P is out of reach or outside CONE degrees (wider when P is right next to you).
float footScore(const Ped& p, float cone, bool los = true)
{
  if (!game::exists(p) || game::dead(p))
    return 1e9f;
  const float d = game::distTo(p);
  if (d > kFootRange)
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
  float score = angle + d * 1.5f;
  if (find(p))
    score -= 3.f; // someone you are dealing with wins a near tie
  if (los && !game::clearLos(game::me(), p))
    score += 25.f; // behind a wall or a car (a raycast: only for the few best placed)
  return score;
}

Ped computeTarget()
{
  const Ped self = game::me();
  const Entity aimed = game::aimedAt();
  if (game::isPed(aimed) && usable(aimed) && game::distTo(aimed) < 30.f)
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
    if (usable(p))
      pool.push_back(p);
  for (const Contact& c : g_list)
    if (game::exists(c.ped) && !game::dead(c.ped) && game::distTo(c.ped) < kFootRange &&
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
    return game::inVehicle(p) ? "Felony stop: in the car" : "Felony stop: hands up";
  if (c->pull == Pull::Pulling)
    return c->moving ? "Driving on to a better place to stop" : "Pulling over";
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
  return c;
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
  const float d = game::inVehicle(p) ? game::dist(game::pos(game::me()), game::pos(game::vehicleOf(p))) - 1.5f
                                     : game::distTo(p);
  if (d > reach)
  {
    core::notify("Walk up to %s first.", persona::name(p).c_str());
    return false;
  }
  return true;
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
  c = find(p);
  return c && c->role == Role::Stopped;
}

// Degrees between where P faces and the way to TARGET (0..180).
float offFacing(const Ped& p, const Entity& target)
{
  const Vector3 a = game::pos(p), b = game::pos(target);
  const float want = std::atan2(-(b.x - a.x), b.y - a.y) * 57.29578f;
  return std::fabs(std::fmod(want - game::heading(p) + 540.f, 360.f) - 180.f);
}

// Felony stop: how far from you they stop when walked back (between the cars, out of reach of their car).
constexpr float kFelonyGap = 5.f;

// Hold where they are, hands up and facing you. TASK_HANDS_UP keeps them on the spot, so it is the
// "stand still" too (a stand-still task given with it would only replace it).
void felonyStay(const Ped& p, bool quiet = false)
{
  Contact* c = find(p);
  if (!c || game::inVehicle(p))
    return;
  game::clearTasks(p, false);
  game::handsUp(p, game::me(), 8000);
  c->felony = Felony::Hold;
  c->felonyUntil = 0;
  c->nextTask = core::now() + 6.0;
  if (!quiet)
    core::notify("\"Stop right there! Hands where I can see them!\"");
}

// Walk back toward you and stop a few metres short, then hands up again. TASK_GO_TO_ENTITY (game::goTo) is the
// tried walk: the coordinate walk tasks have unverified arguments in this build.
void felonyWalkBack(const Ped& p)
{
  Contact* c = find(p);
  if (!c || !c->highRisk || c->role != Role::Stopped || game::inVehicle(p))
    return;
  if (game::distTo(p) <= kFelonyGap + 1.f)
    return felonyStay(p, true); // already close enough
  if (!game::goTo(p, game::me(), kFelonyGap, 1.f))
  {
    core::log("felony stop %s: no go-to task, held where they are", game::ref(p).c_str());
    return felonyStay(p);
  }
  core::notify("\"Walk towards me, slowly! Keep your hands up!\"");
  c->felony = Felony::WalkBack;
  c->felonyUntil = core::now() + 15.0;
  c->nextTask = core::now() + 0.5;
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
    core::notify("\"Get down on your knees!\"");
  if (!game::has(kTaskCower))
  {
    core::log("felony stop %s: no TASK_COWER, hands up instead", game::ref(p).c_str());
    return felonyStay(p, true);
  }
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
    if (r.license != "Valid")
      spoken += r.license == "None" ? " with no license on file," : " with a " + r.license + " license,";
    if (r.warrant.empty())
      spoken += r.priorArrests ? " no wants, prior arrests on file." : " clear, no wants or warrants.";
    else
    {
      spoken += " with an active warrant for " + r.warrant + ". Use caution.";
      core::notify("Dispatch: %s %s has an ACTIVE WARRANT for %s.", r.first.c_str(), r.last.c_str(), r.warrant.c_str());
    }
    radio::say(spoken);
  };
  radio::call(core::fmt("can you run a name for me? %s %s.", r.first.c_str(), r.last.c_str()), [result] {
    radio::chirp();
    radio::later(core::randFloat(2.5f, 4.0f), result);
  });
}

// What was found on them stays known, for a judge (their car may be towed by then).
void foundOn(const Ped& p, const std::vector<std::string>& things)
{
  std::vector<std::string>& found = persona::conduct(p).found;
  for (const std::string& t : things)
    if (std::find(found.begin(), found.end(), t) == found.end())
      found.push_back(t);
}

void patDown(const Ped& p)
{
  if (!within(p))
  {
    if (Contact* c = find(p))
      c->searched = false;
    return;
  }
  const persona::Record r = persona::of(p);
  radio::react(p, radio::Line::PatDown);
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
    foundOn(p, r.pockets);
  }
  ui::toast("Pat down: " + persona::name(p), lines, 9.0);
}

// The plate a car has here (the game's own can't be read): always the same one for the same car.
hud::PlateCard plateCard(const Vehicle& v, bool valid)
{
  uint64_t s = core::mix64(core::mix64(v.a) ^ v.b ^ 0x91A7E5EDull);
  auto roll = [&](int n) {
    s = core::mix64(s + 0x9E3779B97F4A7C15ull);
    return int(s % uint64_t(n));
  };
  const char* const letters = "ABCDEFGHJKLMNPQRSTUVWXYZ";
  auto L = [&] { return std::string(1, letters[roll(24)]); };
  auto N = [&] { return std::string(1, char('0' + roll(10))); };
  static const char* const kCounties[] = {"VICE-DALE COUNTY", "VICE-DALE COUNTY", "LEONARD COUNTY", "KELLY COUNTY",
                                          "GRASSRIVERS COUNTY", "MOUNT KALAGA COUNTY"};
  static const char* const kMonths[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
  hud::PlateCard pc;
  switch (roll(3))
  {
  case 0: pc.text = L() + L() + L() + " " + N() + L() + L(); break;
  case 1: pc.text = N() + N() + N() + " " + L() + L() + L(); break;
  default: pc.text = L() + N() + N() + " " + N() + L() + L(); break;
  }
  pc.county = kCounties[roll(6)];
  pc.month = kMonths[roll(12)];
  pc.expired = !valid;
  pc.year = pc.expired ? 2024 + roll(2) : 2027 + roll(2);
  return pc;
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
  const hud::PlateCard card = plateCard(v, r.registration == "Valid");
  const std::string plate = card.text;
  hud::plateCard(card, 9.0);
  const Ped who = p;
  const Vehicle car = v;
  auto result = [who, car, r, plate] {
    records::addVehicleRecord(r, car, plate);
    std::string spoken = core::fmt("%s, vehicle comes back registered to %s", radio::callsignSpoken().c_str(), r.owner.c_str());
    if (r.registration != "Valid")
      spoken += ", registration " + r.registration;
    if (r.insurance != "Insured")
      spoken += ", no insurance on file";
    if (r.stolen)
    {
      spoken += ". Be advised, the vehicle is reported stolen. Felony stop.";
      core::notify("Dispatch: the vehicle is reported stolen. Treat the driver as a felony suspect.");
    }
    else
      spoken += ", no stolen report.";
    if (!r.ownerWanted.empty())
    {
      spoken += " Be advised, the registered owner is wanted: " + r.ownerWanted + ".";
      core::notify("Dispatch: the registered owner is wanted: %s. Check who is driving.", r.ownerWanted.c_str());
    }
    radio::say(spoken);
  };
  radio::call("run a plate for me. " + radio::phonetic(plate) + ".", [result] {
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
    foundOn(p, r.trunk);
  }
  ui::toast("Vehicle search", lines, 9.0);
}

void breathalyze(const Ped& p, Contact& c)
{
  if (!within(p, 4.f))
    return;
  const persona::Record r = persona::of(p);
  c.breathTested = true;
  radio::react(p, radio::Line::Breathalyzer);
  const bool over = r.bac >= 0.08f;
  if (over && game::exists(c.vehicle))
    persona::conduct(p).dui = true;
  ui::toast("Breathalyzer: " + r.first + " " + r.last,
            {core::fmt("BAC %.3f", r.bac), over ? "Over the legal limit (0.08)." : r.bac > 0.f ? "Under the limit." : "No alcohol."},
            8.0);
}

void breathTest(const Ped& p)
{
  if (within(p, 4.f) && stoppedFirst(p))
    breathalyze(p, ensure(p, Role::Stopped));
}

void searchPerson(const Ped& p)
{
  if (!within(p))
    return;
  ensure(p, Role::Stopped).searched = true;
  patDown(p);
}

// You ask it out loud, and only then do they answer (and does what they said count).
void ask(const Ped& p, const questions::Question& q)
{
  if (radio::asking())
    return; // let them answer first
  bool changed = false;
  const std::string said = questions::deliver(p, q, &changed);
  core::log("question to %s: %s -> %s%s", persona::realName(p).c_str(), q.text.c_str(), said.c_str(),
            changed ? " (story changed)" : "");
  auto answered = [p, q, said, changed] {
    if (!game::exists(p) || game::dead(p))
      return;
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

double g_notebookUntil = 0;

// You write in your notebook for a few seconds (on foot only).
void writeNotes(double seconds)
{
  const Ped self = game::me();
  if (game::inVehicle(self))
    return;
  game::scenario(self, game::scene::kNotebook);
  g_notebookUntil = core::now() + seconds;
}

// ---- Booked at the station: they walk in ----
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

void book(const Ped& p)
{
  persona::identify(p); // fingerprinted at booking
  radio::react(p, radio::Line::Booked);
  Ped copy = p;
  const std::string who = persona::name(p);
  const std::vector<std::string> list = persona::charges(p);
  court::file(who, list, persona::of(p).priorArrests, persona::proof(p));
  ui::toast("Booked: " + who, chargelist::brief(list, 7), 10.0);
  criminals::booked(p, list);
  career::booked(list);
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
    game::removePed(copy);
  duty::countArrest();
  core::notify("%s was booked at %s.", who.c_str(), duty::stationName().c_str());
  radio::say(core::fmt("%s, copy, %s booked at %s.", radio::callsignSpoken().c_str(), who.c_str(),
                       duty::shortName(duty::stationName()).c_str()));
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

void openCitation(const Ped& p)
{
  const bool driving = game::inVehicle(p) || (find(p) && game::exists(find(p)->vehicle));
  g_citeReason = 0;
  ui::push({"Write a citation", [p, driving](ui::Items& items) {
              std::vector<std::string> reasons;
              std::string why;
              if (cases::grounds(p, &why) > 0 && !cases::charge(p).empty())
                reasons.push_back(cases::charge(p)); // what you found out they did
              if (driving)
                for (const char* r : kCiteDriving)
                  reasons.push_back(r);
              else
                for (const char* r : kCiteFoot)
                  reasons.push_back(r);
              items.push_back(ui::choice("Violation", reasons, &g_citeReason, "Pick what the citation is for."));
              items.push_back(ui::action("Hand over the citation", "Write the ticket and let the person go.",
                                         [p, reasons] {
                                           const std::string why = reasons[size_t(g_citeReason)];
                                           writeNotes(5.0);
                                           core::notify("Citation for %s: %s.", persona::name(p).c_str(), why.c_str());
                                           release(p, true);
                                           ui::pop();
                                           ui::pop();
                                         }));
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
                items.push_back(ui::action(q.text, "Ask and hear the answer.", [p, q] {
                  ask(p, q);
                }));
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
  items.push_back(ui::info("They aren't with you any more", [] { return std::string(); }));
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
}

// How a charge of yours would do in front of a judge (career mode only): what the menu says about it.
struct Backing
{
  chargelist::Proof proof;
  const char* says;
  uint32_t color;
};
Backing backing(const std::string& charge, unsigned known)
{
  switch (career::enabled() ? chargelist::proof(charge, known) : chargelist::Proof::Sure)
  {
  case chargelist::Proof::Word:
    return {chargelist::Proof::Word, " It's only your word: a judge may throw it out.", ui::kAmber};
  case chargelist::Proof::None:
    return {chargelist::Proof::None, " You have nothing to back it up: a judge will throw it out, and may report you.", ui::kRed};
  default:
    return {chargelist::Proof::Sure, career::enabled() ? " What you have on them backs it up." : "", ui::kGreen};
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
                const Backing back = backing(charge, known);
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
                    const Backing back = backing(c, known);
                    ui::Item it = ui::action(c, std::string("You added this. Select it to take it off.") + back.says,
                                             [p, c] { dropCharge(p, c); });
                    it.value = [] { return std::string("Added"); };
                    it.color = back.color;
                    items.push_back(it);
                  }
                  else
                    items.push_back(ui::info(c, [] { return std::string(); }, "On file from what happened."));
              items.push_back(ui::section("Add a charge"));
              for (const chargelist::Group& g : chargelist::groups())
                items.push_back(ui::link(g.name, g.what, [p, &g] { openChargeGroup(p, g); }));
            }});
}
}

namespace
{
// The vehicle to put someone in: yours if it is close to them, else the nearest one with a free back seat.
Vehicle vehicleFor(const Ped& p)
{
  if (game::exists(g_lastVehicle) && game::dist(game::pos(g_lastVehicle), game::pos(p)) < 9.f)
    return g_lastVehicle;
  Vehicle best;
  float bestD = 9.f;
  for (const Vehicle& v : game::nearbyVehicles(14.f, 16))
  {
    const float d = game::dist(game::pos(v), game::pos(p));
    if (d < bestD && freeRearSeat(v, p) >= -1 && !game::exists(game::driverOf(v)))
      bestD = d, best = v;
  }
  return best;
}

void putIn(const Ped& p)
{
  Contact* c = find(p);
  if (!c)
    return;
  const Vehicle v = vehicleFor(p);
  const int seat = game::exists(v) ? freeRearSeat(v, p) : -2;
  if (seat < -1)
    return core::notify("No vehicle with a free back seat next to %s.", persona::name(p).c_str());
  c->hold = Hold::Follow;
  c->placedIn = v;
  c->walkInUntil = 0;
  c->seatCar = v;
  c->seatTo = seat;
  game::clearTasks(p, false);
  if (game::enterVehicle(p, v, seat, 1.f))
    c->boardUntil = core::now() + 7.0;
  else
    game::seatIn(p, v, seat);
  c->nextTask = core::now() + 8.0;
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
  c->walkInUntil = 0;
  c->nextDrag = 0;
  c->nextTask = core::now();
  const std::string n = persona::name(p);
  if (h == Hold::Drag)
    core::notify("You take %s by the arm.", n.c_str());
  else if (h == Hold::Stay)
  {
    game::clearTasks(p, false);
    game::standStill(p, -1);
    core::notify("%s waits here.", n.c_str());
  }
  else
    core::notify("%s follows you.", n.c_str());
}

// Takes the cuffs off; the person stays detained (stopped) until you let them go.
void uncuffPerson(const Ped& p)
{
  Contact* c = find(p);
  if (!c || c->role != Role::Custody)
    return;
  if (c->arrestUntil != 0)
    return core::notify("The cuffs are still going on.");
  if (game::inVehicle(p))
    game::leaveVehicle(p);
  c->boardUntil = c->walkInUntil = 0;
  game::uncuff(p);
  game::showCuffs(p, false);
  c->cuffed = false;
  c->role = Role::Stopped;
  c->hold = Hold::Follow;
  c->placedIn = Vehicle{};
  c->nextTask = core::now() + 2.0;
  core::notify("You take the cuffs off %s. They're still detained.", persona::name(p).c_str());
}

void idCheck(const Ped& p)
{
  if (!within(p, 4.f) || !stoppedFirst(p) || radio::asking())
    return;
  radio::youSay("Can I see some ID, please?", [p] {
    if (!game::exists(p) || game::dead(p) || !within(p, 6.f))
      return;
    Contact& cc = ensure(p, Role::Stopped);
    cc.idChecked = true;
    writeNotes(4.0);
    showId(p, cc);
  });
}

void handsUpOrder(const Ped& p)
{
  if (!stoppedFirst(p))
    return;
  Contact& c0 = ensure(p, Role::Stopped);
  if (c0.role == Role::Suspect)
    c0.role = Role::Stopped; // a suspect told to put their hands up is stopped, as with stop()
  if (c0.highRisk && !game::inVehicle(p))
    c0.felony = Felony::Hold; // stops a walk back where they are
  game::keep(p);
  game::ignoreWorld(p, true);
  const bool gun = disarm(p);
  game::handsUp(p, game::me(), 15000);
  if (!gun)
    radio::react(p, radio::Line::HandsUp);
  if (Contact* cc = find(p))
    cc->nextTask = core::now() + 15.0;
}

void orderOut(const Ped& p)
{
  if (!stoppedFirst(p))
    return;
  Contact& cc = ensure(p, Role::Stopped);
  if (!game::exists(cc.vehicle))
    cc.vehicle = game::vehicleOf(p);
  // Not everyone gets out the first time: a hostile driver may refuse, a nervous one with something to
  // hide may stall. Ask again and they comply.
  if (!cc.refusedOut && !cc.highRisk && game::inVehicle(p))
  {
    const persona::Record r = persona::of(p);
    const bool hiding = r.contraband || !r.warrant.empty();
    const float odds = r.attitude == 2 ? 0.12f + float(r.nerve) / 400.f : r.attitude == 1 && hiding ? 0.08f : 0.f;
    if (core::chance(odds))
    {
      cc.refusedOut = true;
      static const char* const kHostile[] = {"I'm not getting out.", "No. I know my rights.",
                                             "For what? I'm staying right here.", "Not happening.",
                                             "You'll have to drag me out."};
      static const char* const kNervous[] = {"Do I really have to?", "Can't we just do this here?",
                                             "Why? What did I do?", "I-I'd rather stay in the car."};
      const char* said = r.attitude == 2 ? kHostile[core::randInt(0, 4)] : kNervous[core::randInt(0, 3)];
      radio::pedSay(p, said, true);
      ui::toast(persona::name(p), {std::string("\"") + said + "\"", "(Order them out again.)"}, 6.0);
      return;
    }
  }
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
  return s;
}

// Someone giving up with a gun in their hand lets go of it first (and says so, not "I'm not armed!"). TRUE when
// they had one.
bool disarm(const Ped& p)
{
  if (!game::armed(p))
    return false;
  if (game::has(0x1AFD2C98310B39A2ull))
    WEAPON::MAKE_PED_DROP_WEAPON(p, TRUE, 0, FALSE, FALSE);
  if (game::armed(p)) // still in hand: put away
    WEAPON::SET_CURRENT_PED_WEAPON(p, 0xA2719263u, TRUE, 0, FALSE, FALSE, 0);
  foundOn(p, {"Firearm in their hand"});
  persona::conduct(p).weaponFound = true;
  static const char* const kDrop[] = {"Okay, okay! I'm dropping it!", "Alright, it's down! Don't shoot!",
                                      "Gun's down! My hands are up!"};
  radio::pedSay(p, kDrop[core::randInt(0, 2)], true);
  core::log("disarm: %s drops their gun", game::ref(p).c_str());
  return true;
}

// At gunpoint: "drop it, hands up". Runners and fighters may give up; anyone else complies.
void orderSurrender(const Ped& p)
{
  core::notify("\"Police! Drop it! Hands up!\"");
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
  Contact* c = find(p);
  if (c && c->role == Role::Custody)
    return;
  const bool gun = disarm(p);
  game::clearTasks(p, !game::inVehicle(p));
  stop(p, false, true); // at gunpoint: a high-risk stop where they are (a driver stays put, no pulling over)
  if (!game::inVehicle(p))
  {
    game::handsUp(p, game::me(), 20000);
    hold(p, 20.0);
  }
  if (!gun)
    radio::react(p, radio::Line::HandsUp);
}

std::vector<ContextAction> baseActions(const Ped& p)
{
  std::vector<ContextAction> out;
  if (!game::exists(p) || game::dead(p))
    return out;
  // A weapon pointed at them: the first command is to give up.
  const Contact* held = find(p);
  if (game::aimedAt() == p && game::armed(game::me()) && !(held && held->role == Role::Custody))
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
  if (c->role == Role::Stopped)
  {
    out.push_back({"Ask for ID", [p] { idCheck(p); }});
    out.push_back({"Ask questions", [p] { openQuestions(p); }});
    if (cases::canLook(p))
      out.push_back({"Look them over", [p] { cases::look(p); }});
    if (inCar)
    {
      if (c->moving)
        out.insert(out.begin(), {"Stop right there", [p] { stopThere(p); }});
      if (!c->moving && canMove(p, nullptr))
        out.push_back({"Move to a safer place", [p] { moveAlong(p, true); }});
      out.push_back({"Order out", [p] { orderOut(p); }});
      out.push_back({"Run the plate", [p] { runVehicle(p, find(p)); }});
    }
    else
    {
      if (c->highRisk)
      {
        out.push_back({"Walk back to me", [p] { felonyWalkBack(p); }});
        out.push_back({"Stay there", [p] { felonyStay(p); }});
        out.push_back({"Get on your knees", [p] { felonyKneel(p); }});
      }
      out.push_back({"Cuff", [p] { arrest(p); }});
      out.push_back({"Pat down", [p] { searchPerson(p); }});
    }
    return out;
  }
  // In custody.
  if (inCar)
  {
    out.push_back({"Take out", [p] { takeOut(p); }});
    return out;
  }
  if (c->arrestUntil != 0)
    return out; // still being cuffed
  out.push_back({c->hold == Hold::Drag ? "Let go" : "Drag", [p] {
                   Contact* cc = find(p);
                   if (cc)
                     setHold(p, cc->hold == Hold::Drag ? Hold::Stay : Hold::Drag);
                 }});
  out.push_back({"Ask questions", [p] { openQuestions(p); }});
  out.push_back({"Charges", [p] { openCharges(p); }});
  out.push_back({"Uncuff", [p] { uncuffPerson(p); }});
  if (game::exists(vehicleFor(p)))
    out.push_back({"Put in vehicle", [p] { putIn(p); }});
  else
    out.push_back({c->hold == Hold::Stay ? "Follow me" : "Stay here", [p] {
                     Contact* cc = find(p);
                     if (cc)
                       setHold(p, cc->hold == Hold::Stay ? Hold::Follow : Hold::Stay);
                   }});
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
  const persona::Record r = persona::of(p);
  const persona::Conduct cd = persona::conduct(p);
  const Vehicle car = carOf(p, c);
  const bool driving = game::exists(car);
  const std::string call = callouts::reasonFor(p);
  auto add = [&](std::string label, std::function<void()> fn, std::string why) {
    if (out.size() < 3)
      out.push_back({{std::move(label), std::move(fn)}, std::move(why)});
  };

  if (c->role == Role::Custody)
  {
    if (knownCharges(p).empty())
      add("Charges", [p] { openCharges(p); },
          c->idChecked ? "Nothing on file: booked like this, they'd be released." : "Nothing on file that you know of yet.");
    if (duty::canBook())
      add("Book suspect", [p] { book(p); }, "You're at the station.");
    if (!game::inVehicle(p) && game::exists(vehicleFor(p)))
      add("Put in vehicle", [p] { putIn(p); }, "There's a car right here.");
    if (!transport::busy() && !duty::canBook())
      add("Request a transport unit", [] { transport::call(); }, "Hand them over and stay on patrol.");
    return out;
  }

  // Grounds for an arrest come first: running from you or fighting you is enough on its own.
  if (c->highRisk && game::inVehicle(p))
    add("Order out of the vehicle", [p] { orderOut(p); }, "High-risk stop: get them out where you can see their hands.");
  if (cd.fledVehicle || cd.fled)
    add("Arrest: evading", [p] { arrest(p); }, cd.fledVehicle ? "They fled from you in a vehicle." : "They ran from you.");
  if (cd.fought || cd.attacked)
    add("Arrest: assault", [p] { arrest(p); }, cd.fought ? "They fought you." : "They attacked someone.");
  if (c->idChecked && !r.warrant.empty())
    add("Arrest: active warrant", [p] { arrest(p); }, "Dispatch says they're wanted for " + r.warrant + ".");
  if (cd.stolenVehicle)
    add("Arrest: stolen vehicle", [p] { arrest(p); }, "The car they were driving is reported stolen.");
  if (cd.dui)
    add("Arrest: DUI", [p] { arrest(p); }, core::fmt("They blew %.3f, over the limit.", r.bac));
  if (cd.weaponFound || cd.contrabandFound)
    add("Arrest: contraband found", [p] { arrest(p); }, cd.weaponFound ? "You found a weapon on them." : "You found contraband.");
  if (!cd.added.empty())
    add("Arrest: " + cd.added.front(), [p] { arrest(p); }, "You're charging them with it.");

  std::string why;
  const int grounds = cases::grounds(p, &why);
  if (grounds == 2)
    add("Arrest: " + (cases::charge(p).empty() ? std::string("what you found out") : cases::charge(p)),
        [p] { arrest(p); }, why);
  else if (grounds == 1)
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
  if (driving && !c->breathTested && (r.bac > 0.04f || call == "dui" || call == "drunk"))
    add("Breathalyzer", [p] { breathTest(p); }, "You can smell alcohol.");
  if (!c->searched && !game::inVehicle(p) && (r.attitude == 1 || r.armed))
    add("Pat down", [p] { searchPerson(p); },
        r.armed ? "Something about the way they hold their jacket." : "They seem nervous.");
  if (driving && !c->vehicleSearched && !game::inVehicle(p) && (r.attitude == 1 || r.contraband))
    add("Search the vehicle", [p] { searchVehicle(p, find(p)); }, "They keep glancing at the car.");

  // Everything checked and nothing serious: finish the stop (not for someone who ran or fought).
  if (!c->highRisk && !cd.fled && !cd.fledVehicle && !cd.fought && !cd.attacked && c->idChecked &&
      (!driving || c->vehicleChecked) && r.warrant.empty() && !cd.dui && !cd.stolenVehicle && !cd.contrabandFound &&
      !cd.weaponFound && cd.added.empty())
  {
    if (cd.licenseIssue && grounds != 1)
      add("Issue a citation", [p] { openCitation(p); }, "They were driving without a valid license.");
    else if (driving)
      add("Let go with a warning", [p] {
            duty::countWarning();
            radio::react(p, radio::Line::Warned);
            g_quietRelease = true;
            release(p, false);
          },
          "They're clean. A warning will do.");
    else
      add("Release", [p] { release(p, false); }, "Nothing on them. Let them go.");
  }
  return out;
}

// The suggestions first, then the rest of what fits (without repeats).
std::vector<ContextAction> contextActions(const Ped& p)
{
  std::vector<ContextAction> base = baseActions(p);
  std::vector<ContextAction> out;
  // "Drop it" (at gunpoint) stays first.
  if (!base.empty() && base.front().label == "Drop it! Hands up!")
  {
    out.push_back(base.front());
    base.erase(base.begin());
  }
  for (const Suggestion& sg : suggestions(p))
    out.push_back(sg.action);
  for (const ContextAction& a : base)
  {
    bool dup = false;
    for (const ContextAction& o : out)
      dup = dup || o.label == a.label || (o.label.rfind("Arrest", 0) == 0 && a.label == "Cuff");
    if (!dup)
      out.push_back(a);
  }
  if (game::exists(p) && p != game::me())
    out.push_back({inCustody(p) ? "Call medic (hospital)" : "Call medic", [p] { backup::medic(p); }});
  return out;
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
  game::keep(p);
  game::ignoreWorld(p, true);
  const double now = core::now();
  {
    const persona::Record r = persona::of(p);
    const bool hiding = r.contraband || !r.warrant.empty() ||
                        (game::inVehicle(p) && persona::vehicle(game::vehicleOf(p), p).stolen);
    int pct = hiding ? 8 : 1;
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
    Vector3 spot;
    const bool found = game::speed(v) >= 2.f && !core::chance(0.12f) && game::roadsideSpot(v, &spot);
    if (!found || !game::driveTo(p, v, spot, std::min(8.f, std::max(4.f, game::speed(v) * pace)),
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
    core::notify("You signalled %s to pull over.", persona::name(p).c_str());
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
    core::notify("You stopped %s.", persona::name(p).c_str());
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
  const Vector3 at = game::pos(c.vehicle);
  const float left = game::dist2d(at, c.pullSpot), speed = game::speed(c.vehicle);
  c.awayOk = now + 60.0;
  c.moveLeft = std::min(c.moveLeft, left);
  if (left < 40.f)
    game::indicators(c.vehicle, false, true);
  if (speed > 1.f)
    c.stoodAt = now;
  if (left < 4.5f || (left < 14.f && now - c.stoodAt > 2.0))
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
    c.moving = false;
    c.pull = Pull::Parked;
    c.nextHold = now + 15.0;
    return;
  }
  const bool wrongWay = left > c.moveLeft + 110.f;
  if (wrongWay || now >= c.pullUntil)
  {
    core::log("move along %s: %s (%.0f m left, it was %.0f m at best): pulls in at the next place", game::ref(c.ped).c_str(),
              wrongWay ? "the way there leads round" : "takes too long", left, c.moveLeft);
    core::notify("%s is pulling over. Pull in behind them.", persona::name(c.ped).c_str());
    pullIn(c, now);
  }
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
  const bool horn = overLoudspeaker(p);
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

void releaseNow(const Ped& p, bool cited);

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
      core::notify(cited ? "%s was cited and released, on foot: their car is being towed."
                         : "%s was released, on foot: their car is being towed.",
                   persona::name(p).c_str());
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
      core::notify(cited ? "%s was cited and released." : "%s was released.", persona::name(p).c_str());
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
  core::notify(cited ? "%s was cited and released." : "%s was released.", persona::name(p).c_str());
  forget(p);
  persona::forget(p);
  callouts::released(p);
}

void arrest(const Ped& p, bool byOfficer, bool bringing)
{
  if (!game::exists(p) || game::dead(p))
    return;
  // You cuff them yourself: out of your car, at arm's length, and they out of theirs.
  if (!byOfficer)
  {
    if (game::inVehicle(p))
      return core::notify("Order %s out of the vehicle first.", persona::name(p).c_str());
    if (!within(p))
      return;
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
  if (game::inVehicle(p) && !seatedIn(p, g_lastVehicle))
    game::leaveVehicle(p);
  else
    game::clearTasks(p, true);
  const Ped self = game::me();
  if (!byOfficer && !game::inVehicle(p) && !game::inVehicle(self) && game::distTo(p) < 6.f)
  {
    // The game's arrest: you step behind the suspect and put the cuffs on.
    game::arrestAnim(self, p);
    c.arrestUntil = core::now() + 8.0;
    c.nextTask = c.arrestUntil;
    core::log("arrest %s: arrest animation started", game::ref(p).c_str());
  }
  else
  {
    game::cuff(p);
    game::showCuffs(p, true);
    c.cuffed = game::cuffed(p);
    core::log("arrest %s: cuffed %d", game::ref(p).c_str(), c.cuffed ? 1 : 0);
    c.nextTask = core::now() + (game::inVehicle(p) ? 3.0 : 1.0);
  }
  if (bringing)
    core::notify("A backup officer has %s in cuffs and is bringing them to you, %s away.", persona::name(p).c_str(),
                 core::distance(game::distTo(p)).c_str());
  else if (byOfficer)
    core::notify("A backup officer has %s in cuffs: they're in your custody.", persona::name(p).c_str());
  else
    core::notify("%s is under arrest.", persona::name(p).c_str());
  radio::react(p, radio::Line::Arrested);
  if (!byOfficer)
    radio::call("one in custody.");
  radio::say(core::fmt("Copy %s, one in custody.", radio::callsignSpoken().c_str()));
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
  return plateCard(v, true).text;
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
    c->vehicleChecked = true;
  if (r.stolen && p.valid())
    persona::conduct(p).stolenVehicle = true;
  const std::string plate = plateOf(v);
  records::addVehicleRecord(r, v, plate);
  core::log("mdt: plate %s: %s, %s, %s%s", plate.c_str(), r.owner.c_str(), r.registration.c_str(), r.insurance.c_str(),
            r.stolen ? ", STOLEN" : "");
  if (r.stolen)
    core::notify("MDT: %s is reported stolen.", plate.c_str());
  else if (!r.ownerWanted.empty())
    core::notify("MDT: the owner of %s is wanted: %s.", plate.c_str(), r.ownerWanted.c_str());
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
    if (c.role == Role::Custody && c.arrestUntil == 0 && !seatedIn(c.ped, g_lastVehicle) && !backup::medicHas(c.ped) && !backup::medicWaiting(c.ped))
      out.push_back(c.ped);
  return out;
}

std::vector<Ped> custodyInCar()
{
  std::vector<Ped> out;
  for (const Contact& c : g_list)
    if (c.role == Role::Custody && c.arrestUntil == 0 && seatedIn(c.ped, g_lastVehicle) && !backup::medicHas(c.ped) && !backup::medicWaiting(c.ped))
      out.push_back(c.ped);
  return out;
}

Ped interactionTarget()
{
  const double now = core::now();
  const bool onFoot = !game::inVehicle(game::me());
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
    if (d < best)
      best = d, owner = c.ped, *car = c.vehicle;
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

Vehicle lastVehicle()
{
  return g_lastVehicle;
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
    for (const Suggestion& sg : sugg)
    {
      const std::function<void()> run = sg.action.run;
      items.push_back(ui::colored(ui::action(sg.action.label, sg.why, [run] { run(); }), ui::kAmber));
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
    items.push_back(ui::section("Felony stop"));
    items.push_back(ui::action("Walk back to me", "They walk towards you and stop a few steps short, hands up.",
                               [p] { felonyWalkBack(p); }));
    items.push_back(ui::action("Stay there", "They stop where they are, hands up and facing you.",
                               [p] { felonyStay(p); }));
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
      items.push_back(ui::action("Run the registration", "Owner, registration, insurance and stolen check.",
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
        }
      }
      if (inCar && stopped)
        items.push_back(ui::action("Turn off the engine", "The driver switches the engine off.", [p] {
          if (Contact* cc = find(p))
          {
            game::engine(cc->vehicle, false);
            cc->engineOff = true;
            radio::react(p, radio::Line::EngineOff);
            core::notify("%s turns off the engine.", persona::name(p).c_str());
          }
        }));
      if (inCar)
        items.push_back(ui::action("Order out of the vehicle", "The person gets out and waits beside it.",
                                   [p] {
                                     orderOut(p);
                                   }));
      else
      {
        items.push_back(ui::action("Search the vehicle", "Look through the car and the trunk.", [p] {
          searchVehicle(p, find(p));
        }));
        if (!tow::busy())
          items.push_back(ui::action("Tow the vehicle", "A tow truck comes and takes their car away.",
                                     [car] {
                                       tow::call(car);
                                     }));
      }
    }
  }

  items.push_back(ui::section("Talk"));
  items.push_back(ui::action("Ask for identification", "Check their ID and run their name for warrants.",
                             [p] {
                               idCheck(p);
                             }));
  items.push_back(ui::link("Ask questions", "Where they're going, drinking, anything illegal...", [p] {
    openQuestions(p);
  }));
  if (cases::canLook(p))
    items.push_back(ui::action("Look them over", "Their hands, their clothes, their car: anything that fits the call.",
                               [p] { cases::look(p); }));
  items.push_back(ui::action("Breathalyzer", "Test their blood alcohol.", [p] {
    breathTest(p);
  }));
  if (!custody)
    items.push_back(ui::action("Hands up", "Order the person to raise their hands.", [p] {
      handsUpOrder(p);
    }));
  if (!inCar)
    items.push_back(ui::action("Pat down", "Search the person for weapons and contraband.", [p] {
      searchPerson(p);
    }));

  items.push_back(ui::action("Call a medic for them",
                             custody ? "An ambulance takes them to hospital with a police escort; they're booked there."
                                     : "An ambulance for this person.",
                             [p] {
                               backup::medic(p);
                               ui::close();
                             }));
  items.push_back(ui::section(custody ? "Custody" : "Decide"));
  if (!custody)
  {
    items.push_back(ui::action("Arrest", "Take the person into custody. They follow you.", [p] {
      arrest(p);
    }));
    if (stopped)
      items.push_back(ui::link("Charges", "What you'd arrest them for. Add your own.", [p] {
        openCharges(p);
      }));
    if (stopped && !(c && c->highRisk))
    {
      items.push_back(ui::link("Issue a citation", "Pick a violation and write a ticket.", [p] {
        openCitation(p);
      }));
      items.push_back(ui::action("Let go with a warning", "No ticket this time.", [p] {
        duty::countWarning();
        core::notify("You gave %s a verbal warning.", persona::name(p).c_str());
        radio::react(p, radio::Line::Warned);
        g_quietRelease = true;
        release(p, false);
        ui::pop();
      }));
      items.push_back(ui::action("Release", "End the stop and let the person go.", [p] {
        release(p, false);
        ui::pop();
      }));
    }
  }
  else
  {
    items.push_back(ui::link("Charges", "What they'll be booked for. Add your own.", [p] {
      openCharges(p);
    }));
    if (!game::inVehicle(p) && c->arrestUntil == 0)
    {
      const Hold h = c->hold;
      if (h != Hold::Drag)
        items.push_back(ui::action("Drag", "Hold them by the arm: they walk at your side wherever you go.", [p] {
          setHold(p, Hold::Drag);
        }));
      if (h != Hold::Follow)
        items.push_back(ui::action("Follow me", "They follow a few steps behind you.", [p] {
          setHold(p, Hold::Follow);
        }));
      if (h != Hold::Stay)
        items.push_back(ui::action("Stay here", "They wait where they are.", [p] {
          setHold(p, Hold::Stay);
        }));
      if (game::exists(vehicleFor(p)))
        items.push_back(ui::action("Put in the nearest vehicle", "Seat them in the back of the car beside them.",
                                   [p] {
                                     putIn(p);
                                   }));
    }
    if (c->arrestUntil == 0)
      items.push_back(ui::action("Uncuff", "Take the cuffs off. They stay detained until you let them go.", [p] {
        uncuffPerson(p);
      }));
    if (game::exists(car))
    {
      items.push_back(ui::action("Run the registration", "Owner, registration, insurance and stolen check of their car.",
                                 [p] {
                                   runVehicle(p, find(p));
                                 }));
      if (!tow::busy())
        items.push_back(ui::action("Tow the vehicle", "A tow truck comes and takes their car away.", [car] {
          tow::call(car);
        }));
    }
    const bool seated = seatedIn(p, g_lastVehicle);
    if (!seated && game::exists(g_lastVehicle) && game::dist(game::pos(g_lastVehicle), game::pos(p)) < 20.f)
      items.push_back(ui::action("Place in your vehicle", "Seat the suspect in the back of your vehicle.",
                                 [p] {
                                   // They walk to it and get in (seated by hand only if that stalls, as with any
                                   // car you put them in): not put in the seat from across the street.
                                   const int s = freeRearSeat(g_lastVehicle, p);
                                   Contact* cc = find(p);
                                   if (s < -1)
                                     core::notify("No free seat in your vehicle.");
                                   else if (cc && game::enterVehicle(p, g_lastVehicle, s, 1.f))
                                   {
                                     cc->hold = Hold::Follow;
                                     cc->placedIn = g_lastVehicle;
                                     cc->walkInUntil = 0;
                                     cc->seatCar = g_lastVehicle;
                                     cc->seatTo = s;
                                     cc->boardUntil = core::now() + 7.0 +
                                                      double(game::dist(game::pos(g_lastVehicle), game::pos(p)));
                                     cc->nextTask = cc->boardUntil + 1.0;
                                   }
                                   else if (!game::seatIn(p, g_lastVehicle, s))
                                     core::notify("No free seat in your vehicle.");
                                 }));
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
    if (!transport::busy())
      items.push_back(ui::action("Request a transport unit", "Another unit takes the suspect to jail.",
                                 [] {
                                   transport::call();
                                 }));
    else if (transport::canCancel())
      items.push_back(ui::action("Cancel transport", "The transport unit goes back; your prisoners stay with you.", [] {
        radio::call("cancel that transport, I'll take them in.", [] { transport::cancel(); });
      }));
    if (c->arrestUntil == 0)
      items.push_back(ui::action("Release", "Remove the handcuffs and let the person go.", [p] {
        release(p, false);
        ui::pop();
      }));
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
    if ((d < 6.f && !game::inVehicle(self)) || (known(t) && d < 10.f))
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
        it.select();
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
  bookingWaypointTick(now);
  bookedTick(now);
  if (g_notebookUntil != 0 && now >= g_notebookUntil)
  {
    g_notebookUntil = 0;
    game::clearTasks(game::me(), false);
  }
  const Vehicle mine = game::myVehicle();
  if (game::exists(mine))
    g_lastVehicle = mine;

  const Ped self = game::me();
  std::vector<Ped> bolting;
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
    if (transport::carrying(c.ped) || backup::medicHas(c.ped))
    {
      ++i;
      continue;
    }
    if (c.arrestUntil != 0)
    {
      const bool wasCuffed = game::cuffed(c.ped), arresting = game::beingArrested(c.ped);
      const bool done = wasCuffed && !arresting;
      if (!done && now < c.arrestUntil)
      {
        ++i;
        continue;
      }
      if (!game::cuffed(c.ped))
        game::cuff(c.ped);
      game::showCuffs(c.ped, true);
      c.cuffed = game::cuffed(c.ped);
      core::log("arrest %s: animation %s (cuffed before %d, still being arrested %d), cuffed %d",
                game::ref(c.ped).c_str(), done ? "finished" : "timed out", wasCuffed ? 1 : 0, arresting ? 1 : 0,
                c.cuffed ? 1 : 0);
      c.arrestUntil = 0;
      c.nextTask = now + 0.5;
    }
    const float d = game::distTo(c.ped);
    // Left behind: let go. Not someone who has just given up far from you (your units caught them): the officer is
    // still cuffing them, and what they did in the chase has to stay on their record.
    // (An officer on the way to them, or five minutes to get there yourself: they're on your map.)
    if (c.role == Role::Stopped && d > (now < c.awayOk ? 600.f : 120.f) &&
        !(c.highRiskAt > 0 && (now - c.highRiskAt < 300.0 || backup::seeingTo(c.ped))))
    {
      core::notify("You left %s behind: they've gone.", persona::name(c.ped).c_str());
      core::log("stop %s: %.0f m from you, let go", game::ref(c.ped).c_str(), d);
      game::ignoreWorld(c.ped, false);
      game::release(c.ped);
      letCarGo(c);
      persona::forget(c.ped);
      g_list.erase(g_list.begin() + long(i));
      continue;
    }

    // Traffic stop: the driver pulls in, then stays put until you are done.
    if (c.role == Role::Stopped && c.pull == Pull::Pulling && c.moving)
      movingStep(c, now, d);
    else if (c.role == Role::Stopped && c.pull == Pull::Pulling && game::exists(c.vehicle))
    {
      const bool slow = now - c.pullStarted > 2.5 && game::speed(c.vehicle) < 0.6f;
      const bool there = (c.pullSpot.x != 0.f || c.pullSpot.y != 0.f) &&
                         game::dist(game::pos(c.vehicle), c.pullSpot) < 4.f;
      if (slow || there || now >= c.pullUntil)
      {
        game::haltVehicle(c.vehicle, c.ped);
        c.pull = Pull::Parked;
        c.nextHold = now + 15.0;
        c.badPlace = placeIsBad(c.vehicle);
        core::log("traffic stop %s: parked (%s)%s%s", game::ref(c.ped).c_str(), slow ? "stopped" : "timed out",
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
    // Held by the arm: they walk at your side at your pace; if they fall behind they are pulled along.
    if (c.role == Role::Custody && c.hold == Hold::Drag && !game::inVehicle(c.ped))
    {
      if (game::inVehicle(self))
        c.hold = Hold::Follow; // you got in a car: they come along as usual
      else
      {
        const Vector3 here = game::pos(c.ped);
        const Vector3 want = game::offset(self, 0.45f, 0.55f, 0.f);
        const float off = game::dist2d(here, want);
        if (off > 25.f)
        {
          // Lost your hold on them: they come after you as usual.
          c.hold = Hold::Follow;
          c.nextTask = now;
          core::notify("You've lost hold of %s: they follow you.", persona::name(c.ped).c_str());
          ++i;
          continue;
        }
        if (off > 6.f && !game::inSight(c.ped) && std::fabs(here.z - want.z) < 1.5f)
        {
          // Stuck behind something: put beside you where you can't see it, at the height they stand at now (never in
          // the air). In your view they run to catch up.
          game::teleport(c.ped, game::vec(want.x, want.y, here.z));
          game::setHeading(c.ped, game::heading(self));
          c.nextDrag = 0;
        }
        if (off > 0.5f)
        {
          // Keep pace: walk with you, jog when you hurry or they fall behind, run when you sprint. The follow
          // task keeps going on its own; giving it again restarts it (a stutter), so only when the pace changes,
          // when they drift further from your side than when it was given, or every 2 s anyway.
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
    if (now >= c.nextTask)
    {
      if (c.role == Role::Stopped && !game::inVehicle(c.ped) && c.highRisk)
      {
        // High-risk: out of the car, walked back to you, hands up facing you until you cuff them; their car is
        // locked behind them (so they can't climb back in).
        if (game::exists(c.vehicle) && !c.carLocked)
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
            game::handsUp(c.ped, self, 3000);
            c.felonyUntil = now + 2.5;
            c.nextTask = c.felonyUntil;
          }
          else
            felonyWalkBack(c.ped);
          break;
        case Felony::WalkBack:
          // Stop a few metres short of you (or if the walk takes too long), hands up again.
          if (d <= kFelonyGap + 0.8f || now >= c.felonyUntil)
          {
            core::log("felony stop %s: walked back, %.1f m from you", game::ref(c.ped).c_str(), d);
            felonyStay(c.ped, true);
          }
          else
            c.nextTask = now + 0.5;
          break;
        case Felony::Knees:
          felonyKneel(c.ped, true);
          break;
        default:
          game::handsUp(c.ped, self, 8000);
          c.nextTask = now + 6.0;
          break;
        }
      }
      else if (c.role == Role::Stopped && !game::inVehicle(c.ped))
      {
        // They face you while you deal with them: turned when you're close and they look away, then left
        // standing (the turn task ends on its own and they'd otherwise stand idle).
        if (c.turning)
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
        else if (game::exists(mine) && !seatedIn(c.ped, mine) && d < 15.f && !game::inVehicle(c.ped))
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
        else if (!game::inVehicle(c.ped))
        {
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
    core::log("stop %s: runs for it mid-stop", game::ref(p).c_str());
    core::notify("%s is making a run for it!", persona::name(p).c_str());
    forget(p);
    if (driving)
      game::unhalt(p, game::vehicleOf(p));
    game::ignoreWorld(p, false);
    pursuit::start(p, driving ? "Fled a traffic stop" : "Fled from a stop");
  }
}

void clearAll()
{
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
}
}
