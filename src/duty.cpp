#include "police.h"
#include "radio.h"
#include "fleet.h"

namespace duty
{
bool autoCallouts = true;
int calloutMinutes = 3;
bool showPrompts = true;
bool neverWantedOnDuty = true;
bool autoStart = true;
// A patrol car parked for you when the shift starts (once LPDFR knows what your department's cars look like).
bool givePatrolCar = true;

namespace
{
bool g_on = false;
std::string g_mapStyle = "blip_style_friendly";
float g_bookingRange = 80.f;
double g_shiftStart = 0, g_nextWanted = 0;
bool g_wantedSuppressed = false;
Stats g_career, g_shift;

// A police department: where its station is, and the area code of its officers' ped models
// (s_m_x_<code>_policeambient_00). Its jurisdiction is the part of the map closer to its station than to
// any other. Positions come from the GTA VI landmarks data (CC BY 4.0, map.gtadb.org) via Kerosene's
// locations.txt and are community-placed, so a station is a booking area (booking_range) rather than a
// door. Only Hamlet's spot (z known) has a duty sergeant and locker. The model codes are matched to
// towns by name; a model that won't load falls back to Vice Beach's.
struct Station
{
  std::string name;
  float x, y, z;
  bool builtIn = false;
  const char* code = "vb";
  bool bookable = true; // false: a jurisdiction centre with no known station building
  bool locker = false;  // a duty sergeant stands here (needs a known height)
  bool area = true;     // has a jurisdiction (the Highway Patrol's headquarters doesn't: the roads are theirs)
  int blip = 0, mapBlip = 0;
  Ped sergeant;
  double nextSpawn = 0, nextTask = 0;
  bool facing = false;
  int deferred = 0; // times the sergeant wasn't made because you were looking at his post from close by
};
const char* const kSergeantModel = "s_m_x_vc_policedispatch_00";
std::vector<Station> g_stations = {
    {"Hamlet Police Department", -2646.4f, -3536.8f, 10.4f, true, "ha", true, true},
    {"Vice City Police Department", -1252.6f, -1412.4f, 0.f, true, "vc"},
    {"Vice Beach Police Department", 1494.9f, 400.2f, 0.f, true, "vb"},
    {"Vice Beach Police (Washington Beach)", 1383.1f, 2579.0f, 0.f, true, "vb"},
    {"Capri Police Department", -7041.9f, 192.6f, 0.f, true, "ca"},
    {"Belville Police Department", -1451.8f, 2860.5f, 0.f, true, "bv"},
    {"Leonard County Sheriff's Office", -1568.0f, 2538.1f, 0.f, true, "lc"},
    {"Leonard County Sheriff (Waning Sands)", -26.3f, 4260.8f, 0.f, true, "lc"},
    {"Waning Sands Police Department", 144.2f, 4109.0f, 0.f, true, "ws"},
    {"Ambrosia Police Department", -2838.8f, 4266.2f, 0.f, true, "ab"},
    {"Watson Bay Police Department", -4989.0f, -3375.9f, 0.f, true, "wb"},
    {"Kelly County Sheriff (State Prison)", -5045.4f, 1822.2f, 0.f, true, "kc"},
    // Port Gellhorn, Lummox and Mariana had only the county's label on the map: GTADB's landmarks (map.gtadb.org,
    // CC BY 4.0) give the buildings. Port Gellhorn's police department and Mariana's sheriff's office are there;
    // Lummox has no sheriff's office in it (nor in VISE's list), and its one police building is the Highway Patrol's
    // headquarters, where Lummox deputies start.
    {"Port Gellhorn Police Department", -6239.0f, 3120.5f, 0.f, true, "pg", false},
    {"Lummox County Sheriff (Highway Patrol HQ)", -2529.1f, 7934.0f, 25.1f, true, "lx", false},
    {"Mariana County Sheriff's Office", -3980.7f, -2441.0f, 0.f, true, "mc", false},
    // The agencies with no station above, at their buildings in the game's own location list (VISE's world POI
    // catalog): the Vice-Dale Police Dept., Key Lento's police impound, the Highway Patrol's headquarters.
    {"Vice-Dale Police Department", -793.5f, 804.2f, 5.6f, true, "vd"},
    {"Key Lento Police Department", -2779.9f, -6201.7f, 3.4f, true, "kl"},
    {"Leonida Highway Patrol", -2529.1f, 7934.0f, 25.1f, true, "hp", true, false, false},
};
// Every agency you can work for: the stations' departments, plus those with no station building of their own (you
// book at the nearest station). code: their officers' model code (s_m_x_<code>_...). Officer codes and agencies,
// one to one: vc Vice City, vb Vice Beach, vd Vice-Dale, bv Belville, ca Capri, ws Waning Sands, ab Ambrosia, wb Watson
// Bay, kl Key Lento, pg Port Gellhorn, ha Hamlet, lc Leonard, lx Lummox, mc Mariana, kc Kelly (the 15 codes of the
// game's police officers and the 15 departments its police liveries name). The Highway Patrol's troopers ("hp" here)
// are two models the game has no name for: the man CA1803977EEBCB17 (police badge, duty pants and the trooper's
// campaign hat, Kerosene's wardrobe research) and the woman B647837703BBC0BB (the same hat).
struct Agency
{
  const char* name;
  const char* code;
};
// (All of them have a station now; kept for an agency added without one.)
const std::vector<Agency> kExtraAgencies = {};
const char* const kDefaultDepartment = "Vice City Police Department";
const std::pair<const char*, const char*> kShortNames[] = {
    {"Vice-Dale Police Department", "Vice-Dale PD"},
    {"Key Lento Police Department", "Key Lento PD"},
    {"Leonida Highway Patrol", "Highway Patrol"},
    {"Hamlet Police Department", "Hamlet PD"},
    {"Vice City Police Department", "Vice City PD"},
    {"Vice Beach Police Department", "Vice Beach PD"},
    {"Vice Beach Police (Washington Beach)", "Vice Beach PD"},
    {"Capri Police Department", "Capri PD"},
    {"Belville Police Department", "Belville PD"},
    {"Leonard County Sheriff's Office", "Leonard Co. Sheriff"},
    {"Leonard County Sheriff (Waning Sands)", "Leonard Co. Sheriff"},
    {"Waning Sands Police Department", "Waning Sands PD"},
    {"Ambrosia Police Department", "Ambrosia PD"},
    {"Watson Bay Police Department", "Watson Bay PD"},
    {"Kelly County Sheriff (State Prison)", "Kelly Co. Sheriff"},
    {"Port Gellhorn Police Department", "Port Gellhorn PD"},
    {"Lummox County Sheriff's Office", "Lummox Co. Sheriff"},
    {"Lummox County Sheriff (Highway Patrol HQ)", "Lummox Co. Sheriff"},
    {"Mariana County Sheriff's Office", "Mariana Co. Sheriff"},
};
int g_gender = 0; // 0 male, 1 female, 2 random

// People treat you as a police officer while you're on duty: every relationship group seen around you
// (civilians, gangs, the police) is set to "respect" with yours, both ways, and back to neutral after.
constexpr int kRespect = 1, kNeutral = 3;
std::vector<std::pair<Hash, Hash>> g_respected; // (their group, your group)
double g_nextRespect = 0;

// The patrol car model picked on the go-on-duty page (0: any of the agency's).
uint64_t g_startCar = 0;
// Your patrol car for the shift, parked at the curb where you went on duty.
Vehicle g_patrolCar;
int g_patrolBlip = 0;

// Somebody in any seat of it.
bool occupied(const Vehicle& v)
{
  const int seats = game::passengerSeats(v);
  for (int seat = -1; seat < (seats < 0 ? 3 : seats); ++seat)
    if (game::exists(VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, seat)))
      return true;
  return false;
}

// A patrol car you no longer have: taken out of the world, or left in it (a car of the world's from now on) when
// somebody sits in it, you're looking at it or it's the last car you drove.
void retireCar(Vehicle v)
{
  if (!game::exists(v))
    return;
  const bool stays = occupied(v) || game::inSight(v) || v == contacts::lastVehicle() || game::myVehicle() == v;
  core::log("patrol car: %s %s", game::ref(v).c_str(), stays ? "left where it is" : "taken away");
  if (stays || !game::removeVehicle(v))
    game::release(v);
}

void removePatrolCar()
{
  game::blipRemove(g_patrolBlip);
  retireCar(g_patrolCar);
  g_patrolCar = Vehicle{};
}

// The new car is made first: the one you had is only given up once there's another. FALSE: none could be made.
bool spawnPatrolCar()
{
  const Vehicle old = g_patrolCar;
  const Vector3 here = game::pos(game::me());
  Vector3 at;
  float heading = 0.f;
  // The nearest stretch of road you aren't looking at (the car is built hidden and then shown: it used to appear in
  // front of you); in your view only when there's no other.
  bool found = false;
  for (float away : {14.f, 30.f, 45.f})
  {
    Vector3 p;
    float h = 0.f, sx = 0.f, sy = 0.f;
    if (!fleet::roadNear(here, away, &p, &h))
      continue;
    // Pulled in to the right-hand curb, facing along the road.
    const float a = h * 0.0174533f;
    p = game::vec(p.x + std::cos(a) * 3.2f, p.y + std::sin(a) * 3.2f, p.z);
    // Clear of the car you have: a length further along the road, away from it.
    if (game::exists(old) && game::dist2d(p, game::pos(old)) < 7.f)
    {
      const Vector3 o = game::pos(old);
      const float fx = -std::sin(a), fy = std::cos(a);
      const float along = (p.x - o.x) * fx + (p.y - o.y) * fy >= 0.f ? 8.f : -8.f;
      p = game::vec(p.x + fx * along, p.y + fy * along, p.z);
    }
    const bool inView = game::screenPos(game::vec(p.x, p.y, p.z + 0.8f), &sx, &sy);
    if (!found || !inView)
      at = p, heading = h;
    found = true;
    if (!inView)
      break;
  }
  if (!found)
  {
    core::log("patrol car: no road near you");
    return false;
  }
  const std::string code = departmentKey();
  std::vector<fleet::Model> models =
      fleet::forDepartment(code, departmentCode(), department().find("Sheriff") != std::string::npos);
  // The car picked on the go-on-duty page first.
  if (g_startCar)
  {
    std::stable_partition(models.begin(), models.end(), [](const fleet::Model& m) { return m.key == g_startCar; });
    if (models.empty() || models.front().key != g_startCar)
      for (const fleet::Model& m : fleet::agencyModels(code))
        if (m.key == g_startCar)
          models.insert(models.begin(), m);
  }
  const Vehicle made = fleet::spawnVehicle(models, at, heading, code, departmentCode());
  if (!game::exists(made))
  {
    core::log("patrol car: none could be made");
    return false;
  }
  removePatrolCar(); // the one you had
  g_patrolCar = made;
  game::keep(g_patrolCar);
  // Built like the backup cars (the real car's look, light bar, sirens), out of sight until it's whole.
  fleet::buildHidden(g_patrolCar);
  VEHICLE::SET_VEHICLE_DOORS_LOCKED(g_patrolCar, 1);
  fleet::keyless(g_patrolCar);
  g_patrolBlip = game::blipAdd(game::pos(g_patrolCar), "blip_style_personal_vehicle", "blip_car");
  core::notify("Your patrol car is being parked %s away (marked on the map): ready in a few seconds.",
               core::distance(game::distTo(g_patrolCar)).c_str());
  if (!fleet::agencyKnown(code) && fleet::savedCount(code) == 0)
    core::notify("Doesn't look like one of theirs? Get into a real one near the station: LPDFR copies its look.");
  return true;
}

} // namespace
Station* homeStation();
namespace
{

// At the start of a shift: your car is parked for you once LPDFR has your department's real cars on file
// (learned from the station lot, or saved in the livery lab). Until then a made-up car could have any
// livery and paint, so you take one from the lot, and LPDFR learns from it.
// TRUE once a real car of the department was learned (lab rolls alone don't count: they can be off).
bool knowsRealCars(const std::string& code)
{
  core::Ini ini;
  ini.load(core::iniPath());
  return ini.geti("real_cars_" + code, 0) != 0 && fleet::savedCount(code) > 0;
}

void offerPatrolCar()
{
  const std::string code = departmentKey();
  if (!givePatrolCar)
  {
    core::notify("Take a patrol car from the station lot.");
    return;
  }
  if (knowsRealCars(code) || fleet::agencyKnown(code))
  {
    if (spawnPatrolCar())
      return;
  }
  core::notify("Take a patrol car from the station lot. LPDFR copies its look, and from your next shift a car "
               "like it is parked for you.");
}

// Getting into one of the game's own police cars near your station: its exact look (livery, paint, light
// bar) is saved for your department. Your patrol car, backup and transport are then built like it.
void learnTick(double now)
{
  static Vehicle s_tried;
  static double s_next = 0;
  if (!g_on || now < s_next)
    return;
  s_next = now + 1.0;
  const Station* home = homeStation();
  // No car learned with its full part list yet: one of the real police cars parked at the station is read as you
  // walk by (no need to get in).
  static std::vector<Vehicle> s_looked;
  if (home && !fleet::hasFullLook(departmentKey()) && !fleet::agencyKnown(departmentKey()) &&
      game::dist(game::pos(game::me()), game::vec(home->x, home->y, home->z)) < 300.f)
  {
    constexpr uint64_t kLawVehicle = 0x1A222320871FDED3ull;
    for (const Vehicle& c : game::nearbyVehicles(80.f, 32))
    {
      if (c == g_patrolCar || std::find(s_looked.begin(), s_looked.end(), c) != s_looked.end() ||
          !game::has(kLawVehicle) || !(vh::invoke<uint64_t>(kLawVehicle, c) & 0xFF))
        continue;
      s_looked.push_back(c);
      if (fleet::learnRealCar(c, departmentKey(), false))
      {
        save();
        core::log("fleet: learned the full part list from a police car parked at the station");
        break;
      }
    }
  }
  const Vehicle v = game::myVehicle();
  if (!game::exists(v) || v == s_tried || v == g_patrolCar)
    return;
  // An agency whose cars are known from the game's data isn't learned from cars you get into (a half-built car of
  // LPDFR's own was once copied that way, and every backup car came out in its factory paint). "Save the car I'm
  // in" still saves one on purpose.
  if (fleet::agencyKnown(departmentKey()))
    return;
  if (!home || game::dist(game::pos(v), game::vec(home->x, home->y, home->z)) > 300.f)
    return;
  s_tried = v;
  const std::string code = departmentKey();
  // The first real car replaces cars saved before from lab rolls (they could have the wrong paint).
  core::Ini ini;
  ini.load(core::iniPath());
  const bool first = ini.geti("real_cars_" + code, 0) == 0;
  if (!fleet::learnRealCar(v, code, first))
    return;
  save();
  ini.load(core::iniPath());
  ini.seti("real_cars_" + code, 1);
  ini.save(core::iniPath());
  if (first)
    core::notify("Got it: %s cars are built like this one now. Your patrol car (from the next shift), backup "
                 "and transport will match it.", shortName(department()).c_str());
  else
    core::notify("This look is saved too: %s units now use %d looks.", shortName(department()).c_str(),
                 fleet::savedCount(code));
}

// How group a feels about group b, one way only: they respect you, but you stay neutral toward them
// (both ways made everyone your friend, and the game won't let you punch a friend).
void setRelation(int rel, Hash a, Hash b)
{
  PED::SET_RELATIONSHIP_BETWEEN_GROUPS(rel, a, b);
}

void respectTick(double now)
{
  if (now < g_nextRespect)
    return;
  g_nextRespect = now + 3.0;
  const Hash mine = PED::GET_PED_RELATIONSHIP_GROUP_HASH(game::me());
  if (!mine)
    return;
  std::vector<Hash> groups = {core::joaat("COP")};
  for (const Ped& p : game::nearbyPeds(70.f, 40))
  {
    const Hash g = PED::GET_PED_RELATIONSHIP_GROUP_HASH(p);
    if (g && g != mine && std::find(groups.begin(), groups.end(), g) == groups.end())
      groups.push_back(g);
  }
  // Only the police respect you (they leave a fellow officer alone). Everyone else stays neutral: a group that
  // respects you counts as friendly, and the game won't let you shoot or punch a friendly ped (respect for every
  // group nearby left you unable to attack anyone). Groups an older version set to respect go back to neutral.
  static std::vector<std::pair<Hash, Hash>> s_neutral;
  const Hash cop = core::joaat("COP");
  for (Hash g : groups)
  {
    const std::pair<Hash, Hash> pair{g, mine};
    if (g != cop)
    {
      if (std::find(s_neutral.begin(), s_neutral.end(), pair) == s_neutral.end())
      {
        setRelation(kNeutral, g, mine);
        s_neutral.push_back(pair);
        g_respected.erase(std::remove(g_respected.begin(), g_respected.end(), pair), g_respected.end());
      }
      continue;
    }
    if (std::find(g_respected.begin(), g_respected.end(), pair) != g_respected.end())
      continue;
    setRelation(kRespect, g, mine);
    g_respected.push_back(pair);
    core::log("relationship: the police (%08X) respect you (%08X)", g, mine);
  }
}

void respectClear()
{
  for (const auto& pr : g_respected)
  {
    setRelation(kNeutral, pr.first, pr.second);
    setRelation(kNeutral, pr.second, pr.first); // older builds set it both ways
  }
  if (!g_respected.empty())
    core::log("relationship: %d group(s) back to neutral", int(g_respected.size()));
  g_respected.clear();
  g_nextRespect = 0;
}
std::string g_department;
// The department you're going on duty for (chosen on the go-on-duty page; the jurisdiction you're in by default).
std::string g_pendingDept;
constexpr float kLockerRange = 2.5f;
constexpr int kMaxStations = 8; // station_1 to station_7 in lpdfr.ini are yours

Vector3 contactPoint(const Station& s);
Station* nearest(float* distance, bool anyJurisdiction = false)
{
  const Vector3 here = game::pos(game::me());
  Station* best = nullptr;
  float bestD = 1e9f;
  for (Station& s : g_stations)
  {
    if ((!s.bookable && !anyJurisdiction) || (anyJurisdiction && !s.area))
      continue;
    const float d = anyJurisdiction ? game::dist2d(here, game::vec(s.x, s.y, 0.f)) : game::dist2d(here, contactPoint(s));
    if (d < bestD)
      bestD = d, best = &s;
  }
  if (distance)
    *distance = bestD;
  return best;
}

void ensureBlips()
{
  int made = 0;
  for (Station& s : g_stations)
  {
    if (!s.bookable)
      continue;
    // The persistent police style is blue and stays on the minimap's edge, but the pause map
    // leaves it out; a second blip (style from station_map_style in lpdfr.ini) shows it there.
    if (!game::blipExists(s.blip))
    {
      s.blip = game::blipAdd(game::vec(s.x, s.y, s.z), "blip_style_cop_persistent", "blip_wanted_star");
      ++made;
    }
    if (!game::blipExists(s.mapBlip))
    {
      s.mapBlip = game::blipAdd(game::vec(s.x, s.y, s.z), g_mapStyle.c_str(), "blip_wanted_star");
      ++made;
    }
  }
  if (made)
    core::log("stations: %d blip(s) put on the map (map style %s)", made, g_mapStyle.c_str());
}

Vector3 spot(const Station& s)
{
  return game::vec(s.x, s.y, s.z);
}

// Where you talk to the station: the sergeant if one stands there, otherwise the locker spot.
Vector3 contactPoint(const Station& s)
{
  return game::exists(s.sergeant) && !game::dead(s.sergeant) ? game::pos(s.sergeant) : spot(s);
}

void keepSergeant(Station& s, double now)
{
  const float d = game::dist(game::pos(game::me()), spot(s));
  if (game::exists(s.sergeant) && !game::dead(s.sergeant))
  {
    if (now < s.nextTask)
      return;
    s.nextTask = now + 1.0;
    if (!game::visible(s.sergeant))
      game::show(s.sergeant);
    const Ped self = game::me();
    if (game::distTo(s.sergeant) < 10.f)
    {
      // You are close: he drops the clipboard and keeps turning to you. The heading the game reports
      // for him does not match what he shows, so the turn task is renewed without checking it.
      if (!s.facing)
      {
        game::clearTasks(s.sergeant, true);
        s.facing = true;
      }
      game::turnToFace(s.sergeant, self);
      s.nextTask = now + 3.0;
      return;
    }
    s.facing = false;
    // Stands at the desk (no game scenario: some of them look like gym moves on an officer).
    game::standStill(s.sergeant, 6000);
    s.nextTask = now + 5.0;
    return;
  }
  if (d > 80.f || d < 4.f || now < s.nextSpawn)
    return;
  // Not made in front of your eyes: while you look at his post from close by he waits (10 s at most; he has to be
  // there for you to go on duty).
  {
    float sx = 0.f, sy = 0.f;
    const Vector3 post = spot(s);
    if (d < 35.f && s.deferred < 10 && game::screenPos(game::vec(post.x, post.y, post.z + 1.f), &sx, &sy))
    {
      ++s.deferred;
      s.nextSpawn = now + 1.0;
      return;
    }
    s.deferred = 0;
  }
  s.nextSpawn = now + 60.0;

  const uint64_t key = game::modelKey(kSergeantModel);
  for (const Ped& p : game::nearbyPeds(90.f, 64))
    if (game::model(p) == key && game::dist(game::pos(p), spot(s)) < 2.f)
    {
      s.sergeant = p;
      core::log("station %s: found the sergeant from an earlier copy", s.name.c_str());
      break;
    }
  if (!s.sergeant.valid() || !game::exists(s.sergeant))
  {
    const bool loaded = game::loadModel(key, 5000);
    Ped p;
    const bool made = loaded && game::createPed(key, spot(s), 75.f, &p);
    game::releaseModel(key);
    core::log("station %s: sergeant model loaded %d, spawned %d", s.name.c_str(), loaded ? 1 : 0, made ? 1 : 0);
    if (!made)
      return;
    s.sergeant = p;
  }
  game::keep(s.sergeant);
  game::ignoreWorld(s.sergeant, true);
  game::setInvincible(s.sergeant, true);
  game::standStill(s.sergeant, -1);
  s.nextTask = now + 10.0;
}

// A sergeant who's no longer needed: gone when you can't see him, else he's one of the game's people again.
void retireSergeant(Station& s)
{
  if (game::exists(s.sergeant) && game::inSight(s.sergeant))
  {
    game::setInvincible(s.sergeant, false);
    game::ignoreWorld(s.sergeant, false);
    game::release(s.sergeant);
  }
  else
    game::removePed(s.sergeant);
  s.sergeant = Ped{};
}

// station_1=Name|x|y|z ... (station_0 is the built-in Hamlet station and can't be removed).
void loadStations(const core::Ini& ini)
{
  std::vector<Station> before; // yours as they were: one that's still there keeps its blips and its sergeant
  for (const Station& s : g_stations)
    if (!s.builtIn)
      before.push_back(s);
  g_stations.erase(std::remove_if(g_stations.begin(), g_stations.end(),
                                  [](const Station& s) {
                                    return !s.builtIn;
                                  }),
                   g_stations.end());
  for (int i = 1; i < kMaxStations; ++i)
  {
    const std::string v = ini.get(core::fmt("station_%d", i));
    if (v.empty())
      continue;
    std::vector<std::string> parts;
    size_t at = 0;
    while (at <= v.size())
    {
      size_t end = v.find('|', at);
      if (end == std::string::npos)
        end = v.size();
      parts.push_back(v.substr(at, end - at));
      at = end + 1;
    }
    if (parts.size() < 4)
      continue;
    Station s{parts[0], float(atof(parts[1].c_str())), float(atof(parts[2].c_str())), float(atof(parts[3].c_str()))};
    s.locker = true;
    s.area = false; // the department stays the one whose area it's in
    for (size_t k = 0; k < before.size(); ++k)
      if (game::dist(spot(before[k]), spot(s)) < 0.1f)
      {
        const std::string name = s.name;
        s = before[k];
        s.name = name;
        before.erase(before.begin() + long(k));
        break;
      }
    g_stations.push_back(s);
  }
  for (Station& s : before)
  {
    game::blipRemove(s.blip);
    game::blipRemove(s.mapBlip);
    retireSergeant(s);
  }
}

void saveStations(core::Ini& ini)
{
  int n = 1;
  for (const Station& s : g_stations)
    if (!s.builtIn && n < kMaxStations)
      ini.set(core::fmt("station_%d", n++), core::fmt("%s|%.2f|%.2f|%.2f", s.name.c_str(), s.x, s.y, s.z));
}
}

