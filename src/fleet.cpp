#include "fleet.h"
#include "slots.inc"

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
// A department's police look as seen on its real cars: the model and the parts in the police slots
// (livery, light bar, sirens). Fitted on top of a police preset (which gives the police kit).
struct Look
{
  std::string code;
  uint64_t model = 0;
  std::vector<std::pair<uint32_t, uint32_t>> parts; // (slot, item)
};
std::vector<Look> g_looks;
// Slots from Kerosene's part list.
constexpr uint32_t kSlotLightBar = 0x3DF45510u, kSlotSirens = 0x290F4879u, kSlotInteriorSirens = 0x89FF4ACFu,
                   kSlotSirenSound = 0x6BB95519u, kSlotLivery2 = 0x46268FEEu, kSlotEmergencyNumber = 0x0DE015EAu;
constexpr uint64_t kRemoveModItem = 0xBAF45734DD937C4Eull; // _REMOVE_MOD_ITEM_FROM_VEHICLE (VISE)
// A police look is the part in every slot of a real local police car: copied exactly onto ours.
// Presets you marked as having no working lights (slicktops): never picked again.
std::vector<uint32_t> g_noLights;
std::vector<std::pair<std::string, uint32_t>> g_lastPreset; // department -> preset of its last car
std::vector<std::string> g_forgotten;                        // looks to blank out in lpdfr.ini
// Livery lab: (car model, livery part) -> department key. The same part is a different picture on each
// model, so answers are per model.
struct Assigned
{
  uint64_t model;
  uint32_t part;
  std::string dept;
};
std::vector<Assigned> g_assigned;
constexpr uint64_t kStanierKey = 0xBF0A70C52349C98Full; // the first lab answers were given on the Stanier
// Every police livery part seen (the livery slot's item); a preset rolls one of them at random.
std::vector<uint32_t> g_liveries = {
    0x05945925, 0x0D191472, 0x0F356A32, 0x1C73557D, 0x2345C806, 0x234E1D4F, 0x339344D3, 0x45B1B20F,
    0x538BB369, 0x53AA5D6B, 0x66638BA5, 0x6C59E819, 0x785A294A, 0x793A7E44, 0x86CFFC62, 0x888559CA,
    0x926AEE6A, 0x99519785, 0x9F460E3C, 0xB0D9AA70, 0xB461449C, 0xB96B3FAB, 0xBFAA7DA1, 0xC0591FC3,
    0xC2EB1A2B, 0xC3CAC7BF, 0xCCDE16F5, 0xDA815EA1, 0xDEC09781, 0xE509D6D6, 0xF5C4D7C1};
bool g_liveriesChanged = false;
std::vector<Vehicle> g_ours; // vehicles LPDFR made: never learned from
constexpr uint64_t kAddModItem = 0xF8D9720AB9633C40ull; // _ADD_MOD_ITEM_TO_VEHICLE (VISE)

bool isOurs(const Vehicle& v)
{
  g_ours.erase(std::remove_if(g_ours.begin(), g_ours.end(), [](const Vehicle& o) { return !game::exists(o); }),
               g_ours.end());
  return std::find(g_ours.begin(), g_ours.end(), v) != g_ours.end();
}

const Look* lookFor(const std::string& code, uint64_t model)
{
  for (const Look& l : g_looks)
    if (l.code == code && l.model == model)
      return &l;
  return nullptr;
}
constexpr uint64_t kModInSlot = 0x5F92584040AFFA8Bull; // _GET_CURRENT_MOD_ITEM_IN_SLOT_ON_VEHICLE
constexpr uint32_t kLiverySlot = 0x805D8F10u;          // "Livery / Wrap" (Kerosene's part list)


uint32_t partIn(const Vehicle& v, uint32_t slot)
{
  if (!game::has(kModInSlot))
    return 0u;
  const uint32_t item = vh::invoke<uint32_t>(kModInSlot, v, slot);
  return item == 0xFFFFFFFFu ? 0u : item;
}

uint32_t liveryOf(const Vehicle& v)
{
  return partIn(v, kLiverySlot);
}

void noteLivery(uint32_t part)
{
  if (part && std::find(g_liveries.begin(), g_liveries.end(), part) == g_liveries.end())
  {
    g_liveries.push_back(part);
    g_liveriesChanged = true;
    core::log("fleet: new police livery %08X", part);
  }
}

