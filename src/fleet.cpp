#include "fleet.h"

namespace fleet
{
namespace
{
constexpr uint64_t kClosestNodeWithHeading = 0x34DBCCABDC3002B3ull;

struct DeptChoice
{
  int model = 0;  // 0 automatic, else 1 + index into choices()
  int livery = 0; // preset number
};
std::vector<std::pair<std::string, DeptChoice>> g_choices;
std::vector<std::pair<std::string, uint64_t>> g_learned;
std::vector<std::pair<std::string, int>> g_learnedLivery; // department -> preset number (1-based)
bool g_liveryBusy = false;
constexpr uint64_t kModInSlot = 0x5F92584040AFFA8Bull; // _GET_CURRENT_MOD_ITEM_IN_SLOT_ON_VEHICLE
constexpr uint32_t kLiverySlot = 0x805D8F10u;          // "Livery / Wrap" (Kerosene's part list)

int learnedLivery(const std::string& code)
{
  for (const auto& l : g_learnedLivery)
    if (l.first == code)
      return l.second;
  return 0;
}

uint32_t liveryOf(const Vehicle& v)
{
  return game::has(kModInSlot) ? vh::invoke<uint32_t>(kModInSlot, v, kLiverySlot) : 0u;
}

// Which of the model's police presets gives this livery: a hidden test car (below you, frozen, invisible)
// gets each preset in turn.
int identifyLivery(const Model& m, uint32_t livery)
{
  if (!livery || livery == 0xFFFFFFFFu || m.presets.size() < 2)
    return 0;
  const Vector3 below = game::offset(game::me(), 0.f, 0.f, -40.f);
  if (!game::loadModel(m.key, 4000))
    return 0;
  Vehicle test;
  game::createVehicle(m.key, below, 0.f, &test);
  game::releaseModel(m.key);
  if (!game::exists(test))
    return 0;
  ENTITY::SET_ENTITY_VISIBLE(test, FALSE);
  ENTITY::SET_ENTITY_COLLISION(test, FALSE, FALSE, FALSE);
  ENTITY::FREEZE_ENTITY_POSITION(test, TRUE);
  int found = 0;
  for (size_t i = 0; i < m.presets.size() && !found; ++i)
  {
    game::applyPreset(test, m.presets[i]);
    WAIT(0);
    const uint32_t got = liveryOf(test);
    core::log("fleet: %s preset %08X has livery %08X (looking for %08X)", m.name, m.presets[i], got, livery);
    if (got == livery)
      found = int(i) + 1;
  }
  game::removeVehicle(test);
  return found;
}
double g_nextLearn = 0;
Vehicle g_preview;

DeptChoice& choiceFor(const std::string& code)
{
  for (auto& c : g_choices)
    if (c.first == code)
      return c.second;
  g_choices.push_back({code, DeptChoice{}});
  return g_choices.back().second;
}

uint64_t learned(const std::string& code)
{
  for (const auto& l : g_learned)
    if (l.first == code)
      return l.second;
  return 0;
}
}

std::vector<Model> choices()
{
  std::vector<Model> m = cruisers(false);
  m.push_back(riotVan());
  return m;
}

void load(const core::Ini& ini)
{
  g_choices.clear();
  g_learned.clear();
  g_learnedLivery.clear();
  for (const auto& kv : ini.kv)
  {
    if (kv.first.rfind("dept_car_", 0) == 0)
    {
      DeptChoice c;
      sscanf(kv.second.c_str(), "%d:%d", &c.model, &c.livery);
      g_choices.push_back({kv.first.substr(9), c});
    }
    else if (kv.first.rfind("dept_seen_", 0) == 0)
      g_learned.push_back({kv.first.substr(10), std::strtoull(kv.second.c_str(), nullptr, 16)});
    else if (kv.first.rfind("dept_livery_", 0) == 0)
      g_learnedLivery.push_back({kv.first.substr(12), atoi(kv.second.c_str())});
  }
}

void save(core::Ini& ini)
{
  for (const auto& c : g_choices)
    ini.set("dept_car_" + c.first, core::fmt("%d:%d", c.second.model, c.second.livery));
  for (const auto& l : g_learned)
    ini.set("dept_seen_" + l.first, core::fmt("%016llX", (unsigned long long)l.second));
  for (const auto& l : g_learnedLivery)
    ini.seti("dept_livery_" + l.first, l.second);
}

void learnTick(double now, const std::string& code)
{
  if (now < g_nextLearn || code.empty())
    return;
  g_nextLearn = now + 6.0;
  const std::vector<Model> known = choices();
  for (const Vehicle& v : game::nearbyVehicles(160.f, 32))
  {
    const Ped d = game::driverOf(v);
    if (!game::exists(d) || !game::isCop(d) || game::isPlayer(d))
      continue;
    const uint64_t m = game::model(v);
    for (const Model& k : known)
    {
      if (k.key != m)
        continue;
      if (learned(code) != m)
      {
        bool found = false;
        for (auto& l : g_learned)
          if (l.first == code)
            l.second = m, found = true;
        if (!found)
          g_learned.push_back({code, m});
        core::log("fleet: the %s police drive the %s", code.c_str(), k.name);
      }
      // And which of its liveries is theirs.
      if (!learnedLivery(code) && !g_liveryBusy && game::distTo(v) < 120.f)
      {
        const uint32_t livery = liveryOf(v);
        core::log("fleet: a %s %s has livery %08X", code.c_str(), k.name, livery);
        g_liveryBusy = true;
        const int n = identifyLivery(k, livery);
        g_liveryBusy = false;
        if (n)
        {
          g_learnedLivery.push_back({code, n});
          core::log("fleet: the %s livery is preset %d of the %s", code.c_str(), n, k.name);
          core::notify("LPDFR learned this department's patrol car livery.");
        }
        else
          g_nextLearn = now + 60.0; // try again on another car in a minute
      }
      return;
    }
  }
}

std::vector<Model> forDepartment(const std::string& code, bool sheriff)
{
  std::vector<Model> out;
  const std::vector<Model> all = choices();
  const DeptChoice c = choiceFor(code);
  auto withLivery = [&](Model m) {
    if (!m.presets.empty())
    {
      const int learnedN = learnedLivery(code);
      const size_t i = c.livery > 0    ? size_t(c.livery - 1) % m.presets.size()
                       : learnedN > 0 ? size_t(learnedN - 1) % m.presets.size()
                                      : std::hash<std::string>{}(code) % m.presets.size();
      m.presets = {m.presets[i]};
    }
    return m;
  };
  if (c.model > 0 && size_t(c.model - 1) < all.size())
    out.push_back(withLivery(all[size_t(c.model - 1)]));
  if (const uint64_t seen = learned(code))
    for (const Model& m : all)
      if (m.key == seen)
        out.push_back(withLivery(m));
  for (const Model& m : cruisers(sheriff))
    out.push_back(withLivery(m));
  return out;
}

int& chosenModel(const std::string& code)
{
  return choiceFor(code).model;
}

int& chosenLivery(const std::string& code)
{
  return choiceFor(code).livery;
}

std::string learnedName(const std::string& code)
{
  const uint64_t seen = learned(code);
  for (const Model& m : choices())
    if (m.key == seen)
      return m.name;
  return "not seen yet";
}

void clearPreview()
{
  if (game::exists(g_preview))
    game::removeVehicle(g_preview);
  g_preview = Vehicle{};
}

void preview(const std::string& code, bool sheriff)
{
  clearPreview();
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your vehicle to see a preview.");
  const std::vector<Model> m = forDepartment(code, sheriff);
  if (m.empty())
    return;
  const Vector3 at = game::offset(game::me(), 0.f, 7.f, 0.f);
  g_preview = spawnVehicle({m.front()}, at, game::heading(game::me()) + 90.f, code);
  if (game::exists(g_preview))
  {
    game::keep(g_preview);
    lightsOnly(g_preview);
    core::notify("Preview: %s. It goes when you leave Settings or preview again.", m.front().name);
  }
  else
    core::notify("That car could not be made here.");
}

std::vector<Model> cruisers(bool sheriffFirst)
{
  std::vector<Model> m = {
      {0xBF0A70C52349C98Full, {0x8BDE041Cu, 0x2CA274DEu, 0x7F8AE636u, 0xD75192A7u}, "Police Stanier"},
      {0x006FB8715D528CAEull, {0x845C4327u, 0x84F29776u, 0x6FCFC207u}, "Police Buffalo"},
      {0x4A107770FE63D53Aull, {0x1FD2CC6Cu}, "Police Buffalo Classic"},
      {0x1226EFAFEE3CCE80ull, {0xF6263CCAu}, "Police Granger"},
  };
  if (sheriffFirst)
    std::rotate(m.begin(), m.end() - 1, m.end());
  return m;
}

Model riotVan()
{
  return {0x0BB9FDEFC4BDE3DBull, {0x0948AC66u, 0x178648E1u, 0x07EC61DCu}, "Police Riot"};
}

Model ambulance()
{
  return {game::modelKey("ambulance2"), {0xFA358EC9u}, "Ambulance"};
}

Model helicopter()
{
  return {game::modelKey("polmav"), {}, "Police Maverick"};
}

bool roadNear(Vector3 around, float distance, Vector3* out, float* heading)
{
  if (!game::has(kClosestNodeWithHeading))
    return false;
  const float back = game::heading(game::me()) + 180.f;
  for (float turn : {0.f, 60.f, -60.f, 120.f, -120.f, 180.f})
  {
    const float a = (back + turn) * 0.0174533f;
    // Game headings: 0 north (+y), 90 west (-x).
    const Vector3 probe = game::vec(around.x - std::sin(a) * distance, around.y + std::cos(a) * distance, around.z);
    alignas(16) float pos[4] = {0, 0, 0, 0};
    alignas(16) float h[4] = {0, 0, 0, 0};
    if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(probe, Any(reinterpret_cast<uintptr_t>(pos)),
                                                         Any(reinterpret_cast<uintptr_t>(h)), 1, 3.f, FALSE))
      continue;
    const Vector3 at = game::vec(pos[0], pos[1], pos[2]);
    const float d = game::dist2d(at, around);
    if ((at.x == 0.f && at.y == 0.f) || d < distance * 0.4f || d > distance * 2.5f)
      continue;
    *out = at;
    *heading = h[0];
    return true;
  }
  return false;
}