void load()
{
  core::Ini ini;
  ini.load(core::iniPath());
  input::load(ini);
  radio::load(ini);
  fleet::load(ini);
  callouts::distance = std::max(0, std::min(2, ini.geti("callout_distance", 1)));
  g_mapStyle = ini.get("station_map_style", "blip_style_friendly");
  g_bookingRange = (std::max)(10.f, float(ini.geti("booking_range", 80)));
  autoCallouts = ini.geti("auto_callouts", 1) != 0;
  calloutMinutes = std::max(1, std::min(30, ini.geti("callout_minutes", 3)));
  showPrompts = ini.geti("show_prompts", 1) != 0;
  neverWantedOnDuty = ini.geti("never_wanted_on_duty", 1) != 0;
  autoStart = ini.geti("auto_start", 1) != 0;
  givePatrolCar = ini.geti("patrol_car", 1) != 0;
  const std::string gender = ini.get("officer_gender", "male");
  g_gender = gender == "female" ? 1 : gender == "random" ? 2 : 0;
  g_career.arrests = ini.geti("career_arrests", 0);
  g_career.citations = ini.geti("career_citations", 0);
  g_career.callouts = ini.geti("career_callouts", 0);
  g_career.shifts = ini.geti("career_shifts", 0);
  g_career.stops = ini.geti("career_stops", 0);
  g_career.pursuits = ini.geti("career_pursuits", 0);
  g_career.warnings = ini.geti("career_warnings", 0);
  loadStations(ini);
}