// Puts one livery on (taking off whatever livery it has).
void setLivery(const Vehicle& v, uint32_t part)
{
  if (!game::has(kAddModItem))
    return;
  const uint32_t have = liveryOf(v);
  if (have == part)
    return;
  if (have && game::has(kRemoveModItem))
    vh::invoke<void>(kRemoveModItem, v, have);
  vh::invoke<void>(kAddModItem, v, part);
}


// Fits a department's look exactly: in each look slot, whatever doesn't match is taken off and the
// learned part put on (so liveries never stack).
void fitLook(const Vehicle& v, const std::vector<std::pair<uint32_t, uint32_t>>& parts)
{
  if (!game::has(kAddModItem))
    return;
  for (uint32_t slot : kAllSlots)
  {
    uint32_t want = 0;
    for (const auto& pr : parts)
      if (pr.first == slot)
        want = pr.second;
    const uint32_t have = partIn(v, slot);
    if (have == want)
      continue;
    if (have && game::has(kRemoveModItem))
      vh::invoke<void>(kRemoveModItem, v, have);
    if (want)
      vh::invoke<void>(kAddModItem, v, want);
  }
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

// More police models (preset hashes from Kerosene's vehicles.txt).
const Model kMontagne = {0xAB8A9425D879B1C4ull, {0xB6213FB3u}, "Police Montagne"};
const Model kLowline = {0xE72C86983FEF4C16ull,
                        {0x25A217E7u, 0xFEB8CA15u, 0xF8C7DE61u, 0xA8CE1EF9u, 0x8FAD92A8u, 0xAA183385u},
                        "Police Lowline"};
const Model kBison = {0x090032E09079F6FEull, {0x272B583Fu, 0x916E4C03u}, "Police Bison 1800"};
const Model kLandstalker = {0x0969E976D376E60Bull, {0x82D4A58Cu}, "Police Landstalker"};
const Model kGauntlet = {0x1E4C5B339626C217ull, {0x087D0BC4u, 0x829DF565u}, "Police Gauntlet"};

std::vector<Model> choices()
{
  std::vector<Model> m = cruisers(false);
  for (const Model& x : {kMontagne, kLowline, kBison, kLandstalker, kGauntlet})
    m.push_back(x);
  m.push_back(riotVan());
  return m;
}

// The models each agency drives, from the LCPDFR "VI BOLO" community database of in-game screenshots
// (lcpdfr.com/vi-bolo/vehicles). The livery is learned from their cars on the street.
std::vector<Model> agencyModels(const std::string& key)
{
  const std::vector<Model> all = cruisers(false);
  const Model& stanier = all[0];
  const Model& buffalo = all[1];
  const Model& granger = all[3];
  struct Row
  {
    const char* key;
    std::vector<Model> models;
  };
  const std::vector<Row> rows = {
      {"Vice_City_PD", {stanier, buffalo, kLowline, kMontagne}},
      {"Vice_Beach_PD", {buffalo, kBison}},
      {"Hamlet_PD", {stanier, granger}},
      {"Capri_PD", {buffalo, kLandstalker}},
      {"Belville_PD", {buffalo, kLandstalker}},
      {"Leonard_Co__Sheriff", {stanier, kMontagne, kLowline}},
      {"Kelly_Co__Sheriff", {kMontagne, kBison}},
      {"Mariana_Co__Sheriff", {granger, kLowline}},
      {"Lummox_Co__Sheriff", {stanier, granger}},
      {"Port_Gellhorn_PD", {stanier, kBison}},
      {"Ambrosia_PD", {kLowline, kBison}},
  };
  for (const Row& r : rows)
    if (key == r.key)
      return r.models;
  return {};
}

void load(const core::Ini& ini)
{
  g_choices.clear();
  g_learned.clear();
  g_looks.clear();
  g_assigned.clear();
  g_noLights.clear();
  {
    const std::string v = ini.get("slicktop_presets");
    for (size_t at = 0; at < v.size();)
    {
      g_noLights.push_back(uint32_t(std::strtoul(v.c_str() + at, nullptr, 16)));
      const size_t comma = v.find(',', at);
      if (comma == std::string::npos)
        break;
      at = comma + 1;
    }
  }
  for (const auto& kv : ini.kv)
  {
    if (kv.first.rfind("dept_car_", 0) == 0)
    {
      DeptChoice c;
      sscanf(kv.second.c_str(), "%d:%d", &c.model, &c.livery);
      g_choices.push_back({kv.first.substr(9), c});
    }
    else if (kv.first.rfind("dept_model_", 0) == 0)
      g_learned.push_back({kv.first.substr(11), std::strtoull(kv.second.c_str(), nullptr, 16)});
    else if (kv.first.rfind("livpart_", 0) == 0 && kv.first.size() == 16)
    {
      // Older answers, given on the Stanier.
      const uint32_t part = uint32_t(std::strtoul(kv.first.c_str() + 8, nullptr, 16));
      if (!kv.second.empty())
        g_assigned.push_back({kStanierKey, part, kv.second});
      noteLivery(part);
      g_liveriesChanged = true;
    }
    else if (kv.first.rfind("livery_", 0) == 0 && kv.first.size() == 32 && kv.first[23] == '_')
    {
      const uint64_t model = std::strtoull(kv.first.substr(7, 16).c_str(), nullptr, 16);
      const uint32_t part = uint32_t(std::strtoul(kv.first.c_str() + 24, nullptr, 16));
      bool dup = false;
      for (Assigned& a : g_assigned)
        if (a.model == model && a.part == part)
          a.dept = kv.second, dup = true;
      if (!kv.second.empty() && !dup)
        g_assigned.push_back({model, part, kv.second});
      noteLivery(part);
    }
    else if (kv.first == "police_liveries")
      for (size_t i = 0; i + 8 <= kv.second.size(); i += 9)
        noteLivery(uint32_t(std::strtoul(kv.second.substr(i, 8).c_str(), nullptr, 16)));
    else if (kv.first.rfind("dept_look_", 0) == 0)
    {
      // model:slot=item,slot=item...
      Look l;
      l.code = kv.first.substr(10);
      const std::string& v = kv.second;
      l.model = std::strtoull(v.c_str(), nullptr, 16);
      size_t at = v.find(':');
      while (at != std::string::npos && at + 1 < v.size())
      {
        unsigned int slot = 0, item = 0;
        if (sscanf(v.c_str() + at + 1, "%x=%x", &slot, &item) == 2)
          l.parts.push_back({slot, item});
        at = v.find(',', at + 1);
      }
      if (l.model)
        g_looks.push_back(l);
    }
  }
}

void save(core::Ini& ini)
{
  for (const auto& c : g_choices)
    ini.set("dept_car_" + c.first, core::fmt("%d:%d", c.second.model, c.second.livery));
  for (const auto& l : g_learned)
    ini.set("dept_model_" + l.first, core::fmt("%016llX", (unsigned long long)l.second));
  {
    std::string v;
    for (uint32_t p : g_noLights)
      v += core::fmt("%s%08X", v.empty() ? "" : ",", p);
    ini.set("slicktop_presets", v);
  }
  for (uint32_t part : g_liveries)
    ini.set(core::fmt("livpart_%08X", part), ""); // old format, moved to livery_<model>_<part>
  for (const Assigned& a : g_assigned)
    ini.set(core::fmt("livery_%016llX_%08X", (unsigned long long)a.model, a.part), a.dept);
  if (g_liveriesChanged)
  {
    std::string all;
    for (uint32_t part : g_liveries)
      all += core::fmt("%s%08X", all.empty() ? "" : ",", part);
    ini.set("police_liveries", all);
  }
  for (const std::string& code : g_forgotten)
    ini.set("dept_look_" + code, "");
  g_forgotten.clear();
  for (const Look& l : g_looks)
  {
    std::string v = core::fmt("%016llX:", (unsigned long long)l.model);
    for (size_t i = 0; i < l.parts.size(); ++i)
      v += core::fmt("%s%08X=%08X", i ? "," : "", l.parts[i].first, l.parts[i].second);
    ini.set("dept_look_" + l.code, v);
  }
}

namespace
{
// The agency of a police officer by their uniform (ped model s_m_x_<code>_policeambient_00 / s_f_x_...).
std::string uniformCode(uint64_t pedModel)
{
  static std::vector<std::pair<uint64_t, std::string>> table;
  if (table.empty())
    for (const char* c : {"ab", "bv", "ca", "ha", "kc", "kl", "lc", "lx", "mc", "pg", "vb", "vc", "vd", "wb", "ws"})
      for (const char* sex : {"m", "f"})
        table.push_back({game::modelKey(core::fmt("s_%s_x_%s_policeambient_00", sex, c).c_str()), c});
  for (const auto& t : table)
    if (t.first == pedModel)
      return t.second;
  return std::string();
}
}

void learnTick(double now, const std::string&)
{
  if (now < g_nextLearn)
    return;
  g_nextLearn = now + 6.0;
  const std::vector<Model> known = choices();
  for (const Vehicle& v : game::nearbyVehicles(160.f, 32))
  {
    const Ped d = game::driverOf(v);
    if (!game::exists(d) || !game::isCop(d) || game::isPlayer(d) || game::claimed(d) || isOurs(v))
      continue;
    // Whose car it is: the driver's uniform says which agency (a car passing through another
    // agency's area is still learned for its own).
    const std::string uc = uniformCode(game::model(d));
    if (uc.empty())
      continue;
    const std::string code = "uniform_" + uc;
    noteLivery(liveryOf(v));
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
      // And their police look: the parts in the livery and emergency slots of their cars.
      if ((!lookFor(code, m) || lookFor(code, m)->parts.size() < 8) && game::distTo(v) < 120.f)
      {
        Look l;
        l.code = code;
        l.model = m;
        for (uint32_t slot : kAllSlots)
          if (const uint32_t item = partIn(v, slot))
            l.parts.push_back({slot, item});
        if (!l.parts.empty())
        {
          g_looks.erase(std::remove_if(g_looks.begin(), g_looks.end(),
                                       [&](const Look& o) { return o.code == code && o.model == m; }),
                        g_looks.end());
          g_looks.push_back(l);
          core::log("fleet: the %s %s look: %d part(s), livery %08X", code.c_str(), k.name, int(l.parts.size()),
                    partIn(v, kLiverySlot));
          core::notify("LPDFR learned this department's patrol car livery.");
        }
      }
      return;
    }
  }
}