bool roadAt(Vector3 probe, Vector3* out, float* heading)
{
  if (!game::has(kClosestNodeWithHeading))
    return false;
  alignas(16) float pos[4] = {0, 0, 0, 0};
  alignas(16) float h[4] = {0, 0, 0, 0};
  if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(probe, Any(reinterpret_cast<uintptr_t>(pos)),
                                                       Any(reinterpret_cast<uintptr_t>(h)), 1, 3.f, FALSE))
    return false;
  if (pos[0] == 0.f && pos[1] == 0.f)
    return false;
  *out = game::vec(pos[0], pos[1], pos[2]);
  if (heading)
    *heading = h[0];
  return true;
}

bool footSpot(Vector3 around, Vector3* out)
{
  constexpr uint64_t kSafeCoord = 0x75BE663549E37178ull, kSideOfRoad = 0x737FF61BE90B904Eull;
  alignas(16) float o[4] = {0, 0, 0, 0};
  if (game::has(kSafeCoord) &&
      PATHFIND::GET_SAFE_COORD_FOR_PED(around, TRUE, Any(reinterpret_cast<uintptr_t>(o)), 16) && o[2] != 0.f &&
      game::dist2d(game::vec(o[0], o[1], 0.f), around) < 60.f)
  {
    *out = game::vec(o[0], o[1], o[2]);
    return true;
  }
  if (game::has(kSideOfRoad) && PATHFIND::GET_POSITION_BY_SIDE_OF_ROAD(around, -1, Any(reinterpret_cast<uintptr_t>(o))) &&
      o[2] != 0.f && game::dist2d(game::vec(o[0], o[1], 0.f), around) < 60.f)
  {
    *out = game::vec(o[0], o[1], o[2]);
    return true;
  }
  return false;
}