void save()
{
  core::Ini ini;
  ini.load(core::iniPath());
  input::save(ini);
  radio::save(ini);
  fleet::save(ini);
  ini.seti("callout_distance", callouts::distance);
  ini.seti("auto_start", autoStart ? 1 : 0);
  ini.seti("patrol_car", givePatrolCar ? 1 : 0);
  ini.set("officer_gender", g_gender == 1 ? "female" : g_gender == 2 ? "random" : "male");
  ini.seti("auto_callouts", autoCallouts ? 1 : 0);
  ini.seti("callout_minutes", calloutMinutes);
  ini.seti("show_prompts", showPrompts ? 1 : 0);
  ini.seti("never_wanted_on_duty", neverWantedOnDuty ? 1 : 0);
  ini.seti("booking_range", int(g_bookingRange));
  ini.set("station_map_style", g_mapStyle);
  ini.seti("career_arrests", g_career.arrests);
  ini.seti("career_citations", g_career.citations);
  ini.seti("career_callouts", g_career.callouts);
  ini.seti("career_shifts", g_career.shifts);
  ini.seti("career_stops", g_career.stops);
  ini.seti("career_pursuits", g_career.pursuits);
  ini.seti("career_warnings", g_career.warnings);
  saveStations(ini);
  ini.save(core::iniPath());
}