std::vector<Model> forDepartment(const std::string& code, const std::string& uniform, bool sheriff)
{
  std::vector<Model> out;
  const std::vector<Model> all = choices();
  const DeptChoice c = choiceFor(code);
  auto withLivery = [&](Model m) {
    // Presets marked as slicktops are left out (unless that's all there is).
    std::vector<uint32_t> lit;
    for (uint32_t p : m.presets)
      if (std::find(g_noLights.begin(), g_noLights.end(), p) == g_noLights.end())
        lit.push_back(p);
    if (!lit.empty())
      m.presets = lit;
    if (!m.presets.empty())
    {
      const size_t i = c.livery > 0 ? size_t(c.livery - 1) % m.presets.size()
                                    : std::hash<std::string>{}(code) % m.presets.size();
      m.presets = {m.presets[i]};
    }
    return m;
  };
  if (c.model > 0 && size_t(c.model - 1) < all.size())
    out.push_back(withLivery(all[size_t(c.model - 1)]));
  // A car of theirs whose look was learned (from officers in their uniform), then what they drive, then
  // any cruiser.
  for (const Look& l : g_looks)
    if (l.code == "uniform_" + uniform)
      for (const Model& m : all)
        if (m.key == l.model)
          out.push_back(withLivery(m));
  for (const Model& m : agencyModels(code))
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

std::string learnedName(const std::string& uniform)
{
  uint64_t seen = 0;
  for (const Look& l : g_looks)
    if (l.code == "uniform_" + uniform)
      seen = l.model;
  for (const Model& m : choices())
    if (m.key == seen)
      return m.name;
  return "not seen yet";
}

std::string assignment(uint64_t model, uint32_t part)
{
  for (const Assigned& a : g_assigned)
    if (a.model == model && a.part == part)
      return a.dept;
  return std::string();
}

void assign(uint64_t model, uint32_t part, const std::string& deptKey)
{
  bool found = false;
  for (Assigned& a : g_assigned)
    if (a.model == model && a.part == part)
      a.dept = deptKey, found = true;
  if (!found)
    g_assigned.push_back({model, part, deptKey});
  core::log("livery lab: %016llX livery %08X -> %s", (unsigned long long)model, part,
            deptKey.empty() ? "(unassigned)" : deptKey.c_str());
}

std::vector<uint32_t> liveriesOf(const std::string& deptKey, uint64_t model)
{
  std::vector<uint32_t> out;
  for (const Assigned& a : g_assigned)
    if (a.dept == deptKey && a.model == model)
      out.push_back(a.part);
  return out;
}

std::vector<uint32_t> liveryParts()
{
  return g_liveries;
}

void labShow(int model, int livery)
{
  const std::vector<Model> all = choices();
  if (model < 0 || size_t(model) >= all.size() || livery < 0 || size_t(livery) >= g_liveries.size())
    return;
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your vehicle to see the cars.");
  const uint32_t part = g_liveries[size_t(livery)];
  // The same car stays; only its livery changes (a new car when the model changes).
  if (!game::exists(g_preview) || game::model(g_preview) != all[size_t(model)].key)
  {
    clearPreview();
    Model m = all[size_t(model)];
    if (!m.presets.empty())
      m.presets = {m.presets.front()};
    const Vector3 at = game::offset(game::me(), 0.f, 7.f, 0.f);
    g_preview = spawnVehicle({m}, at, game::heading(game::me()) + 90.f, "");
    if (!game::exists(g_preview))
      return;
    game::keep(g_preview);
    lightsOnly(g_preview);
  }
  setLivery(g_preview, part);
  core::log("livery lab: showing livery %08X on the %s (it now has %08X)", part, all[size_t(model)].name,
            liveryOf(g_preview));
}

bool markNoLights(const std::string& code)
{
  for (const auto& lp : g_lastPreset)
    if (lp.first == code)
    {
      if (std::find(g_noLights.begin(), g_noLights.end(), lp.second) == g_noLights.end())
        g_noLights.push_back(lp.second);
      core::log("fleet: preset %08X marked as having no lights", lp.second);
      return true;
    }
  return false;
}

void forgetLook(const std::string& uniform)
{
  const std::string code = "uniform_" + uniform;
  g_forgotten.push_back(code);
  g_looks.erase(std::remove_if(g_looks.begin(), g_looks.end(), [&](const Look& l) { return l.code == code; }),
                g_looks.end());
}

void clearPreview()
{
  if (game::exists(g_preview))
    game::removeVehicle(g_preview);
  g_preview = Vehicle{};
}

void preview(const std::string& code, const std::string& uniform, bool sheriff)
{
  clearPreview();
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your vehicle to see a preview.");
  const std::vector<Model> m = forDepartment(code, uniform, sheriff);
  if (m.empty())
    return;
  const Vector3 at = game::offset(game::me(), 0.f, 7.f, 0.f);
  g_preview = spawnVehicle({m.front()}, at, game::heading(game::me()) + 90.f, code, uniform);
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

void bringClose(const Vehicle& v, Vector3 around)
{
  if (!game::exists(v))
    return;
  Vector3 at;
  float h = game::heading(game::me());
  if (!curbNear(around, &at) && !roadNear(around, 30.f, &at, &h))
  {
    const Vector3 behind = game::offset(game::me(), 0.f, -30.f, 0.f);
    at = game::vec(behind.x, behind.y, around.z);
  }
  game::teleport(v, game::vec(at.x, at.y, at.z + 0.5f));
  game::setHeading(v, h);
  core::log("fleet: a unit that couldn't get through was brought %.0f m from you", game::dist2d(at, around));
}

Vehicle spawnVehicle(const std::vector<Model>& models, Vector3 at, float heading, const std::string& presetKey,
                     const std::string& uniform)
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
    g_ours.push_back(car);
    if (!m.presets.empty())
    {
      const uint32_t preset = m.presets[std::hash<std::string>{}(presetKey) % m.presets.size()];
      const bool applied = game::applyPreset(car, preset);
      bool known = false;
      for (auto& lp : g_lastPreset)
        if (lp.first == presetKey)
          lp.second = preset, known = true;
      if (!known)
        g_lastPreset.push_back({presetKey, preset});
      core::log("fleet: %s with preset %08X (%s)", m.name, preset, applied ? "applied" : "preset native missing");
    }
    else
      core::log("fleet: %s", m.name);
    // The department's own look, as seen on its cars.
    if (const Look* look = lookFor("uniform_" + uniform, m.key))
    {
      fitLook(car, look->parts);
      core::log("fleet: fitted the look of the %s officers' %s", uniform.c_str(), m.name);
    }
    // The liveries you assigned to this department win; otherwise a livery you assigned to another
    // department (or to no police at all) is re-rolled.
    const std::vector<uint32_t> mine = liveriesOf(presetKey, m.key);
    if (!presetKey.empty() && !mine.empty())
      setLivery(car, mine[size_t(std::rand()) % mine.size()]);
    else if (!presetKey.empty() && !m.presets.empty())
      for (int t = 0; t < 6; ++t)
      {
        const std::string a = assignment(m.key, liveryOf(car));
        if (a.empty() || a == presetKey)
          break;
        game::applyPreset(car, m.presets[size_t(std::rand()) % m.presets.size()]);
      }
    noteLivery(liveryOf(car));
    core::log("fleet: %s livery %08X (%s)", m.name, liveryOf(car),
              mine.empty() ? "no livery assigned to this department" : "assigned in the livery lab");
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