bool curbNear(Vector3 around, Vector3* out)
{
  if (!game::has(kClosestNodeWithHeading))
    return false;
  alignas(16) float pos[4] = {0, 0, 0, 0};
  alignas(16) float h[4] = {0, 0, 0, 0};
  if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(around, Any(reinterpret_cast<uintptr_t>(pos)),
                                                       Any(reinterpret_cast<uintptr_t>(h)), 1, 3.f, FALSE))
    return false;
  const Vector3 node = game::vec(pos[0], pos[1], pos[2]);
  if ((node.x == 0.f && node.y == 0.f) || game::dist2d(node, around) > 40.f)
    return false;
  // Heading 0 is north and turns anticlockwise: the right-hand side is (cos h, sin h).
  const float a = h[0] * 0.0174533f;
  *out = game::vec(node.x + std::cos(a) * 3.5f, node.y + std::sin(a) * 3.5f, node.z);
  return true;
}

Vehicle spawnVehicle(const std::vector<Model>& models, Vector3 at, float heading, const std::string& presetKey)
{
  Vehicle car;
  for (const Model& m : models)
  {
    if (!m.key || !game::loadModel(m.key, 4000))
      continue;
    const bool made = game::createVehicle(m.key, game::vec(at.x, at.y, at.z + 0.5f), heading, &car);
    game::releaseModel(m.key);
    if (!made)
      continue;
    if (!m.presets.empty())
    {
      const uint32_t preset = m.presets[std::hash<std::string>{}(presetKey) % m.presets.size()];
      const bool applied = game::applyPreset(car, preset);
      core::log("fleet: %s with preset %08X (%s)", m.name, preset, applied ? "applied" : "preset native missing");
    }
    else
      core::log("fleet: %s", m.name);
    return car;
  }
  return Vehicle{};
}

Ped spawnPed(const std::vector<std::string>& models, Vector3 at, float heading)
{
  for (const std::string& name : models)
  {
    const uint64_t key = game::modelKey(name.c_str());
    if (!game::loadModel(key, 4000))
      continue;
    Ped p;
    const bool made = game::createPed(key, at, heading, &p);
    game::releaseModel(key);
    if (made)
      return p;
  }
  return Ped{};
}

void lightsOnly(const Vehicle& v)
{
  constexpr uint64_t kMutedSirens = 0xA8F21F3C1960BF50ull;
  if (!game::exists(v))
    return;
  game::siren(v, true);
  if (game::has(kMutedSirens))
    vh::invoke<void>(kMutedSirens, v, TRUE);
}
}