bool on()
{
  return g_on;
}

void set(bool want)
{
  if (want == g_on)
    return;
  g_on = want;
  if (want)
  {
    g_shift = Stats{};
    g_shiftStart = core::now();
    ++g_career.shifts;
    career::shiftStarted();
    game::storyPaused(true);
    if (g_department.empty())
      g_department = jurisdiction();
    core::notify("Dispatch: %s, %s is 10-8, in service. Stay safe out there.", shortName(g_department).c_str(),
                 radio::callsign().c_str());
    radio::call("show me ten eight.");
    radio::say(core::fmt("Copy %s, ten eight, in service in %s.", radio::callsignSpoken().c_str(),
                         radio::district(game::pos(game::me())).c_str()));
    const int n = armory::equip(game::me());
    if (n == 0)
      core::notify("No duty weapons could be issued (see lpdfr.log).");
    offerPatrolCar();
    core::notify("%s opens the police menu. %s talks to people, %s pulls cars over, %s is your radio.",
                 input::prompt(input::Action::Menu).c_str(), input::prompt(input::Action::Interact).c_str(),
                 input::prompt(input::Action::Traffic).c_str(), input::prompt(input::Action::Radio).c_str());
  }
  else
  {
    dispatch::clear();
    criminals::clear();
    town::clear();
    street::clear();
    pursuit::clear();
    transport::clear();
    coroner::clear();
    fire::clear();
    tow::clear();
    callouts::clear();
    backup::clear();
    contacts::clearAll();
    respectClear();
    removePatrolCar();
    radar::clear(); // off, with its lock
    game::storyPaused(false);
    if (g_wantedSuppressed)
    {
      game::neverWanted(false);
      g_wantedSuppressed = false;
    }
    if (atStation())
      core::notify("Sergeant: Good work today. Get some rest.");
    g_department.clear();
    g_pendingDept.clear();
    g_startCar = 0;
    career::shiftEnded();
    radio::call("ten seven, end of watch.");
    radio::say(core::fmt("Copy %s, ten seven. Good work today.", radio::callsignSpoken().c_str()));
    ui::toast("End of watch: " + radio::callsign(),
              {core::fmt("Time on duty: %d:%02d", int(core::now() - g_shiftStart) / 3600,
                         (int(core::now() - g_shiftStart) / 60) % 60),
               core::fmt("Arrests %d   Citations %d   Warnings %d", g_shift.arrests, g_shift.citations, g_shift.warnings),
               core::fmt("Calls %d   Pursuits %d   Stops %d", g_shift.callouts, g_shift.pursuits, g_shift.stops),
               career::shiftLine()},
              10.0);
  }
  save();
}

bool atStation()
{
  if (game::inVehicle(game::me()))
    return false;
  const Vector3 here = game::pos(game::me());
  for (const Station& s : g_stations)
    if (s.locker && game::dist(here, contactPoint(s)) <= kLockerRange)
      return true;
  return false;
}

bool bookingPoint(Vector3* at, std::string* name)
{
  const Station* s = nearest(nullptr);
  if (!s)
    return false;
  *at = contactPoint(*s);
  if (name)
    *name = s->name;
  return true;
}

bool canBook()
{
  float d = 0;
  return nearest(&d) && d <= g_bookingRange;
}

std::string stationName()
{
  const Station* s = nearest(nullptr);
  return s ? s->name : "";
}

std::string stationDistance()
{
  float d = 0;
  if (!nearest(&d))
    return "-";
  return core::distance(d);
}

int stationCount()
{
  return int(g_stations.size());
}



std::string chosenDepartment()
{
  return !g_department.empty() ? g_department : !g_pendingDept.empty() ? g_pendingDept : jurisdiction();
}

// That department's station: its own, else (an agency with no station building) the nearest one.
Station* homeStation()
{
  const std::string dept = chosenDepartment();
  Station* best = nullptr;
  float bestD = 1e9f;
  const Vector3 here = game::pos(game::me());
  for (Station& s : g_stations)
    if (s.name == dept || shortName(s.name) == shortName(dept))
    {
      const float d = game::dist2d(here, game::vec(s.x, s.y, 0.f));
      if (d < bestD)
        bestD = d, best = &s;
    }
  return best ? best : nearest(nullptr);
}

// A safe place to stand at a station whose height isn't known: you're held above it while the area
// loads, then put where the game says a person can stand. False (and you're put back) if nothing loads.
bool goToStation(const Station& s)
{
  const Ped me = game::me();
  const Vector3 from = game::pos(me);
  // Held above the station (its known height, else 60 m) while it loads; the search starts at that height too.
  const float probeZ = s.z != 0.f ? s.z + 1.f : 20.f;
  const Vector3 high = game::vec(s.x, s.y, std::max(60.f, probeZ + 40.f));
  ENTITY::FREEZE_ENTITY_POSITION(me, TRUE);
  game::teleport(me, high);
  constexpr uint64_t kSafeCoord = 0x75BE663549E37178ull, kSideOfRoad = 0x737FF61BE90B904Eull;
  alignas(16) float out[4] = {0, 0, 0, 0};
  bool ok = false;
  for (int t = 0; t < 60 && !ok; ++t) // up to ~6 s
  {
    STREAMING::REQUEST_COLLISION_AT_COORD(high);
    game::waitFrame(100);
    if (t < 8)
      continue; // give the area a moment to stream in
    const Vector3 probe = game::vec(s.x, s.y, probeZ);
    ok = game::has(kSafeCoord) &&
         PATHFIND::GET_SAFE_COORD_FOR_PED(probe, TRUE, Any(reinterpret_cast<uintptr_t>(out)), 16) && out[2] != 0.f;
    if (!ok && game::has(kSideOfRoad))
      ok = PATHFIND::GET_POSITION_BY_SIDE_OF_ROAD(probe, -1, Any(reinterpret_cast<uintptr_t>(out))) && out[2] != 0.f;
    if (ok && game::dist2d(game::vec(out[0], out[1], 0.f), game::vec(s.x, s.y, 0.f)) > 150.f)
      ok = false;
  }
  if (!ok && s.z != 0.f)
  {
    // A known spot: stood on it even if the game found no safer place near (beside the sergeant, not on him).
    const float aside = s.locker ? 1.5f : 0.f;
    out[0] = s.x + aside, out[1] = s.y - aside, out[2] = s.z;
    ok = true;
  }
  // Let go whatever happened meanwhile.
  if (game::exists(me))
  {
    game::teleport(me, ok ? game::vec(out[0], out[1], out[2] + 0.5f) : from);
    ENTITY::FREEZE_ENTITY_POSITION(me, FALSE);
  }
  if (game::me() != me)
  {
    core::log("station: the game changed your character on the way");
    ok = false;
  }
  core::log("station: %s %s (%.1f, %.1f, %.1f)", s.name.c_str(), ok ? "reached" : "not reachable", out[0], out[1], out[2]);
  return ok;
}

// After dying on duty: the scene you left is cleared (chases, units, calls, prisoners, crimes, K9).
void clearAfterDeath()
{
  dispatch::clear();
  criminals::clear();
  town::clear();
  street::clear();
  ambient::clear();
  tactics::clear();
  k9::clear();
  pursuit::clear();
  transport::clear();
  coroner::clear();
  fire::clear();
  tow::clear();
  callouts::clear();
  backup::clear();
  contacts::clearAll();
}

// Weapons once the character you now play is ready to take them.
void rearmSoon(bool force)
{
  radio::later(1.5, [force] {
    if (g_on && game::exists(game::me()) && !game::dead(game::me()))
      armory::equip(game::me(), force);
  });
}

// You're the new officer, standing where the last one fell: the scene is cleared from there (so what you can see
// isn't taken out of the world in front of you), then you're taken to your department's station.
void onRespawned()
{
  clearAfterDeath();
  if (neverWantedOnDuty)
  {
    game::neverWanted(true);
    g_wantedSuppressed = true;
  }
  const Station* s = homeStation();
  if (s && !goToStation(*s))
    s = nullptr;
  if (!s)
    // Not reachable: Hamlet, whose spot is known.
    for (const Station& st : g_stations)
      if (st.builtIn && st.locker)
      {
        if (goToStation(st))
          s = &st;
        break;
      }
  rearmSoon(true);
  if (!s)
  {
    core::notify("Back in service.");
    radio::say(core::fmt("All units, officer down. %s, ten eight.", radio::callsignSpoken().c_str()));
    return;
  }
  const std::string where = shortName(s->name);
  core::notify("You were taken to %s. Back in service.", where.c_str());
  radio::say(core::fmt("All units, officer down. %s is at %s, ten eight.", radio::callsignSpoken().c_str(),
                       where.c_str()));
}

// You're no longer the officer in uniform (the game gave you another character, or no new officer could be made).
void onCharacterSwitched()
{
  if (!g_on)
    return;
  core::log("on duty as another character: scene cleared, duty weapons issued");
  clearAfterDeath();
  rearmSoon(false); // your own character: what they carry is theirs already
  core::notify("You're out of uniform and still on duty. What you were dealing with was cleared.");
}

Vehicle patrolCar()
{
  return game::exists(g_patrolCar) ? g_patrolCar : Vehicle{};
}

void newPatrolCar()
{
  if (!g_on)
    return core::notify("Go on duty first.");
  if (!spawnPatrolCar())
    core::notify("No patrol car could be parked for you here. Try again near a road.");
}

void addStationHere()
{
  const int yours = int(std::count_if(g_stations.begin(), g_stations.end(), [](const Station& s) { return !s.builtIn; }));
  if (yours >= kMaxStations - 1)
    return core::notify("You already have %d stations of your own: remove one from lpdfr.ini first.", yours);
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your vehicle and stand where the duty sergeant should be.");
  float d = 0;
  if (nearest(&d) && d < 60.f)
    return core::notify("This is too close to %s.", stationName().c_str());
  const Vector3 at = game::pos(game::me());
  Station s{core::fmt("Station %d", yours + 1), at.x, at.y, at.z};
  s.locker = true;
  s.area = false; // the department stays the one whose area it's in
  g_stations.push_back(s);
  save();
  core::log("station added: %s at %.1f, %.1f, %.1f", s.name.c_str(), at.x, at.y, at.z);
  core::notify("%s added here. Go on duty and book suspects at any of your stations. Rename it in lpdfr.ini.",
               s.name.c_str());
}

void tick(double now)
{
  static double nextBlipCheck = 0;
  if (now >= nextBlipCheck)
  {
    ensureBlips();
    nextBlipCheck = now + 5.0;
  }
  for (Station& st : g_stations)
    if (st.locker)
      keepSergeant(st, now);

  learnTick(now);
  if (g_on && game::exists(g_patrolCar))
  {
    const bool in = game::myVehicle() == g_patrolCar;
    if (in && g_patrolBlip)
      game::blipRemove(g_patrolBlip);
    else if (!in && !g_patrolBlip)
      g_patrolBlip = game::blipAdd(game::pos(g_patrolCar), "blip_style_personal_vehicle", "blip_car");
    else if (g_patrolBlip)
      game::blipMove(g_patrolBlip, game::pos(g_patrolCar));
  }
  else if (g_patrolBlip)
    game::blipRemove(g_patrolBlip); // the car is gone (or you're off duty)
  // Which police officer models are about (to find the departments' real officers): each kind of officer
  // near you is logged once, by name when it's a known one.
  {
    static std::vector<uint64_t> s_logged;
    static double s_nextLook = 0;
    if (now >= s_nextLook)
    {
      s_nextLook = now + 2.0;
      for (const Ped& p : game::nearbyPeds(60.f, 48))
      {
        if (!game::isCop(p) || game::isPlayer(p))
          continue;
        const uint64_t m = game::model(p);
        if (std::find(s_logged.begin(), s_logged.end(), m) != s_logged.end())
          continue;
        s_logged.push_back(m);
        std::string name;
        for (const std::string& k : policeModels())
          if (game::modelKey(k.c_str()) == m)
            name = k;
        core::log("police seen: %s (model %016llX) %s", name.empty() ? "UNKNOWN" : name.c_str(),
                  (unsigned long long)m, game::inVehicle(p) ? "driving" : "on foot");
      }
    }
  }
  if (g_on)
  {
    // Everyone seen around you is remembered for a while; whoever of them turns up dead goes on the
    // casualty list (the game's nearby-ped list leaves bodies out, so EMS couldn't find them).
    static std::vector<std::pair<Ped, double>> s_seen;
    static double s_nextWatch = 0;
    if (now >= s_nextWatch)
    {
      s_nextWatch = now + 1.0;
      for (const Ped& p : game::nearbyPeds(80.f, 64))
      {
        if (!game::isHuman(p))
          continue;
        bool known = false;
        for (auto& e : s_seen)
          if (e.first == p)
            e.second = now, known = true;
        if (!known)
          s_seen.push_back({p, now});
      }
      for (size_t i = 0; i < s_seen.size();)
      {
        const Ped p = s_seen[i].first;
        if (game::exists(p) && game::dead(p))
          game::noteCasualty(p);
        if (!game::exists(p) || game::dead(p) || now - s_seen[i].second > 120.0)
          s_seen.erase(s_seen.begin() + long(i));
        else
          ++i;
      }
      if (s_seen.size() > 160)
        s_seen.erase(s_seen.begin(), s_seen.begin() + long(s_seen.size() - 160));
    }
    // Any death on duty (also the game's own respawn): weapons again once you're back on your feet.
    static bool s_wasDead = false;
    static double s_aliveAt = 0;
    if (uniform::wearing())
      s_wasDead = false; // the uniform respawn gives the weapons itself
    else if (game::dead(game::me()))
      s_wasDead = true, s_aliveAt = 0;
    else if (s_wasDead)
    {
      if (s_aliveAt == 0)
        s_aliveAt = now;
      else if (now - s_aliveAt > 2.0)
      {
        s_wasDead = false;
        core::log("on duty again after dying: scene cleared, duty weapons re-issued");
        clearAfterDeath();
        armory::equip(game::me(), true);
      }
    }
    respectTick(now);
    fleet::learnTick(now, jurisdictionKey());
  }
  if (now >= g_nextWanted)
  {
    if (g_on && neverWantedOnDuty)
    {
      game::neverWanted(true);
      g_wantedSuppressed = true;
    }
    else if (g_wantedSuppressed)
    {
      game::neverWanted(false);
      g_wantedSuppressed = false;
    }
    if (g_on)
      game::storyPaused(true);
    g_nextWanted = now + 1.0;
  }

  if (!atStation())
    return;
  const Vector3 here = game::pos(game::me());
  const Station* s = nullptr;
  for (const Station& st : g_stations)
    if (st.locker && game::dist(here, contactPoint(st)) <= kLockerRange)
      s = &st;
  if (!s)
    return;
  const bool sergeant = game::exists(s->sergeant) && !game::dead(s->sergeant);
  ui::hint(input::Action::Context, sergeant ? (g_on ? "Tell the sergeant you're done" : "Report to the sergeant")
                                            : (g_on ? "Go off duty" : "Go on duty"));
  if (input::pressed(input::Action::Context) && !ui::isOpen())
  {
    if (g_on)
      clockOut();
    else
      clockIn();
  }
}

std::string jurisdiction()
{
  const Station* s = nearest(nullptr, true);
  return s ? s->name : std::string("Leonida");
}

std::string department()
{
  return g_department.empty() ? jurisdiction() : g_department;
}

std::string departmentCode()
{
  // The department you're on duty for, else the one whose jurisdiction you're in.
  if (!g_department.empty())
  {
    for (const Station& s : g_stations)
      if (s.name == g_department && s.builtIn)
        return s.code;
    for (const Agency& a : kExtraAgencies)
      if (g_department == a.name)
        return a.code;
  }
  const Station* s = nearest(nullptr, true);
  return s ? s->code : "vb";
}

namespace
{
std::string keyOf(const std::string& name)
{
  std::string k = shortName(name);
  for (char& c : k)
    if (!isalnum(static_cast<unsigned char>(c)))
      c = '_';
  return k;
}
}

std::vector<std::pair<std::string, std::string>> departmentList()
{
  std::vector<std::pair<std::string, std::string>> out;
  for (const Station& s : g_stations)
    if (s.builtIn)
    {
      const std::string key = keyOf(s.name);
      bool dup = false;
      for (const auto& o : out)
        dup = dup || o.second == key;
      if (!dup)
        out.push_back({shortName(s.name), key});
    }
  for (const Agency& a : kExtraAgencies)
    out.push_back({shortName(a.name), keyOf(a.name)});
  out.push_back({"Tow truck (for the tow unit)", "Tow_Truck"});
  return out;
}

std::string departmentKey()
{
  return keyOf(department());
}

std::string jurisdictionKey()
{
  return keyOf(jurisdiction());
}

std::string jurisdictionCode()
{
  const Station* s = nearest(nullptr, true);
  return s ? s->code : "vb";
}

// Every police officer model the game has (VISE's ped catalog). Departments differ. "policedispatch" is
// the street officer sent to calls (seen in game: the VCPD officers on foot and in cars), not a
// radio dispatcher; Vice City has no "policeambient" at all.
const std::vector<std::string>& policeModels()
{
  static const std::vector<std::string> all = {
    "s_f_x_ab_policeboat_00", "s_f_x_bv_policeambient_00", "s_f_x_ca_policeambient_00",
    "s_f_x_ca_policeboat_00", "s_f_x_ha_policeambient_00", "s_f_x_kc_policeambient_00",
    "s_f_x_kc_policeboat_00", "s_f_x_kl_policeboat_00", "s_f_x_lc_policeambient_00",
    "s_f_x_lc_policeboat_00", "s_f_x_lx_policeambient_00", "s_f_x_lx_policeboat_00",
    "s_f_x_mc_policeambient_00", "s_f_x_mc_policeboat_00", "s_f_x_pg_policeambient_00",
    "s_f_x_pg_policeboat_00", "s_f_x_vb_policeambient_00", "s_f_x_vb_policebeach_00",
    "s_f_x_vb_policebike_00", "s_f_x_vc_policebike_00", "s_f_x_vd_policeairport_00",
    "s_f_x_vd_policebike_00", "s_f_x_vd_policeboat_00", "s_f_x_wb_policeambient_00",
    "s_m_x_ab_policeboat_00", "s_m_x_bv_policeambient_00", "s_m_x_bv_tacticallight_00",
    "s_m_x_ca_policeambient_00", "s_m_x_ca_policeboat_00", "s_m_x_ca_tacticalheavy_00",
    "s_m_x_ca_tacticallight_00", "s_m_x_ha_policeambient_00", "s_m_x_kc_policeambient_00",
    "s_m_x_kc_policeboat_00", "s_m_x_kc_policehelicopter_00", "s_m_x_kc_tacticalheavy_00",
    "s_m_x_kc_tacticallight_00", "s_m_x_kl_policeboat_00", "s_m_x_lc_policeambient_00",
    "s_m_x_lc_policeboat_00", "s_m_x_lc_policehelicopter_00", "s_m_x_lc_tacticalheavy_00",
    "s_m_x_lc_tacticallight_00", "s_m_x_lx_policeambient_00", "s_m_x_lx_policeboat_00",
    "s_m_x_lx_policehelicopter_00", "s_m_x_lx_policelighttactical_00", "s_m_x_lx_tacticalheavy_00",
    "s_m_x_mc_policeambient_00", "s_m_x_mc_policeboat_00", "s_m_x_mc_policehelicopter_00",
    "s_m_x_mc_tacticalheavy_00", "s_m_x_mc_tacticallight_00", "s_m_x_pg_policeambient_00",
    "s_m_x_pg_policeboat_00", "s_m_x_pg_tacticallight_00", "s_m_x_vb_policeambient_00",
    "s_m_x_vb_policebeach_00", "s_m_x_vb_policebike_00", "s_m_x_vb_tacticallight_00",
    "s_m_x_vc_policebike_00", "s_m_x_vc_policehelicopter_00", "s_m_x_vc_tacticallight_00",
    "s_m_x_vd_policeairport_00", "s_m_x_vd_policeairporttacticallight_00", "s_m_x_vd_policebike_00",
    "s_m_x_vd_policeboat_00", "s_m_x_vd_policehelicopter_00", "s_m_x_vd_tacticalheavy_00",
    "s_m_x_vd_tacticallight_00", "s_m_x_wb_policeambient_00",
    "s_f_x_ab_policedispatch_00", "s_f_x_bv_policedispatch_00", "s_f_x_ca_policedispatch_00", "s_f_x_ha_policedispatch_00", "s_f_x_kc_policedispatch_00", "s_f_x_kl_policedispatch_00", "s_f_x_lc_policedispatch_00", "s_f_x_lx_policedispatch_00", "s_f_x_mc_policedispatch_00", "s_f_x_pg_policedispatch_00", "s_f_x_vb_policedispatch_00", "s_f_x_vc_policedispatch_00", "s_f_x_vd_policedispatch_00", "s_f_x_wb_policedispatch_00", "s_f_x_ws_policedispatch_00", "s_m_x_ab_policedispatch_00", "s_m_x_bv_policedispatch_00", "s_m_x_ca_policedispatch_00", "s_m_x_ha_policedispatch_00", "s_m_x_kc_policedispatch_00", "s_m_x_kl_policedispatch_00", "s_m_x_lc_policedispatch_00", "s_m_x_lx_policedispatch_00", "s_m_x_mc_policedispatch_00", "s_m_x_pg_policedispatch_00", "s_m_x_vb_policedispatch_00", "s_m_x_vc_policedispatch_00", "s_m_x_vd_policedispatch_00", "s_m_x_wb_policedispatch_00", "s_m_x_ws_policedispatch_00"};
  return all;
}

const char* const kTrooperMale = "0xCA1803977EEBCB17", *const kTrooperFemale = "0xB647837703BBC0BB";

std::vector<std::pair<std::string, std::string>> uniformsOf(const std::string& code)
{
  struct Role
  {
    const char* key;
    const char* label;
  };
  static const Role roles[] = {{"policeambient", "Patrol officer"},
                               {"policedispatch", "Officer"},
                               {"policebike", "Motorcycle officer"},
                               {"policebeach", "Beach patrol"},
                               {"policeairport", "Airport police"},
                               {"tacticallight", "Tactical (light)"},
                               {"policelighttactical", "Tactical (light)"},
                               {"policeairporttacticallight", "Airport tactical"},
                               {"tacticalheavy", "Tactical (heavy)"},
                               {"policehelicopter", "Air unit"},
                               {"policeboat", "Marine unit"}};
  std::vector<std::pair<std::string, std::string>> out;
  if (code == "hp")
    return {{"State trooper (male)", kTrooperMale}, {"State trooper (female)", kTrooperFemale}};
  for (const Role& r : roles)
    for (const char* sex : {"m", "f"})
    {
      const std::string model = core::fmt("s_%s_x_%s_%s_00", sex, code.c_str(), r.key);
      if (std::find(policeModels().begin(), policeModels().end(), model) != policeModels().end())
        out.push_back({core::fmt("%s (%s)", r.label, *sex == 'm' ? "male" : "female"), model});
    }
  return out;
}

std::vector<std::string> streetOfficers(const std::string& code, bool female)
{
  if (code == "hp")
  {
    std::vector<std::string> out = female ? std::vector<std::string>{kTrooperFemale, kTrooperMale}
                                          : std::vector<std::string>{kTrooperMale, kTrooperFemale};
    out.push_back("s_m_x_vc_policedispatch_00"); // if neither loads
    return out;
  }
  const char* a = female ? "f" : "m";
  const char* b = female ? "m" : "f";
  std::vector<std::string> want = {
      core::fmt("s_%s_x_%s_policeambient_00", a, code.c_str()), core::fmt("s_%s_x_%s_policeambient_00", b, code.c_str()),
      core::fmt("s_%s_x_%s_policedispatch_00", a, code.c_str()), core::fmt("s_%s_x_%s_policedispatch_00", b, code.c_str()),
      core::fmt("s_%s_x_%s_policebike_00", a, code.c_str()),    core::fmt("s_%s_x_%s_policebike_00", b, code.c_str()),
      core::fmt("s_m_x_%s_tacticallight_00", code.c_str()),     core::fmt("s_m_x_%s_policelighttactical_00", code.c_str())};
  std::vector<std::string> out;
  for (const std::string& m : want)
    if (std::find(policeModels().begin(), policeModels().end(), m) != policeModels().end())
      out.push_back(m);
  out.push_back(female ? "s_f_x_vb_policeambient_00" : "s_m_x_vb_policeambient_00");
  out.push_back("s_m_x_vb_policeambient_00");
  return out;
}

std::string officerModel()
{
  const std::string dept = department();
  if (!g_department.empty())
    return streetOfficers(departmentCode(), false).front();
  for (const Station& s : g_stations)
    if (s.name == dept && s.builtIn)
      return streetOfficers(s.code, false).front();
  const Station* s = nearest(nullptr, true);
  return streetOfficers(s ? s->code : "vb", false).front();
}

std::string shortName(const std::string& name)
{
  for (const auto& n : kShortNames)
    if (name == n.first)
      return n.second;
  return name;
}

int gender()
{
  return g_gender;
}

void setGender(int g)
{
  g_gender = (g % 3 + 3) % 3;
  save();
}

// The officer model code of a department (its station's, or an agency's with no station).
std::string codeOf(const std::string& dept)
{
  for (const Station& s : g_stations)
    if (s.name == dept && s.builtIn)
      return s.code;
  for (const Agency& a : kExtraAgencies)
    if (dept == a.name)
      return a.code;
  return "vc";
}

// Every agency you can work for, by name, the stations' first (one per department), then those with no station.
std::vector<std::string> agencyNames()
{
  std::vector<std::string> out;
  for (const Station& s : g_stations)
    if (s.builtIn && std::none_of(out.begin(), out.end(), [&](const std::string& o) { return shortName(o) == shortName(s.name); }))
      out.push_back(s.name);
  for (const Agency& a : kExtraAgencies)
    out.push_back(a.name);
  return out;
}

// On duty right where you are (or at its station), as an officer of the department chosen on the go-on-duty page
// (the one whose jurisdiction you're in unless you picked another).
void clockInHere(const std::string& chosenModel, bool stayHere)
{
  if (g_on)
    return;
  if (const int s = career::suspendedSeconds())
    return core::notify("You're suspended for another %d:%02d. Turn Career mode off to play anyway.", s / 60, s % 60);
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your vehicle to change into uniform, then go on duty.");
  const Station* s = homeStation();
  if (!s)
    return;
  const std::string dept = chosenDepartment();
  const std::string code = codeOf(dept);
  const bool female = g_gender == 1 || (g_gender == 2 && core::chance(0.5f));
  std::vector<std::string> models;
  if (!chosenModel.empty())
    models.push_back(chosenModel);
  for (const std::string& m : streetOfficers(code, female))
    models.push_back(m);
  const double began = core::now();
  if (!stayHere)
  {
    core::notify("Heading to the %s station...", shortName(s->name).c_str());
    game::requestModel(game::modelKey(models.front().c_str())); // the uniform loads on the way
    if (!goToStation(*s))
      core::notify("Couldn't reach the station: going on duty here.");
  }
  const double there = core::now();
  bool dressed = false;
  core::notify("Changing into a %s uniform...", dept.c_str());
  for (const std::string& m : models)
    if (uniform::wear(m.c_str(), true))
    {
      dressed = true;
      core::log("on duty with %s as %s", dept.c_str(), m.c_str());
      if (!chosenModel.empty() && m != chosenModel)
        core::notify("That uniform isn't worn in this department: you're in the patrol uniform instead.");
      break;
    }
  if (!dressed)
    core::notify("No %s uniform could be loaded: you go on duty in your own clothes (see lpdfr.log).", dept.c_str());
  g_department = dept;
  const double changed = core::now();
  set(true);
  core::log("on duty in %.1f s: %.1f s to the station, %.1f s to change, %.1f s for the weapons and the car",
            core::now() - began, there - began, changed - there, core::now() - changed);
  ui::close();
}

// Going on duty: pick the agency (the one whose jurisdiction you're in first), the uniform and the car, then start.
void openClockIn()
{
  if (g_on)
    return;
  static int s_uniform = 0, s_agency = -1;
  static bool s_stayHere = false;
  // Each time the page opens, the agency starts as the jurisdiction you're in (career mode: your own department).
  static const auto preselect = [] {
    const std::vector<std::string> names = agencyNames();
    // Your own department once you have one (a transfer changes it), else whoever polices here.
    const std::string home = career::homeDepartment();
    const std::string here = home.empty() ? jurisdiction() : home;
    s_agency = 0;
    for (size_t i = 0; i < names.size(); ++i)
      if (shortName(names[i]) == shortName(here))
        s_agency = int(i);
    g_pendingDept = names.empty() ? std::string(kDefaultDepartment) : names[size_t(s_agency)];
    s_uniform = 0;
  };
  preselect();
  ui::push({"Go on duty", [](ui::Items& items) {
              const std::vector<std::string> names = agencyNames();
              s_agency = std::max(0, std::min(int(names.size()) - 1, s_agency));
              g_pendingDept = names[size_t(s_agency)];
              const std::string dept = g_pendingDept, sname = shortName(dept), code = codeOf(dept);
              std::vector<std::string> agencyLabels;
              for (const std::string& n : names)
                agencyLabels.push_back(shortName(n));
              items.push_back(ui::choice("Agency", agencyLabels, &s_agency,
                                         "Who you work for this shift: any police department, sheriff's office or the "
                                         "Highway Patrol. Their uniform, their cars, their backup.",
                                         [](int) { s_uniform = 0; }));
              struct Uni
              {
                std::string label, model;
              };
              std::vector<Uni> unis = {{"Choose for me", ""}};
              for (const auto& u : uniformsOf(code))
                unis.push_back({u.first, u.second});
              std::vector<std::string> uniNames;
              for (const Uni& u : unis)
                uniNames.push_back(u.label);
              s_uniform = std::max(0, std::min(int(unis.size()) - 1, s_uniform));
              items.push_back(ui::choice("Uniform", uniNames, &s_uniform,
                                         "Choose for me: a " + sname + " officer (Settings > Officer picks male or female)."));
              const Station* st = homeStation();
              const bool ownStation = st && shortName(st->name) == sname;
              items.push_back(ui::toggle("Stay here", &s_stayHere,
                                         ownStation ? "On: change into uniform and start right where you are. Off: you're "
                                                      "taken to the " + sname + " station first."
                                                    : "On: start right where you are. Off: you're taken to the nearest "
                                                      "station first (" + sname + " has no station of its own)."));
              items.push_back(ui::toggle("Park a patrol car for me", &givePatrolCar,
                                         "On: a " + sname + " car is parked near you when the shift starts, built "
                                         "as the game builds their cars (their livery, lights and siren). Off: take "
                                         "one yourself.",
                                         [] { save(); }));
              if (givePatrolCar)
              {
                // Which of their cars: any (a different one each shift), or one you pick.
                const std::vector<fleet::Model> cars = fleet::agencyModels(keyOf(dept));
                std::vector<std::string> carNames = {"Any of theirs"};
                for (const fleet::Model& m : cars)
                  carNames.push_back(m.name);
                static int s_car = 0;
                static std::string s_carDept;
                if (s_carDept != dept)
                  s_carDept = dept, s_car = 0;
                s_car = std::max(0, std::min(int(carNames.size()) - 1, s_car));
                g_startCar = s_car > 0 ? cars[size_t(s_car - 1)].key : 0;
                items.push_back(ui::choice("Patrol car", carNames, &s_car,
                                           "The car you start with: one of " + sname + "'s, in their livery.",
                                           [cars](int i) { g_startCar = i > 0 ? cars[size_t(i - 1)].key : 0; }));
              }
              career::modeRow(items, [] { preselect(); });
              items.push_back(ui::section(""));
              items.push_back(ui::colored(ui::action("Start shift: " + sname,
                                                     s_stayHere ? "You change into uniform here and start your shift."
                                                                : "You're taken to the station in uniform.",
                                                     [unis] {
                                                       const int i = std::max(0, std::min(int(unis.size()) - 1, s_uniform));
                                                       clockInHere(unis[size_t(i)].model, s_stayHere);
                                                     }),
                                          ui::kGreen));
            }});
}

void clockIn()
{
  if (const int s = career::suspendedSeconds())
    return core::notify("You're suspended for another %d:%02d. Turn Career mode off to play anyway.", s / 60, s % 60);
  ui::show(uniform::picker([] {
    set(true);
    ui::close();
  }));
}

void clockOut()
{
  // Your own character takes the officer's place where they stand: not inside a car.
  if (uniform::wearing() && game::inVehicle(game::me()))
    return core::notify("Get out of your vehicle to change back, then go off duty.");
  uniform::takeOff();
  set(false);
}

namespace
{
std::vector<int> g_testBlips;
const char* const kTestStyles[] = {
    "blip_style_friendly",       "blip_style_cop",          "blip_style_cop_persistent", "blip_style_enemy",
    "blip_style_neutral",        "blip_style_companion",    "blip_style_dead",           "blip_style_investigation",
    "blip_style_temporary_vehicle", "blip_style_personal_vehicle", "blip_style_objective", "blip_style_objective_minor",
    "blip_style_mission",        "blip_style_activity",     "blip_style_safehouse",      "blip_style_store",
    "blip_style_waypoint",       "blip_style_heat_vehicle", "blip_style_pickup_object",  "blip_style_pickup_weapon",
    "blip_style_loot_objective", "blip_style_parking_spot", "blip_style_race_finish"};
}

void blipTest()
{
  if (!g_testBlips.empty())
  {
    for (int& b : g_testBlips)
      game::blipRemove(b);
    g_testBlips.clear();
    core::notify("Blip test removed.");
    return;
  }
  // Around you (the first station in the list is Hamlet, far from where you'd look): a grid starting 40 m
  // north-west of you, 6 per row from west to east, rows going south, 30 m apart.
  const Vector3 me = game::pos(game::me());
  int i = 0;
  for (const char* st : kTestStyles)
  {
    const Vector3 at = game::vec(me.x - 75.f + float(i % 6) * 30.f, me.y + 40.f - float(i / 6) * 30.f, me.z);
    const int b = game::blipAdd(at, st, "blip_wanted_star");
    core::log("blip test %d: %s -> id %d", i + 1, st, b);
    g_testBlips.push_back(b);
    ++i;
  }
  core::notify("Blip test: %d stars around you, 6 per row from west to east, rows going south (number %d is "
               "the top left). Run it again to remove them.", i, 1);
}

void shutdown()
{
  respectClear();
  removePatrolCar();
  for (int& b : g_testBlips)
    game::blipRemove(b);
  g_testBlips.clear();
  for (Station& s : g_stations)
  {
    game::blipRemove(s.blip);
    game::blipRemove(s.mapBlip);
    retireSergeant(s);
  }
  if (g_wantedSuppressed)
  {
    game::neverWanted(false);
    g_wantedSuppressed = false;
  }
}

std::string shiftTime()
{
  if (!g_on)
    return "-";
  const int s = int(core::now() - g_shiftStart);
  return core::fmt("%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
}

Stats& career()
{
  return g_career;
}

Stats& shift()
{
  return g_shift;
}

void countArrest()
{
  ++g_career.arrests;
  ++g_shift.arrests;
  save();
}

void countCitation()
{
  ++g_career.citations;
  ++g_shift.citations;
  save();
}

void countCallout()
{
  ++g_career.callouts;
  ++g_shift.callouts;
  save();
}

void countStop()
{
  ++g_career.stops;
  ++g_shift.stops;
  save();
}

void countPursuit()
{
  ++g_career.pursuits;
  ++g_shift.pursuits;
  save();
}

void countWarning()
{
  ++g_career.warnings;
  ++g_shift.warnings;
  save();
}
}
