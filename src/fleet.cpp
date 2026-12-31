#include "fleet.h"
#include "carsetup.h"
#include "mimic.h"
#include "parking.h"
#include "slots.inc"
#include "paints.inc"
#include "paint_candidates.inc"
#include "police.h"
#include "rolling.h"

namespace elights
{
void reload(); // elights.cpp: its lpdfr.ini switch is read again
}

namespace fleet
{
namespace
{
// lpdfr.ini whole_car_presets, backup_builder and units_keep_rolling: -1 not read yet (or to be read again, reload()).
int g_wholePresets = -1, g_useBuilder = -1, g_keepRolling = -1;

// The cars and people made by the job the builder is in now: only that job knows of them until it's done (clear()).
void* g_builderFiber = nullptr;
std::vector<Vehicle> g_jobCars;
std::vector<Ped> g_jobPeople;

bool onBuilder()
{
  return g_builderFiber && GetCurrentFiber() == g_builderFiber;
}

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
  // Every other part on the car, from the game's own list (its light bar and sirens among them: they sit in
  // slots outside the known list).
  std::vector<uint32_t> extra;
  uint32_t preset = 0; // the police preset to build it on (a game recipe's base); 0: LPDFR picks one
  // A game recipe's whole car: the model's police spec and every part of it, handed to the game as one preset.
  uint32_t spec = 0;
  std::vector<uint32_t> whole;
  bool plain = false; // an undercover car: no livery on it, and none of the model's police presets in its place
  // Your own picks (customize): the parts they put on, and what comes off each time the game brings it along again.
  std::vector<uint32_t> picked, never;
};

// The game's list of the parts on a car (_GET_MOD_ITEMS_ON_VEHICLE, as Kerosene reads it: a pointer to the
// game's managed array lands in the first cell; the count at +0x10, 4-byte hashes from +0x28).
constexpr uint64_t kItemsOn = 0xA94B764BC661FD57ull;
constexpr uint64_t kModInstalled = 0x2A3EF9B7C56C783Aull; // _IS_MOD_INSTALLED_ON_VEHICLE
bool readableMem(uint64_t p, size_t n)
{
  return core::readable(p, n);
}
std::vector<uint32_t> itemsOn(const Vehicle& v)
{
  std::vector<uint32_t> out;
  if (!game::exists(v) || !game::has(kItemsOn))
    return out;
  alignas(16) uint64_t buf[8] = {};
  vh::invoke<void>(kItemsOn, v, reinterpret_cast<Any>(buf));
  const uint64_t arr = buf[0];
  if (!readableMem(arr, 0x28))
    return out;
  // The game's own readers of such an array (its vehicle create and preset natives, 1.0.2.1) take the count at +8
  // and the size of an element at +0x10, 4 for a list of hashes: read as the count, +0x10 gave four parts of every
  // car (Kerosene's notes have the same four).
  const uint32_t* head = reinterpret_cast<const uint32_t*>(arr);
  const uint64_t count = head[2], size = head[4] ? head[4] : 4;
  if (count == 0 || count > 1024 || size < 4 || size > 64 || !readableMem(arr + 0x28, size_t(count * size)))
    return out;
  for (uint64_t i = 0; i < count; ++i)
  {
    uint32_t item = 0;
    std::memcpy(&item, reinterpret_cast<const uint8_t*>(arr + 0x28 + i * size), 4);
    if (item)
      out.push_back(item);
  }
  return out;
}
std::vector<Look> g_looks;
// Whole cars you saved in the livery lab for a department (code = department key): every part slot,
// paint and livery layers included, so the car is rebuilt exactly.
std::vector<Look> g_saved;
std::vector<std::string> g_savedCleared; // departments whose saved cars were all deleted

// The paint slots (primary, secondary, pearlescent and the fourth paint layer). They read empty through the slot
// reader even while painted, so what's in them is found in the car's own part list.
bool isPaintSlot(uint32_t slot)
{
  switch (slot)
  {
  case 0xFDB508CBu: case 0x96853611u: case 0x5A3D8325u: case 0x32A87BF6u: // primary, secondary, third, fourth
  case 0xE2A9482Fu: case 0xCA4430C4u:                                     // fourth, fifth (Kerosene's names)
  case 0xACE68306u: case 0x7F520968u: case 0x05271C29u:                   // each layer's finish (a factory paint's)
  case 0x6111A819u: case 0x0EE0D415u: case 0xAF7C31ECu: case 0x6B7CD98Du: case 0xFCC27E2Bu: // premixes
  case 0x45080836u: case 0x1B060A0Cu:                                     // factory paint, paint type
    return true;
  default:
    return false;
  }
}

// The slot a part goes in (_GET_VEHICLE_MOD_ITEM_SLOT), remembered: a part's slot never changes. 0: unknown.
constexpr uint64_t kItemSlot = 0xAC7E989CA0303B7Aull;
uint32_t slotOf(uint32_t item)
{
  static std::vector<std::pair<uint32_t, uint32_t>> s_known;
  for (const auto& k : s_known)
    if (k.first == item)
      return k.second;
  if (!game::has(kItemSlot))
    return 0;
  const uint32_t slot = uint32_t(vh::invoke<uint64_t>(kItemSlot, uint64_t(item)));
  if (slot && slot != 0xFFFFFFFFu)
  {
    s_known.push_back({item, slot});
    return slot;
  }
  return 0;
}

// A real car's paint is read from its part list (the slot reader says the paint slots are empty), so it lands
// among the other parts, and those go on with the game's plain add: on top of the factory paint, which stays (the
// cars came out in factory pearl blue or silver), and never checked. Moved into the look's slots instead, it's
// fitted like a slot part (the old paint taken off first, then the new one) and checked, with another paint of the
// same colour tried if the car won't take it. A second paint for a slot already filled is dropped.
void paintsToSlots(Look& l)
{
  if (!game::has(kItemSlot))
    return;
  int moved = 0;
  for (size_t i = 0; i < l.extra.size();)
  {
    const uint32_t slot = slotOf(l.extra[i]);
    if (!isPaintSlot(slot))
    {
      ++i;
      continue;
    }
    if (std::none_of(l.parts.begin(), l.parts.end(), [&](const auto& p) { return p.first == slot && p.second != 0; }))
    {
      bool placed = false;
      for (auto& p : l.parts)
        if (p.first == slot)
          p.second = l.extra[i], placed = true; // the slot was listed as empty: it gets the paint
      if (!placed)
        l.parts.push_back({slot, l.extra[i]});
      ++moved;
    }
    l.extra.erase(l.extra.begin() + long(i));
  }
  if (moved)
    core::log("fleet: %d paint(s) of a %s look moved to its paint slots", moved, l.code.c_str());
}

// A look as a car is built from it: its paint in the paint slots, and no paint stand-ins.
Look readyLook(Look l)
{
  paintsToSlots(l);
  // No car the game built holds a paint stand-in (a factory paint, a paint type, a premix): the street cars read
  // from saves carry only the paint parts they stand for. Fitted, Powder went on and the paint parts didn't.
  l.parts.erase(std::remove_if(l.parts.begin(), l.parts.end(),
                               [](const std::pair<uint32_t, uint32_t>& sp) {
                                 switch (sp.first)
                                 {
                                 case 0x45080836u: case 0x1B060A0Cu: case 0x6111A819u: case 0x0EE0D415u:
                                 case 0xAF7C31ECu: case 0x6B7CD98Du: case 0xFCC27E2Bu:
                                   return true;
                                 default:
                                   return false;
                                 }
                               }),
                l.parts.end());
  return l;
}

Look parseLook(const std::string& code, const std::string& v)
{
  Look l;
  l.code = code;
  l.model = std::strtoull(v.c_str(), nullptr, 16);
  // model:slot=item,slot=item...|extra,extra...
  const size_t bar = v.find('|');
  const std::string partsText = v.substr(0, bar);
  size_t at = partsText.find(':');
  while (at != std::string::npos && at + 1 < partsText.size())
  {
    unsigned int slot = 0, item = 0;
    if (sscanf(partsText.c_str() + at + 1, "%x=%x", &slot, &item) == 2)
      l.parts.push_back({slot, item});
    at = partsText.find(',', at + 1);
  }
  if (bar != std::string::npos)
    for (size_t i = bar + 1; i + 8 <= v.size(); i += 9)
      if (const uint32_t x = uint32_t(std::strtoul(v.substr(i, 8).c_str(), nullptr, 16)))
        l.extra.push_back(x);
  paintsToSlots(l); // looks saved before paint went in its slots
  return l;
}

std::string lookText(const Look& l)
{
  std::string s = core::fmt("%016llX:", (unsigned long long)l.model);
  for (size_t i = 0; i < l.parts.size(); ++i)
    s += core::fmt("%s%08X=%08X", i ? "," : "", l.parts[i].first, l.parts[i].second);
  if (!l.extra.empty())
  {
    s += "|";
    for (size_t i = 0; i < l.extra.size(); ++i)
      s += core::fmt("%s%08X", i ? "," : "", l.extra[i]);
  }
  return s;
}
// Slots from Kerosene's part list.
constexpr uint32_t kSlotLightBar = 0x3DF45510u, kSlotSirens = 0x290F4879u, kSlotInteriorSirens = 0x89FF4ACFu,
                   kSlotSirenSound = 0x6BB95519u, kSlotLivery2 = 0x46268FEEu, kSlotEmergencyNumber = 0x0DE015EAu;
constexpr uint64_t kRemoveModItem = 0xBAF45734DD937C4Eull; // _REMOVE_MOD_ITEM_FROM_VEHICLE (VISE)
// A police look is the part in every slot of a real local police car: copied exactly onto ours.
// Presets you marked as having no working lights (slicktops): never picked again.
std::vector<uint32_t> g_noLights;
std::vector<std::pair<std::string, uint32_t>> g_lastPreset; // department -> preset of its last car
std::vector<std::string> g_forgotten;                        // looks to blank out in lpdfr.ini
// Every police livery part seen (the livery slot's item); a preset rolls one of them at random.
std::vector<uint32_t> g_liveries = {
    0x05945925, 0x0D191472, 0x0F356A32, 0x1C73557D, 0x2345C806, 0x234E1D4F, 0x339344D3, 0x45B1B20F,
    0x538BB369, 0x53AA5D6B, 0x66638BA5, 0x6C59E819, 0x785A294A, 0x793A7E44, 0x86CFFC62, 0x888559CA,
    0x926AEE6A, 0x99519785, 0x9F460E3C, 0xB0D9AA70, 0xB461449C, 0xB96B3FAB, 0xBFAA7DA1, 0xC0591FC3,
    0xC2EB1A2B, 0xC3CAC7BF, 0xCCDE16F5, 0xDA815EA1, 0xDEC09781, 0xE509D6D6, 0xF5C4D7C1};
bool g_liveriesChanged = false;
std::vector<Vehicle> g_ours; // vehicles LPDFR made: never learned from
constexpr uint64_t kAddModItem = 0xF8D9720AB9633C40ull; // _ADD_MOD_ITEM_TO_VEHICLE (VISE): (vehicle, item, false)

// Fits an item as the mod shop does: (vehicle, item, false), four cells. Called with two, the native read its third
// argument from whatever the last call left in that cell, and paints and some parts were refused (Kerosene's tested
// form, vehcustom.cpp: "fit with 0xF8D9720AB9633C40 (vehicle, item, false: four cells)").
void fitItem(const Vehicle& v, uint32_t item)
{
  vh::invoke<void>(kAddModItem, v, uint64_t(item), uint64_t(0));
}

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
  // It answers with the slot itself when it can't tell (Kerosene, vehcustom.cpp): that's no item.
  return item == 0xFFFFFFFFu || item == slot ? 0u : item;
}

uint32_t liveryOf(const Vehicle& v)
{
  return partIn(v, kLiverySlot);
}

void noteLivery(uint32_t part, bool saved = false)
{
  if (part && std::find(g_liveries.begin(), g_liveries.end(), part) == g_liveries.end())
  {
    g_liveries.push_back(part);
    g_liveriesChanged = true;
    if (!saved) // (not one read back from lpdfr.ini)
      core::log("fleet: new police livery %08X", part);
  }
}

// Fits a department's look exactly: in each look slot, whatever doesn't match is taken off and the
// learned part put on (so liveries never stack).
void fitOnce(const Vehicle& v, const std::vector<std::pair<uint32_t, uint32_t>>& parts);

// Part changes land a frame or more later: let what's pending (a preset) land first, fit, then check
// again and fit whatever didn't take.
void fitLook(const Vehicle& v, const std::vector<std::pair<uint32_t, uint32_t>>& parts)
{
  for (int i = 0; i < 4; ++i)
    WAIT(0);
  for (int pass = 0; pass < 3; ++pass)
  {
    fitOnce(v, parts);
    for (int i = 0; i < 3; ++i)
      WAIT(0);
  }
}

// Rebuilt cars are checked again for a few seconds: parts the game changed after the fit are put back.
struct Verify
{
  Vehicle v;
  std::vector<std::pair<uint32_t, uint32_t>> parts;
  double at;
  int tries;
  std::vector<std::pair<uint32_t, uint32_t>> preset; // what the preset had in those slots (0: nothing)
  uint32_t barPreset = 0;  // the preset that brought the light bar: put back if the saved look took it off
  uint64_t model = 0;
  std::vector<uint32_t> refused; // paints this car wouldn't take (another of the same colour is tried)
};
std::vector<Verify> g_verify;

// Cars waiting for their preset to finish before the saved look goes on.
struct PendingLook
{
  Vehicle v;
  std::vector<std::pair<uint32_t, uint32_t>> parts; // the saved look (none: the preset only)
  std::vector<uint32_t> extra;                      // its other parts
  std::vector<uint32_t> last;                       // the parts in those slots at the last look
  double stableSince, giveUpAt, next;
  uint64_t model = 0;
  std::vector<uint32_t> presets; // the model's police presets, to find one with a light bar
  size_t first = 0, tried = 0;   // the one tried first, and how many so far
  double appliedAt = 0;
};
std::vector<PendingLook> g_pending;

// Cars dressed with one preset of LPDFR's own (a game recipe's whole part list): looked at a moment later, and
// dressed the older way (the model's preset, then slot by slot) if the game didn't take it.
struct WholeBuild
{
  Vehicle v;
  Model model;
  Look look;
  std::string dept, uniform;
  double at;
  // The preset's number: its place in the game's pool is given back once the car has been looked at, not sooner
  // (the game may come back to a preset while a car's parts stream in, and a freed place is the next car's).
  uint32_t preset = 0;
  int looks = 0;
  int rounds = 0; // rounds of making the car exactly the list
  std::vector<uint32_t> tried; // what the last round put on: the same parts left out again, and it was the last
};
std::vector<WholeBuild> g_whole;

// Cars dressed part by part from a whole part list, on the model's own spec: what a preset does (every part that isn't
// on the list off, every part that is on), without the car ever wearing one. A car that wears a preset loses all its
// speed about twice a second, whoever drives it: measured on a ZexM server (Dec 26), where the same car dressed part by
// part lost none, and in LPDFR's own log it's the police cars that do (all made with a preset) and never the ambulance
// (made without). Paint included: on its own spec nothing closes the slots the car's paint type parts opened. In the
// game's data the slots a plain car and a police one start with closed are the same for every part on the lists.
struct PartsBuild
{
  Vehicle v;
  Model model;
  Look look;
  std::string dept, uniform;
  double at = 0, since = 0; // looked at again; its turn began (0: not yet)
  double putAt = 0;         // the first round
  int rounds = 0, same = 0; // rounds done; rounds in a row that changed nothing
  size_t first = 0;         // how many were missing before the first
  std::vector<uint32_t> missing;
};
std::vector<PartsBuild> g_byParts;
bool dressPreset(const Vehicle& car, const Model& m, const Look& look, const std::string& dept, const std::string& uniform);
void dressPlain(const Vehicle& car, const Model& m, const Look& look);
void dressOld(const Vehicle& car, const Model& m, const Look* pick, const std::string& presetKey,
              const std::string& uniform);
void dressPlain(const Vehicle& car, const Model& m, const Look& look);

// Cars whose parts went on with the game's add: checked again a little later (the add takes effect a few frames on),
// and what's still missing added again.
// The slots that only decorate a car (Kerosene's slot names, from the game's modtypes): stickers, decals, window
// stickers, sun strips, a second livery layer. A spawned car comes with whatever the game rolled in them (bumper
// stickers, dealer stickers, graffiti); an agency's car has only what its own build lists.
const uint32_t kDecorSlots[] = {
    0x46268FEE, // Livery Layer 2
    0xCA4AD6F8, 0x22C10B34, 0xD1588A4A, // Stickers, Sticker, Sticker Pack
    0xFA976E8F, // Partner Tags
    0x87367F06, 0x6C5A65DF, 0x0E13A5CB, // Dealer Window Banner, Dealer Price Sticker, Dealer Window Sticker
    0xA8729566, 0x655AFDAE, 0x573F2FF0, // Headlight, Truck Back, Warning Stickers
    0xB341236F, 0xAE6293FD, 0x574AC2CD, // Side Window, Windscreen, Rear Window Stickers
    0x6AE72F96, // Sun Strip
    0x9128A436, 0x12E67559, 0x9D8534A4, 0x90F3C780, 0x24976C6B, // Rear Window Decals
    0x32E44EFB, 0x2B768E01, 0x97B2584C, // Aero Cover, Badge, Spoiler Stickers
    0x9A861297, 0xDDB76582, 0x6EFC5677, // Rim Cap, Caliper, Steering Wheel Stickers
};

// More places that only hold what somebody put on their own car, never a piece of the car itself (seen on the police cars
// of the ZexM script, Dec 26): a car dressed part by part has nothing there but what its list says.
const uint32_t kOwnerSlots[] = {
    0x607F6345, 0x439FDDAC, 0x6A3DB192, 0xA49E0F7D, // Rim Livery, Rim Lights, Curb Feelers, Plaques
    0x5D86BFB4, 0x3BE4D2CC, 0x3BA81545,             // L Plate, Rental, Flag
    0x2F888063, 0xC120C701, 0xD71712C2,             // Taxi Number, Taxi Ads
    0x232D2B5F, 0xAC89920D, 0xFC3062EC, 0xD450D996, // things outside, inside and in the doors; cargo
};

bool ownersThing(uint32_t slot)
{
  return slot && (std::find(std::begin(kDecorSlots), std::end(kDecorSlots), slot) != std::end(kDecorSlots) ||
                  std::find(std::begin(kOwnerSlots), std::end(kOwnerSlots), slot) != std::end(kOwnerSlots));
}

// Takes off every decoration the build doesn't list (what the game rolled when the car was made).
void clearDecorations(const Vehicle& v, const std::vector<uint32_t>& wanted)
{
  if (!game::exists(v) || !game::has(kRemoveModItem))
    return;
  int removed = 0;
  for (uint32_t item : vparts::list(v))
  {
    if (std::find(wanted.begin(), wanted.end(), item) != wanted.end())
      continue;
    const uint32_t slot = slotOf(item);
    if (slot && std::find(std::begin(kDecorSlots), std::end(kDecorSlots), slot) != std::end(kDecorSlots))
    {
      vh::invoke<void>(kRemoveModItem, v, uint64_t(item));
      ++removed;
    }
  }
  if (removed)
    core::log("fleet: %d sticker(s) or decal(s) the build doesn't have taken off", removed);
}

struct Recheck
{
  Vehicle v;
  std::vector<uint32_t> wanted;
  double at;
  int left;
  std::vector<uint32_t> tried; // parts given the game's add so far (twice each at most)
  int idle = 0;                // passes in a row that added nothing
  double since = 0;            // its turn began (0: not yet)
};
std::vector<Recheck> g_recheck;

// A saved look going on a couple of parts a frame.
struct FitJob
{
  Vehicle v;
  std::vector<std::pair<uint32_t, uint32_t>> slots; // the look's slots, in order
  std::vector<uint32_t> extra;                      // the real car's other parts (the fit native first)
  std::vector<uint32_t> wanted;                     // everything, for the game's add afterwards
  size_t at = 0, extraAt = 0;
  Verify verify;
};
std::vector<FitJob> g_jobs;

// Per model: the police preset known to bring a light bar, and models whose saved look takes it off again.
std::vector<std::pair<uint64_t, uint32_t>> g_barPreset;
std::vector<uint64_t> g_skipSaved;

uint32_t barPresetOf(uint64_t model)
{
  for (const auto& b : g_barPreset)
    if (b.first == model)
      return b.second;
  core::Ini ini;
  ini.load(core::iniPath());
  const std::string v = ini.get(core::fmt("lightbar_preset_%016llx", (unsigned long long)model));
  const uint32_t p = v.empty() ? 0 : uint32_t(std::strtoul(v.c_str(), nullptr, 16));
  g_barPreset.push_back({model, p});
  return p;
}

void rememberBarPreset(uint64_t model, uint32_t preset)
{
  for (auto& b : g_barPreset)
    if (b.first == model)
    {
      if (b.second == preset)
        return;
      b.second = preset;
    }
  core::Ini ini;
  ini.load(core::iniPath());
  ini.set(core::fmt("lightbar_preset_%016llx", (unsigned long long)model), core::fmt("%08X", preset));
  ini.save(core::iniPath());
}

int partsOff(const Vehicle& v, const std::vector<std::pair<uint32_t, uint32_t>>& parts, std::string* which)
{
  int off = 0;
  for (const auto& pr : parts)
  {
    const uint32_t slot = pr.first, want = pr.second;
    const uint32_t have = partIn(v, slot);
    if (have != want)
    {
      ++off;
      if (which && which->size() < 300)
        *which += core::fmt("%s%08X=%08X(want %08X)", which->empty() ? "" : ",", slot, have, want);
    }
  }
  return off;
}

// What's in a slot when the slot reader says nothing (it reads 0 for the paint slots): the car's own part list,
// each part's slot asked of the game (_GET_VEHICLE_MOD_ITEM_SLOT). 0: nothing found.
uint32_t occupantOf(const Vehicle& v, uint32_t slot, uint32_t except)
{
  // Only the paint slots read empty while holding something: any other slot that reads empty is empty (asking the
  // slot of every part on the car for each one was a lot of work for nothing).
  if (!isPaintSlot(slot))
    return 0;
  if (!game::has(kItemSlot))
    return 0;
  for (uint32_t item : vparts::list(v))
    if (item != except && slotOf(item) == slot)
      return item;
  return 0;
}

void fitOnce(const Vehicle& v, const std::vector<std::pair<uint32_t, uint32_t>>& parts)
{
  if (!game::has(kAddModItem) || !game::exists(v))
    return;
  // Only the slots the look lists: every other slot keeps what it has (the preset's parts, and the light bar,
  // sirens and other parts the game's own add put on; emptying them took the police parts off again).
  for (const auto& pr : parts)
  {
    const uint32_t slot = pr.first, want = pr.second;
    uint32_t have = partIn(v, slot);
    if (have == want)
      continue;
    // The slot reads empty but won't take the part: something's in it the reader doesn't show (the preset's paint):
    // found in the car's part list and taken off first, as the mod shop does.
    if (!have && want)
      have = occupantOf(v, slot, want);
    if (have && game::has(kRemoveModItem))
      vh::invoke<void>(kRemoveModItem, v, uint64_t(have));
    // The mod shop's way (Kerosene's Mod Shop fits every slot so): what's there off, the new one on. This is the
    // retry for what the first pass's add didn't land (the game's add says it's done either way).
    if (want)
      fitItem(v, want);
  }
}

double g_nextLearn = 0;
Vehicle g_preview;
std::vector<Vehicle> g_oldPreviews; // given up in your view: taken away once out of it

// ---- Every agency's cars, as the game builds them (agencies.inc) ----
struct AgencyCar
{
  const char* dept;   // LPDFR's department key ("Vice_City_PD")
  uint64_t model;
  const char* name;
  uint32_t livery;    // its livery part (slot 805D8F10)
  uint32_t lights;    // its light set part (slot 2964C66A); 0: the configuration's own
  bool exact;         // the game's own configuration for this agency (else one of the model's, livery swapped)
  bool roofBarAdded;  // a slicktop configuration given the roof light bar
  int config;
  const uint32_t* parts;
  int count;
};
#include "agencies.inc"
#include "agency_recipes.inc"
#include "undercover_cars.inc"
static_assert(std::size(kUndercoverCars) == careerrules::kUndercover, "one unlock for each undercover car, in this order");
constexpr uint32_t kLightSetSlot = 0x2964C66Au;

bool isVan(uint64_t model)
{
  return model == 0x0BB9FDEFC4BDE3DBull || model == 0xFDA9BEA1D416F987ull; // Police Riot, Police Blast
}

// The model's paint part closest to a colour (the game's own colour of each paint part, _GET_PURCHASABLE_PAINT_RGB,
// VISE's research): 0 when the game can't say.
constexpr uint64_t kPaintRgb = 0xCC9674C536710C5Cull;
constexpr uint32_t kPrimaryPaintSlot = 0xFDB508CBu, kSecondaryPaintSlot = 0x96853611u;
// The game's colour of a paint part; FALSE when it isn't one (or the game can't say).
bool paintRgb(uint32_t item, int* rgb)
{
  if (!game::has(kPaintRgb))
    return false;
  alignas(16) int pr[4] = {-1, 0, 0, 0}, pg[4] = {-1, 0, 0, 0}, pb[4] = {-1, 0, 0, 0};
  vh::invoke<void>(kPaintRgb, uint64_t(item), reinterpret_cast<Any>(pr), reinterpret_cast<Any>(pg), reinterpret_cast<Any>(pb));
  if (pr[0] < 0 || pr[0] > 255 || pg[0] < 0 || pg[0] > 255 || pb[0] < 0 || pb[0] > 255)
    return false;
  rgb[0] = pr[0], rgb[1] = pg[0], rgb[2] = pb[0];
  return true;
}

// Another paint of the model as close as can be to this one's colour, none of `skip` (a car that wouldn't take a
// paint gets the next one of the same colour: paints belong to kits, and a build on the model's own kit refuses
// some). 0: none within about 30 a channel.
uint32_t samePaint(uint64_t model, uint32_t item, const std::vector<uint32_t>& skip, uint32_t slot = 0)
{
  int want[3];
  if (!paintRgb(item, want))
    return 0;
  uint32_t best = 0;
  long bestD = 3L * 30 * 30 + 1;
  for (const PaintItem& p : kPaintCandidates)
  {
    int c[3];
    if (p.model != model || p.item == item || std::find(skip.begin(), skip.end(), p.item) != skip.end() ||
        !paintRgb(p.item, c))
      continue;
    if (slot && slotOf(p.item) && slotOf(p.item) != slot)
      continue; // a paint of another slot (trim, the fourth layer) would leave the body as it was
    const long d = long(c[0] - want[0]) * (c[0] - want[0]) + long(c[1] - want[1]) * (c[1] - want[1]) +
                   long(c[2] - want[2]) * (c[2] - want[2]);
    if (d < bestD)
      bestD = d, best = p.item;
  }
  return best;
}

// slot: only paints that go in that slot (the game says each part's slot): a black "Paint 1" every police Buffalo
// carries goes in another slot than the body's, and picked for the body it left the factory silver.
uint32_t paintNear(uint64_t model, int r, int g, int b, int* got = nullptr, uint32_t slot = 0)
{
  if (!game::has(kPaintRgb))
    return 0;
  uint32_t best = 0;
  long bestD = 1L << 30;
  // First the paints of the model's police versions (known to fit the build), then every paint the model can wear
  // (all its kits), then, if nothing is within about 40 a channel, every police model's paints (put on with the
  // game's own add, which takes another model's part).
  for (int pass = 0; pass < 3 && (pass == 0 || bestD > 3L * 40 * 40); ++pass)
  for (const PaintItem& p : pass == 0 ? std::vector<PaintItem>(std::begin(kPaints), std::end(kPaints))
                                      : std::vector<PaintItem>(std::begin(kPaintCandidates), std::end(kPaintCandidates)))
  {
    if (pass < 2 && p.model != model)
      continue;
    if (slot && slotOf(p.item) && slotOf(p.item) != slot)
      continue;
    alignas(16) int pr[4] = {-1, 0, 0, 0}, pg[4] = {-1, 0, 0, 0}, pb[4] = {-1, 0, 0, 0};
    vh::invoke<void>(kPaintRgb, uint64_t(p.item), reinterpret_cast<Any>(pr), reinterpret_cast<Any>(pg),
                     reinterpret_cast<Any>(pb));
    if (pr[0] < 0 || pr[0] > 255 || pg[0] < 0 || pg[0] > 255 || pb[0] < 0 || pb[0] > 255)
      continue;
    const long d = long(pr[0] - r) * (pr[0] - r) + long(pg[0] - g) * (pg[0] - g) + long(pb[0] - b) * (pb[0] - b);
    if (d < bestD)
    {
      bestD = d, best = p.item;
      if (got)
        got[0] = pr[0], got[1] = pg[0], got[2] = pb[0];
    }
  }
  return best;
}

// Paint an agency's cars are known to wear that the game data doesn't give with the livery: the Leonida Highway
// Patrol's cars are black (the tan of their black-and-tan look is in the livery itself).
struct AgencyPaint
{
  const char* dept;
  uint64_t model; // 0: every car of the agency
  int primary[3], secondary[3];
};
const AgencyPaint kAgencyPaints[] = {
    {"Highway_Patrol", 0, {12, 12, 12}, {12, 12, 12}},
    // Watson Bay's Bison 900 is no build of the game's own (it has none for Watson Bay but the Blast) and lists no
    // paint, so it came out in whatever colour the game rolled: white, every time.
    {"Watson_Bay_PD", 0x9F29DF31FB88898Full, {235, 235, 235}, {235, 235, 235}},
};

// The agency's builds of this model, as looks LPDFR's builder takes (the livery and light set by slot, then every
// other part of the configuration with the game's own add). Made once and kept.
std::vector<const Look*> agencyLooks(const std::string& dept, uint64_t model)
{
  static std::vector<std::pair<const AgencyCar*, Look>> s_looks;
  if (s_looks.empty())
    for (const AgencyCar& a : kAgencyCars)
    {
      Look l;
      l.code = a.dept;
      l.model = a.model;
      // A department the game has no preset of its own for on this model: the game's own recipe for it
      // (agency_recipes.inc, from the game's vehicle data): every slot its department record and the records that
      // chains fill (livery, light set, bull bar, roof bar, police kit, sign colour) and its factory paint's paint
      // parts, all put on the model's police preset slot by slot.
      const AgencyRecipe* r = nullptr;
      for (const AgencyRecipe& x : kAgencyRecipes)
        if (std::string(x.dept) == a.dept && game::modelKey(x.model) == a.model)
          r = &x;
      // The whole car as the game's records make it, for the game to put on as one preset (spawnVehicle).
      if (r && r->whole > 0)
      {
        l.spec = r->spec;
        l.whole.assign(r->parts, r->parts + r->whole);
      }
      if (!a.exact)
      {
        if (r)
        {
          for (int i = 0; i < r->count; ++i)
            l.parts.push_back({r->pairs[2 * i], r->pairs[2 * i + 1]});
          l.preset = r->preset;
          // A model with no police preset in the game (the Bison 900): built as the full part list it has, the
          // recipe's slots on top of it.
          if (!r->preset)
            for (int i = 0; i < a.count; ++i)
              if (std::none_of(l.parts.begin(), l.parts.end(), [&](const auto& sp) { return sp.second == a.parts[i]; }))
                l.extra.push_back(a.parts[i]);
          s_looks.push_back({&a, l});
          continue;
        }
      }
      l.parts.push_back({kLiverySlot, a.livery});
      if (a.lights)
        l.parts.push_back({kLightSetSlot, a.lights});
      for (int i = 0; i < a.count; ++i)
        if (a.parts[i] != a.livery && a.parts[i] != a.lights)
          l.extra.push_back(a.parts[i]);
      // Its own paint, where known: the model's closest paint parts by slot, and the template's paint left out.
      for (const AgencyPaint& ap : kAgencyPaints)
        if (std::string(ap.dept) == a.dept && (!ap.model || ap.model == a.model))
        {
          int c1[3] = {0, 0, 0}, c2[3] = {0, 0, 0};
          const uint32_t p1 = paintNear(a.model, ap.primary[0], ap.primary[1], ap.primary[2], c1, kPrimaryPaintSlot);
          const uint32_t p2 = paintNear(a.model, ap.secondary[0], ap.secondary[1], ap.secondary[2], c2, kSecondaryPaintSlot);
          if (p1 || p2)
          {
            l.extra.erase(std::remove_if(l.extra.begin(), l.extra.end(),
                                         [&](uint32_t x) {
                                           const uint32_t xs = slotOf(x);
                                           if (xs && xs != kPrimaryPaintSlot && xs != kSecondaryPaintSlot)
                                             return false; // trim and other layers stay as the agency has them
                                           auto isPaint = [&](const PaintItem& pi) { return pi.model == a.model && pi.item == x; };
                                           return std::any_of(std::begin(kPaints), std::end(kPaints), isPaint) ||
                                                  std::any_of(std::begin(kPaintCandidates), std::end(kPaintCandidates), isPaint);
                                         }),
                          l.extra.end());
            if (p1)
              l.parts.push_back({kPrimaryPaintSlot, p1});
            if (p2)
              l.parts.push_back({kSecondaryPaintSlot, p2});
          }
          core::log("fleet: %s %s paint %08X (%d,%d,%d, slot %08X) and %08X (%d,%d,%d, slot %08X)", a.dept, a.name, p1,
                    c1[0], c1[1], c1[2], slotOf(p1), p2, c2[0], c2[1], c2[2], slotOf(p2));
        }
      s_looks.push_back({&a, l});
    }
  std::vector<const Look*> out;
  for (const auto& e : s_looks)
    if (dept == e.first->dept && model == e.first->model)
      out.push_back(&e.second);
  return out;
}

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
const Model kBlast = {0xFDA9BEA1D416F987ull, {0x825481B7u}, "Police Blast"};

std::vector<Model> choices()
{
  std::vector<Model> m = cruisers(false);
  for (const Model& x : {kMontagne, kLowline, kBison, kLandstalker, kGauntlet, kBlast})
    m.push_back(x);
  m.push_back(riotVan());
  m.push_back(towTruck());
  return m;
}

// The models each agency drives, from the LCPDFR "VI BOLO" community database of in-game screenshots
// (lcpdfr.com/vi-bolo/vehicles). The livery is learned from their cars on the street.
std::vector<Model> agencyModelsOld(const std::string& key);

// The models an agency drives: from the game's own police configurations (agencies.inc), the exact ones first,
// vans (Riot, Blast) last and only if it has nothing else; else the LCPDFR "VI BOLO" rows below.
std::vector<Model> agencyModels(const std::string& key)
{
  std::vector<Model> out, vans;
  const std::vector<Model> all = choices();
  for (int pass = 0; pass < 2; ++pass)
    for (const AgencyCar& a : kAgencyCars)
    {
      if (key != a.dept || a.exact != (pass == 0))
        continue;
      std::vector<Model>& to = isVan(a.model) ? vans : out;
      if (std::any_of(to.begin(), to.end(), [&](const Model& m) { return m.key == a.model; }))
        continue;
      for (const Model& m : all)
        if (m.key == a.model)
          to.push_back(m);
      if (std::none_of(all.begin(), all.end(), [&](const Model& m) { return m.key == a.model; }))
        to.push_back(Model{a.model, {}, a.name});
    }
  if (out.empty())
    out = vans;
  if (out.empty())
    out = agencyModelsOld(key);
  return out;
}

std::vector<Model> agencyModelsOld(const std::string& key)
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
  g_saved.clear();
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
    else if (kv.first.rfind("livpart_", 0) == 0 || kv.first.rfind("livery_", 0) == 0)
      noteLivery(uint32_t(std::strtoul(kv.first.c_str() + kv.first.size() - 8, nullptr, 16)), true);
    else if (kv.first.rfind("saved_cars_", 0) == 0)
    {
      // Once: the Highway Patrol's saved cars are dropped (a real LHP car copied without its paint, and old livery
      // lab rolls, made every LHP car come out in factory pearl blue). Its own builds are used instead.
      if (kv.first == "saved_cars_Highway_Patrol" && ini.geti("lhp_saved_dropped", 0) == 0)
      {
        g_savedCleared.push_back("Highway_Patrol");
        core::log("fleet: the Highway Patrol's saved cars dropped (once): its own builds are used");
        continue;
      }
      size_t from = 0;
      while (from < kv.second.size())
      {
        size_t to = kv.second.find(';', from);
        if (to == std::string::npos)
          to = kv.second.size();
        const Look l = parseLook(kv.first.substr(11), kv.second.substr(from, to - from));
        if (l.model && !l.parts.empty())
          g_saved.push_back(l);
        from = to + 1;
      }
    }
    else if (kv.first == "police_liveries")
      for (size_t i = 0; i + 8 <= kv.second.size(); i += 9)
        noteLivery(uint32_t(std::strtoul(kv.second.substr(i, 8).c_str(), nullptr, 16)), true);
    else if (kv.first.rfind("dept_look_", 0) == 0)
    {
      // model:slot=item,slot=item...
      Look l;
      l.code = kv.first.substr(10, kv.first.find('@') == std::string::npos ? std::string::npos : kv.first.find('@') - 10);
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
      if (l.model && !lookFor(l.code, l.model))
        g_looks.push_back(l);
    }
  }
}

void save(core::Ini& ini)
{
  ini.seti("lhp_saved_dropped", 1);
  {
    std::vector<std::string> codes;
    for (const Look& l : g_saved)
      if (std::find(codes.begin(), codes.end(), l.code) == codes.end())
        codes.push_back(l.code);
    for (const std::string& c : g_savedCleared)
      if (std::find(codes.begin(), codes.end(), c) == codes.end())
        ini.set("saved_cars_" + c, "");
    for (const std::string& c : codes)
    {
      std::string all;
      for (const Look& l : g_saved)
        if (l.code == c)
          all += (all.empty() ? "" : ";") + lookText(l);
      ini.set("saved_cars_" + c, all);
    }
  }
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
  if (g_liveriesChanged)
  {
    std::string all;
    for (uint32_t part : g_liveries)
      all += core::fmt("%s%08X", all.empty() ? "" : ",", part);
    ini.set("police_liveries", all);
  }
  // One line a model ("dept_look_<code>@<model>"): with one a department, only the last model's look was kept and the
  // others were learned again every session. The old lines are emptied (their looks are written the new way below).
  for (const std::string& code : g_forgotten)
    for (auto& kv : ini.kv)
      if (kv.first == "dept_look_" + code || kv.first.rfind("dept_look_" + code + "@", 0) == 0)
        kv.second.clear();
  g_forgotten.clear();
  for (auto& kv : ini.kv)
    if (kv.first.rfind("dept_look_", 0) == 0 && kv.first.find('@') == std::string::npos)
      kv.second.clear();
  for (const Look& l : g_looks)
  {
    std::string v = core::fmt("%016llX:", (unsigned long long)l.model);
    for (size_t i = 0; i < l.parts.size(); ++i)
      v += core::fmt("%s%08X=%08X", i ? "," : "", l.parts[i].first, l.parts[i].second);
    ini.set("dept_look_" + l.code + core::fmt("@%016llX", (unsigned long long)l.model), v);
  }
}

namespace
{
// The agency of a police officer by their uniform (ped model s_m_x_<code>_policeambient_00 / s_f_x_...).
std::string uniformCode(uint64_t pedModel)
{
  static std::vector<std::pair<uint64_t, std::string>> table;
  if (table.empty())
    for (const std::string& m : duty::policeModels())
      table.push_back({game::modelKey(m.c_str()), m.substr(6, 2)}); // s_m_x_<code>_...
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
        // Only when it's new or has more parts than the one kept (a car with few parts in those slots would
        // otherwise be "learned" again every few seconds, with a notice each time).
        const Look* had = lookFor(code, m);
        if (!l.parts.empty() && (!had || l.parts.size() > had->parts.size()))
        {
          g_looks.erase(std::remove_if(g_looks.begin(), g_looks.end(),
                                       [&](const Look& o) { return o.code == code && o.model == m; }),
                        g_looks.end());
          g_looks.push_back(l);
          core::log("fleet: the %s %s look: %d part(s), livery %08X", code.c_str(), k.name, int(l.parts.size()),
                    partIn(v, kLiverySlot));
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
  // Cars you saved for this department in the livery lab come first (in a random order, so units use
  // all of them); a model you picked yourself goes first only if it's one of them, or none are saved.
  std::vector<Model> saved;
  for (const Look& l : g_saved)
    if (l.code == code)
      for (const Model& m : all)
        if (m.key == l.model && std::none_of(saved.begin(), saved.end(), [&](const Model& x) { return x.key == m.key; }))
          saved.push_back(withLivery(m));
  if (!saved.empty())
    std::rotate(saved.begin(), saved.begin() + long(size_t(std::rand()) % saved.size()), saved.end());
  if (c.model > 0 && size_t(c.model - 1) < all.size())
  {
    const Model& chosen = all[size_t(c.model - 1)];
    if (saved.empty() || std::any_of(saved.begin(), saved.end(), [&](const Model& x) { return x.key == chosen.key; }))
      out.push_back(withLivery(chosen));
  }
  for (const Model& m : saved)
    out.push_back(m);
  // What the agency drives (the game's own builds of its cars), then a car whose look was learned from officers
  // in their uniform, then any cruiser. (An agency whose builds are known never gets a learned car first: the
  // Highway Patrol once got a Vice City Lowline that way.)
  for (const Model& m : agencyModels(code))
    out.push_back(withLivery(m));
  if (!agencyKnown(code))
    for (const Look& l : g_looks)
      if (l.code == "uniform_" + uniform)
        for (const Model& m : all)
          if (m.key == l.model)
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

namespace
{
Look snapshot(const Vehicle& v, const std::string& code)
{
  Look l;
  l.code = code;
  l.model = game::model(v);
  for (uint32_t slot : kAllSlots)
    if (const uint32_t item = partIn(v, slot))
      l.parts.push_back({slot, item});
  std::vector<uint32_t> all = itemsOn(v);
  for (uint32_t item : vparts::list(v))
    if (std::find(all.begin(), all.end(), item) == all.end())
      all.push_back(item);
  for (uint32_t item : all)
    if (std::none_of(l.parts.begin(), l.parts.end(), [&](const auto& p) { return p.second == item; }))
      l.extra.push_back(item);
  paintsToSlots(l); // its paint is in the part list, not the slot reader
  vparts::learnFrom(v);
  return l;
}

const char* modelName(uint64_t key)
{
  for (const Model& m : choices())
    if (m.key == key)
      return m.name;
  return "car";
}

// A car you're in or used last is never taken away.
bool yours(const Vehicle& v)
{
  return game::myVehicle() == v || contacts::lastVehicle() == v;
}

// Room for the next preview, which is made in the same place: the one shown before goes at once, in view or not (you
// asked for another in its stead).
void makeRoom()
{
  g_oldPreviews.push_back(g_preview);
  g_preview = Vehicle{};
  for (Vehicle& v : g_oldPreviews)
    if (game::exists(v))
    {
      if (yours(v))
        game::release(v);
      else
        game::removeVehicle(v);
    }
  g_oldPreviews.clear();
}

// Every tick: a preview you walked away from, or left when you went off duty, is given up; one given up in your view
// is taken away once you can't see it.
void previewTick()
{
  static bool s_wasOn = false;
  const bool on = duty::on();
  if (g_preview.valid() && ((s_wasOn && !on) || !game::exists(g_preview) || game::distTo(g_preview) > 80.f))
    clearPreview();
  s_wasOn = on;
  for (size_t i = 0; i < g_oldPreviews.size();)
  {
    Vehicle& v = g_oldPreviews[i];
    const bool there = game::exists(v);
    if (there && !yours(v) && game::inSight(v))
    {
      ++i;
      continue;
    }
    if (there && !yours(v))
      game::removeVehicle(v);
    g_oldPreviews.erase(g_oldPreviews.begin() + long(i));
  }
}

void showAhead(uint64_t model, const std::string& rollKey)
{
  makeRoom();
  Model m{};
  for (const Model& c : choices())
    if (c.key == model)
      m = c;
  if (!m.key)
    return;
  const Vector3 at = game::offset(game::me(), 0.f, 7.f, 0.f);
  g_preview = spawnVehicle({m}, at, game::heading(game::me()) + 90.f, rollKey);
  if (game::exists(g_preview))
  {
    game::keep(g_preview);
    lightsOnly(g_preview);
  }
}
}

const Look* savedAt(const std::string& dept, int i);

std::vector<int> paintNumbers()
{
  std::vector<int> out;
  if (!game::exists(g_preview))
    return out;
  const uint64_t m = game::model(g_preview);
  for (const PaintItem& p : kPaints)
    if (p.model == m && std::find(out.begin(), out.end(), int(p.number)) == out.end())
      out.push_back(p.number);
  std::sort(out.begin(), out.end());
  return out;
}

void labPaint(int number)
{
  if (!game::exists(g_preview) || !game::has(kAddModItem))
    return;
  const uint64_t m = game::model(g_preview);
  constexpr uint32_t kPrimary = 0xFDB508CBu, kSecondary = 0x96853611u;
  for (uint32_t slot : {kPrimary, kSecondary})
    if (const uint32_t have = partIn(g_preview, slot))
      if (game::has(kRemoveModItem))
        vh::invoke<void>(kRemoveModItem, g_preview, have);
  for (int i = 0; i < 2; ++i)
    WAIT(0);
  for (const PaintItem& p : kPaints)
    if (p.model == m && p.number == number)
      fitItem(g_preview, p.item);
  for (int i = 0; i < 3; ++i)
    WAIT(0);
  core::log("livery lab: paint %d -> primary %08X, secondary %08X", number, partIn(g_preview, kPrimary),
            partIn(g_preview, kSecondary));
}

bool labUpdateSaved(const std::string& dept, int i)
{
  const Look* l = savedAt(dept, i);
  if (!l || !game::exists(g_preview))
  {
    core::notify("Show the saved car first.");
    return false;
  }
  Look& target = g_saved[size_t(l - g_saved.data())];
  if (game::model(g_preview) != target.model)
  {
    core::notify("The car in front of you is a different model.");
    return false;
  }
  target = snapshot(g_preview, dept);
  core::log("livery lab: updated saved car %d for %s: %s", i + 1, dept.c_str(), lookText(target).c_str());
  return true;
}

void labRandom(int model)
{
  const std::vector<Model> all = choices();
  if (model < 0 || size_t(model) >= all.size())
    return;
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your vehicle to see the cars.");
  // A random preset (and whatever the game rolls with it).
  showAhead(all[size_t(model)].key, core::fmt("lab%u", unsigned(std::rand())));
}

bool labSave(const std::string& dept)
{
  if (!game::exists(g_preview))
  {
    core::notify("Show a car first.");
    return false;
  }
  g_saved.push_back(snapshot(g_preview, dept));
  core::log("livery lab: saved for %s: %s", dept.c_str(), lookText(g_saved.back()).c_str());
  return true;
}

bool labCopyNearest(const std::string& dept)
{
  Vehicle best;
  float bestD = 30.f;
  for (const Vehicle& v : game::nearbyVehicles(30.f, 32))
  {
    if (v == g_preview || (game::inVehicle(game::me()) && game::vehicleOf(game::me()) == v))
      continue;
    bool police = false;
    for (const Model& m : choices())
      police = police || m.key == game::model(v);
    const float d = game::distTo(v);
    if (police && d < bestD)
      best = v, bestD = d;
  }
  if (!game::exists(best))
  {
    core::notify("No police car within 30 m.");
    return false;
  }
  g_saved.push_back(snapshot(best, dept));
  core::log("livery lab: copied a %s for %s: %s", modelName(g_saved.back().model), dept.c_str(),
            lookText(g_saved.back()).c_str());
  return true;
}

// While you're on duty, what backup is built from stays loaded: the department's car model, the crew's models and
// the assets of every part of the saved police car (light bar, sirens, livery...). Built from nothing at the moment
// you call, the game streamed all of it in at once and hitched.
void prewarm(double now)
{
  static double s_nextModels = 0, s_nextParts = 0;
  static std::vector<uint32_t> s_queue;
  static std::vector<uint64_t> s_held;
  constexpr uint64_t kPreloadItem = 0x813BB26FB97959B2ull; // _PRELOAD_MOD_ITEM_ASSET(item)
  if (!duty::on())
  {
    for (uint64_t k : s_held)
      game::releaseModel(k);
    s_held.clear();
    s_queue.clear();
    s_nextModels = s_nextParts = 0;
    return;
  }
  const std::string key = duty::departmentKey(), code = duty::departmentCode();
  static std::string s_key;
  if (key != s_key)
  {
    s_key = key;
    s_queue.clear(); // another department: its cars and crews, not the last one's
    s_nextModels = s_nextParts = 0;
  }
  if (now >= s_nextModels)
  {
    s_nextModels = now + 5.0;
    std::vector<uint64_t> want;
    const std::vector<Model> cars = forDepartment(key, code, duty::department().find("Sheriff") != std::string::npos);
    if (!cars.empty())
      want.push_back(cars.front().key);
    for (const Look& l : g_saved)
      if (l.code == key && std::find(want.begin(), want.end(), l.model) == want.end())
        want.push_back(l.model);
    for (bool female : {false, true})
      for (const std::string& n : duty::streetOfficers(code, female))
      {
        const uint64_t k = game::modelKey(n.c_str());
        if (k && std::find(want.begin(), want.end(), k) == want.end())
          want.push_back(k);
      }
    // What isn't wanted any more (the last department's) isn't held in memory for the rest of the shift.
    for (size_t i = 0; i < s_held.size();)
      if (std::find(want.begin(), want.end(), s_held[i]) == want.end())
      {
        game::releaseModel(s_held[i]);
        s_held.erase(s_held.begin() + long(i));
      }
      else
        ++i;
    for (uint64_t k : want)
    {
      game::requestModel(k);
      if (std::find(s_held.begin(), s_held.end(), k) == s_held.end())
        s_held.push_back(k);
    }
  }
  // The parts' assets: queued once a minute, four a frame.
  if (now >= s_nextParts && s_queue.empty() && game::has(kPreloadItem))
  {
    s_nextParts = now + 60.0;
    for (const Look& l : g_saved)
      if (l.code == key)
      {
        for (const auto& sp : l.parts)
          if (sp.second)
            s_queue.push_back(sp.second);
        for (uint32_t x : l.extra)
          s_queue.push_back(x);
      }
    for (uint32_t x : {0x4FD248B1u, 0xE98F6CA0u, 0xECEABCD5u, 0x8B99F1D5u})
      s_queue.push_back(x);
  }
  for (int n = 0; n < 4 && !s_queue.empty(); ++n)
  {
    vh::invoke<void>(kPreloadItem, uint64_t(s_queue.back()));
    s_queue.pop_back();
  }
}

namespace
{
struct HiddenBuild
{
  Vehicle v;
  double since, until;
  double nextLook = 0;   // whether someone is where it stands
  double inTheWay = -1;  // since when someone is
  std::vector<Ped> crew; // people seated in it while hidden (hidden with it, or they'd sit in thin air)
};
std::vector<HiddenBuild> g_hidden;

void showCrew(const HiddenBuild& h)
{
  for (const Ped& p : h.crew)
    if (game::exists(p))
      ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
}

void reveal(HiddenBuild& h)
{
  ENTITY::SET_ENTITY_VISIBLE(h.v, TRUE);
  ENTITY::SET_ENTITY_COLLISION(h.v, TRUE, TRUE, FALSE);
  ENTITY::FREEZE_ENTITY_POSITION(h.v, FALSE);
  showCrew(h);
}

// Whoever is in the car's seats now (driver and three passengers) is hidden with it.
void hideCrew(HiddenBuild& h)
{
  for (int seat = -1; seat <= 2; ++seat)
  {
    const Ped p = VEHICLE::GET_PED_IN_VEHICLE_SEAT(h.v, seat);
    if (!game::exists(p) || std::find(h.crew.begin(), h.crew.end(), p) != h.crew.end())
      continue;
    ENTITY::SET_ENTITY_VISIBLE(p, FALSE);
    h.crew.push_back(p);
  }
}

// Somebody or another car is where it stands: they walked or drove into it while there was nothing to bump into. It waits
// for them, up to four seconds: solid at once, it would knock them down, or be flung.
bool standsInIt(HiddenBuild& h, double now)
{
  if (h.inTheWay >= 0 && now - h.inTheWay > 4.0)
    return false;
  if (now < h.nextLook)
    return h.inTheWay >= 0;
  h.nextLook = now + 0.15;
  parking::Size z = parking::sizeOf(game::model(h.v));
  z.half = std::max(0.5f, z.half - 0.35f), z.wide = std::max(0.3f, z.wide - 0.35f); // (touching, not only close by)
  Vector3 at = game::pos(h.v);
  const parking::Room r = parking::room({at, game::heading(h.v), 0.f}, z, parking::look({h.v}), false);
  if (r.people + r.cars == 0)
  {
    if (h.inTheWay >= 0)
      core::log("fleet: a car waited %.1f s for someone to get out of its place", now - h.inTheWay);
    h.inTheWay = -1;
    return false;
  }
  if (h.inTheWay < 0)
    h.inTheWay = now;
  return true;
}

bool stillBuilding(const Vehicle& v)
{
  return std::any_of(g_pending.begin(), g_pending.end(), [&](const PendingLook& p) { return p.v == v; }) ||
         std::any_of(g_whole.begin(), g_whole.end(), [&](const WholeBuild& w) { return w.v == v; }) ||
         std::any_of(g_byParts.begin(), g_byParts.end(), [&](const PartsBuild& b) { return b.v == v; }) ||
         std::any_of(g_jobs.begin(), g_jobs.end(), [&](const FitJob& j) { return j.v == v; }) ||
         std::any_of(g_recheck.begin(), g_recheck.end(), [&](const Recheck& r) { return r.v == v; });
}
} // namespace

bool madeHere(const Vehicle& v)
{
  return game::exists(v) && isOurs(v);
}

int partsBack(const Vehicle& v, const std::vector<uint32_t>& had, bool byAdd, std::string* text)
{
  const std::vector<uint32_t> on = game::exists(v) ? vparts::list(v) : std::vector<uint32_t>{};
  if (on.empty() || had.empty())
    return -1;
  std::vector<uint32_t> off;
  for (uint32_t p : had)
    if (!vparts::isSet(p) && std::find(on.begin(), on.end(), p) == on.end())
      off.push_back(p);
  // What it has now and hadn't before: a bumper that had come off, say. On an unmarked car a livery or a decal among
  // them would give it away, and comes off again.
  int fresh = 0;
  for (uint32_t p : on)
  {
    if (std::find(had.begin(), had.end(), p) != had.end())
      continue;
    const uint32_t slot = slotOf(p);
    const bool marks = undercover(v) && slot &&
                       (slot == kLiverySlot || std::find(std::begin(kDecorSlots), std::end(kDecorSlots), slot) != std::end(kDecorSlots));
    if (marks && game::has(kRemoveModItem))
      vh::invoke<void>(kRemoveModItem, v, uint64_t(p));
    if (text && ++fresh <= 12)
      *text += core::fmt("%s %08X[%08X]%s", fresh == 1 ? "; new on it:" : "", p, slot, marks ? " taken off" : "");
  }
  if (off.empty())
    return 0;
  vparts::openSlots(v, had);
  int n = 0;
  for (uint32_t p : off)
  {
    const uint32_t slot = slotOf(p);
    uint32_t cur = 0;
    if (slot && !vparts::slotItem(v, slot, &cur))
      cur = partIn(v, slot);
    if (cur && cur != p && game::has(kRemoveModItem))
      vh::invoke<void>(kRemoveModItem, v, uint64_t(cur));
    if (!(byAdd && vparts::ready() && vparts::add(v, p)) && game::has(kAddModItem))
      fitItem(v, p);
    if (text && ++n <= 24)
      *text += core::fmt("%s %08X[%08X:%08X]", n == 1 ? "; put back:" : "", p, slot, cur);
  }
  return int(off.size());
}

bool building(const Vehicle& v)
{
  return stillBuilding(v);
}

void holdUntilBuilt(const Vehicle& v)
{
  if (!game::exists(v) || held(v))
    return;
  ENTITY::SET_ENTITY_VISIBLE(v, FALSE);
  ENTITY::SET_ENTITY_COLLISION(v, FALSE, FALSE, FALSE);
  ENTITY::FREEZE_ENTITY_POSITION(v, TRUE);
  const double now = core::now();
  HiddenBuild h{};
  h.v = v, h.since = now, h.until = now + 20.0;
  g_hidden.push_back(h);
}

void buildHidden(const Vehicle& v)
{
  holdUntilBuilt(v);
}

bool held(const Vehicle& v)
{
  return std::any_of(g_hidden.begin(), g_hidden.end(), [&](const HiddenBuild& h) { return h.v == v; });
}

// No key needed: a car the game didn't sell you asks you to hotwire it or clone its key, and its engine won't start
// till you do. What stops it is the car itself: its lock state and two immobilizer bits (Kerosene's No Key Needed,
// nokey.cpp, from oakboat/gta6master and VISE, all MIT; checked in game on 1.0.2.1). LPDFR's cars are unlocked when
// made and again 1 s and 4 s later (the game may lock them in their first frames), and on duty any police car or car
// of LPDFR's within a few metres of you is unlocked before you get in.
constexpr uint64_t kSetLockState = 0xF8A2AA2669087595ull; // SET_VEHICLE_DOORS_LOCKED (vehicle, state)
constexpr uint64_t kImmobilizerA = 0xE0EF4FFB6A7C23C7ull; // (vehicle, BOOL): FALSE clears bit 13
constexpr uint64_t kImmobilizerB = 0xEF7185CF3B34C7C6ull; // (vehicle, BOOL): FALSE clears bit 12
constexpr uint64_t kLawVehicle = 0x1A222320871FDED3ull;   // _IS_LAW_ENFORCEMENT_VEHICLE
struct KeyJob
{
  Vehicle v;
  double at;
  int step;
};
std::vector<KeyJob> g_keyJobs;
std::vector<Vehicle> g_keyless; // unlocked near you already (not again)

bool unlockCar(const Vehicle& v)
{
  if (!game::exists(v) || !game::has(kSetLockState) || !game::has(kImmobilizerA) || !game::has(kImmobilizerB))
    return false;
  vh::invoke<void>(kSetLockState, v, 1);
  vh::invoke<void>(kImmobilizerA, v, FALSE);
  vh::invoke<void>(kImmobilizerB, v, FALSE);
  return true;
}

void keyless(const Vehicle& v)
{
  if (!game::exists(v))
    return;
  if (g_keyJobs.size() >= 64)
    g_keyJobs.erase(g_keyJobs.begin());
  g_keyJobs.push_back({v, core::now(), 0});
}

void keysTick(double now)
{
  static bool s_said = false;
  for (size_t i = 0; i < g_keyJobs.size();)
  {
    KeyJob& j = g_keyJobs[i];
    static const double kAgain[] = {0.0, 1.0, 4.0};
    bool done = !game::exists(j.v);
    if (!done && now >= j.at + kAgain[j.step])
    {
      const bool ok = unlockCar(j.v);
      if (!s_said)
      {
        s_said = true;
        core::log("keys: LPDFR's cars %s", ok ? "need no key (unlocked, immobilizer cleared)"
                                              : "can't be unlocked here (the natives are missing)");
      }
      done = !ok || ++j.step >= 3;
    }
    if (done)
      g_keyJobs.erase(g_keyJobs.begin() + long(i));
    else
      ++i;
  }
  // On duty: the police car (or one of LPDFR's) you walk up to.
  static double s_next = 0;
  if (now < s_next || !duty::on())
    return;
  s_next = now + 0.4;
  const Ped me = game::me();
  if (game::inVehicle(me))
    return;
  g_keyless.erase(std::remove_if(g_keyless.begin(), g_keyless.end(), [](const Vehicle& v) { return !game::exists(v); }),
                  g_keyless.end());
  for (const Vehicle& v : game::nearbyVehicles(7.f, 8))
  {
    if (std::find(g_keyless.begin(), g_keyless.end(), v) != g_keyless.end())
      continue;
    const bool police = game::has(kLawVehicle) && vh::invoke<BOOL>(kLawVehicle, v) != FALSE;
    if (!police && !madeHere(v) && !isOurs(v))
      continue;
    if (unlockCar(v))
    {
      g_keyless.push_back(v);
      if (g_keyless.size() > 32)
        g_keyless.erase(g_keyless.begin());
    }
  }
}

namespace
{
void burstTick(double now); // (with watchDrive, below)
void rollTick(double now);

// How much of a look's whole part list is on a car.
struct Fit
{
  std::vector<uint32_t> missing;
  std::vector<int> closed;             // each missing part's slot: 1 closed, 0 open, -1 can't be read
  int wanted = 0, others = 0;          // the parts counted; what's on the car besides the list
  uint32_t livery = 0;
  bool liveryOn = false;
  std::string leftOut, text;           // for the log
};

// ON: the car's own part list. A part is on when that list has it or the game's own slot reader finds it in its slot
// (paint isn't always in the list). Two kinds of part the game leaves off its own cars too aren't missing: a part that is
// only a set of other parts (the game puts those on, never the set), and a part whose slot is closed with nothing on the
// list to open it.
Fit fitOf(const Vehicle& v, const Look& look, const std::vector<uint32_t>& on)
{
  Fit f;
  for (const auto& sp : look.parts)
    if (sp.first == kLiverySlot)
      f.livery = sp.second;
  // (An undercover car has none: the parts alone say whether it's whole.)
  f.liveryOn = look.plain || (f.livery && std::find(on.begin(), on.end(), f.livery) != on.end());
  std::vector<uint32_t> notOn, slots;
  int sets = 0, shut = 0;
  std::string shutText;
  for (uint32_t p : look.whole)
  {
    if (vparts::isSet(p))
    {
      ++sets;
      continue;
    }
    ++f.wanted;
    if (std::find(on.begin(), on.end(), p) != on.end())
      continue;
    const uint32_t slot = slotOf(p);
    uint32_t cur = 0;
    if (slot && vparts::slotItem(v, slot, &cur) && cur == p)
      continue;
    notOn.push_back(p);
    slots.push_back(slot);
  }
  const std::vector<uint32_t> opens = vparts::opened(look.whole);
  const std::vector<int> closed = vparts::slotsClosed(v, slots);
  for (size_t k = 0; k < notOn.size(); ++k)
  {
    if (closed[k] == 1 && std::find(opens.begin(), opens.end(), slots[k]) == opens.end())
    {
      if (++shut <= 8)
        shutText += core::fmt(" %08X", notOn[k]);
      --f.wanted;
      continue;
    }
    f.missing.push_back(notOn[k]);
    f.closed.push_back(closed[k]);
  }
  if (sets || shut)
    f.leftOut = core::fmt(" (not counted, the game leaves them off too: %d set(s) of parts, %d part(s) for a "
                          "closed slot the list doesn't open%s%s)",
                          sets, shut, shut ? ":" : "", shutText.c_str());
  for (uint32_t p : on)
    if (std::find(look.whole.begin(), look.whole.end(), p) == look.whole.end())
      ++f.others;
  for (size_t k = 0; k < f.missing.size() && k < 24; ++k)
    f.text += core::fmt(" %08X", f.missing[k]);
  return f;
}

// The paint a car ends up with, by the game's own colour of the part in its first paint slot (from the car's part list:
// the slot natives say a painted slot is empty). LISTED: it's the list's.
std::string paintOf(const Look& look, const std::vector<uint32_t>& on, bool* listed = nullptr)
{
  if (listed)
    *listed = false;
  for (uint32_t p : on)
    if (slotOf(p) == kPrimaryPaintSlot)
    {
      int rgb[3] = {-1, -1, -1};
      paintRgb(p, rgb);
      const bool ours = std::find(look.whole.begin(), look.whole.end(), p) != look.whole.end();
      if (listed)
        *listed = ours;
      return core::fmt("; paint %08X (%d,%d,%d)%s", p, rgb[0], rgb[1], rgb[2], ours ? ", the list's" : ", NOT the list's");
    }
  return "; no paint part in its first paint slot";
}

// Nothing on an undercover car may give it away: the parts it has besides the list's, and whether its lights are there.
void logUnlisted(const Vehicle& v, const char* name, const Look& look, const std::vector<uint32_t>& on)
{
  std::string more;
  int n = 0;
  for (uint32_t p : on)
    if (std::find(look.whole.begin(), look.whole.end(), p) == look.whole.end() && ++n <= 12)
      more += core::fmt(" %08X[%08X]", p, slotOf(p));
  core::log("fleet: undercover %s: livery slot %08X, light patterns %s, not on the list:%s", name, liveryOf(v),
            elights::lightBar(v) == 1 ? "there" : "NOT there", more.empty() ? " nothing" : more.c_str());
}

std::vector<uint32_t> slotsOf(const std::vector<uint32_t>& parts)
{
  std::vector<uint32_t> out;
  for (uint32_t p : parts)
    out.push_back(slotOf(p));
  return out;
}

// The first car in g_byParts, one step. One car at a time: the next one waits its turn (out of sight, as they all are
// while they're built), and so does this one for a saved look going on.
void partsStep(double now)
{
  while (!g_byParts.empty() && !game::exists(g_byParts.front().v))
    g_byParts.erase(g_byParts.begin());
  if (g_byParts.empty() || !g_jobs.empty() || !g_recheck.empty())
    return;
  PartsBuild& b = g_byParts.front();
  if (now < b.at)
    return;
  if (b.since == 0)
    b.since = now;
  const std::vector<uint32_t> on = vparts::list(b.v);
  // A car just made can't be read for a moment, and the game's parts are still being looked up right after a start.
  if ((on.empty() || !vparts::ready()) && now - b.since < 6.0)
  {
    b.at = now + 0.1;
    return;
  }
  if (!b.look.picked.empty())
    vparts::openThese(b.v, slotsOf(b.look.picked));
  const Fit f = fitOf(b.v, b.look, on);
  if (b.rounds == 0)
    b.first = f.missing.size();
  // (A car just made can refuse everything for a moment: rounds that got nothing on at all aren't counted as stuck.)
  else
    b.same = f.missing == b.missing && f.missing.size() < b.first ? b.same + 1 : 0;
  b.missing = f.missing;
  const bool stuck = on.empty() || b.same >= 3 || b.rounds >= 12;
  // What the game rolled for the car can still be going on when the first round takes it off.
  std::vector<uint32_t> things;
  for (uint32_t p : on)
    if (std::find(b.look.whole.begin(), b.look.whole.end(), p) == b.look.whole.end() &&
        (ownersThing(slotOf(p)) || std::find(b.look.never.begin(), b.look.never.end(), p) != b.look.never.end()))
      things.push_back(p);
  if (b.rounds && ((f.missing.empty() && (things.empty() || b.rounds >= 4)) || stuck))
  {
    if (!stuck && now - b.putAt < 1.0) // whole: looked at once more when the game has had a second to show it
    {
      b.at = b.putAt + 1.0;
      return;
    }
    bool painted = false;
    const std::string paint = paintOf(b.look, on, &painted);
    // (Vans may have no paint on their list.)
    painted = painted || std::none_of(b.look.whole.begin(), b.look.whole.end(),
                                      [](uint32_t p) { return slotOf(p) == kPrimaryPaintSlot; });
    const bool good = f.liveryOn && painted && f.missing.size() * 8 <= b.look.whole.size();
    core::log("fleet: %s for %s part by part, %d round(s) in %.1f s: %d of %d parts on, livery %08X %s, %d other parts%s%s%s%s",
              b.model.name, b.dept.c_str(), b.rounds, now - b.since, f.wanted - int(f.missing.size()), f.wanted, f.livery,
              f.liveryOn ? "on" : "NOT on", f.others, paint.c_str(), f.leftOut.c_str(),
              f.missing.empty() ? "" : "; left out:", f.text.c_str());
    if (b.look.plain)
      logUnlisted(b.v, b.model.name, b.look, on);
    const PartsBuild done = b;
    g_byParts.erase(g_byParts.begin());
    if (good)
      return noteLivery(liveryOf(done.v));
    core::log("fleet: that isn't their car: the same list as a preset instead (it may stop and go when an officer drives it)");
    if (dressPreset(done.v, done.model, done.look, done.dept, done.uniform))
      return;
    if (done.look.plain)
      dressPlain(done.v, done.model, done.look);
    else
      dressOld(done.v, done.model, &done.look, done.dept, done.uniform);
    return;
  }
  // A round, all of it in one frame, as a preset does it: the game rebuilds the car once for all the changes in a frame.
  // First what isn't on the list comes off (whatever the game rolled for a car somebody owns: trim, stickers, a dealer's
  // banner). In later rounds only stickers and the like: by then the parts a set of the list puts on are there too, and
  // those aren't on the list themselves.
  const bool remove = game::has(kRemoveModItem);
  int off = 0, put = 0;
  if (b.rounds == 0)
  {
    b.putAt = now;
    for (uint32_t p : on)
      if (remove && std::find(b.look.whole.begin(), b.look.whole.end(), p) == b.look.whole.end())
        vh::invoke<void>(kRemoveModItem, b.v, uint64_t(p)), ++off;
  }
  else if (remove)
    for (uint32_t p : things)
      vh::invoke<void>(kRemoveModItem, b.v, uint64_t(p)), ++off;
  std::string slots;
  const int reopened = vparts::openSlots(b.v, b.look.whole, &slots);
  // Then the list: the parts that open a slot first, the paint last. The sets once (the game puts their parts on).
  std::vector<uint32_t> todo = f.missing;
  if (b.rounds == 0)
    for (uint32_t p : b.look.whole)
      if (vparts::isSet(p))
        todo.push_back(p);
  auto order = [](uint32_t p) {
    return !vparts::opened({p}).empty() ? 0 : isPaintSlot(slotOf(p)) ? 2 : 1;
  };
  std::vector<std::pair<int, uint32_t>> sorted;
  for (uint32_t p : todo)
    sorted.push_back({order(p), p});
  std::stable_sort(sorted.begin(), sorted.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
  for (const auto& o : sorted)
  {
    const uint32_t p = o.second, slot = slotOf(p);
    uint32_t cur = 0;
    if (b.rounds && slot && !vparts::slotItem(b.v, slot, &cur))
      cur = partIn(b.v, slot);
    if (cur && cur != p && remove)
      vh::invoke<void>(kRemoveModItem, b.v, uint64_t(cur));
    // The game's own add doesn't wait for the part's model; the fit native can, so it only gets the few that are left,
    // every other round.
    if (!((b.rounds % 2 == 0 || sorted.size() > 12) && vparts::add(b.v, p)) && game::has(kAddModItem))
      fitItem(b.v, p);
    ++put;
  }
  core::log("fleet: %s for %s, round %d: %d part(s) off, %d on; %d closed slot(s) opened%s", b.model.name, b.dept.c_str(),
            b.rounds + 1, off, put, std::max(0, reopened), slots.c_str());
  ++b.rounds;
  b.at = now + 0.4;
}

// ---- Your own picks (carbuild.h) ----
// A car still waiting to be built gets them in its list. One that stands there finished is changed in place, only the
// parts that differ and in view: a round is all in one frame, as when it's built, so a push bar is swapped for another
// without the car ever being without one.
struct Custom
{
  Vehicle v;
  std::string model, dept;
  std::vector<uint32_t> built;  // what it was made from; {}: read off it once it's finished
  carbuild::Setup is, want;     // IS: what's on it, or going on
  carbuild::Change change;
  bool busy = false;
  int rounds = 0, calm = 0;
  double at = 0, since = 0;
  uint32_t refused = 0; // kinds the game wouldn't change, a bit each
};
std::vector<Custom> g_custom;

// The agency's own light set, for a car that comes with the one that leaves a roof bar dark.
uint32_t lightSetOf(const std::string& dept)
{
  const uint32_t dark = carsetup::table().noBarLights;
  for (const AgencyRecipe& r : kAgencyRecipes)
    if (dept == r.dept)
      for (int i = 0; i < r.count; ++i)
        if (r.pairs[2 * i] == kLightSetSlot && r.pairs[2 * i + 1] != dark)
          return r.pairs[2 * i + 1];
  return 0;
}

// The parts your picks put on, of those on the car.
std::vector<uint32_t> pickedParts(const Custom& c, const std::vector<uint32_t>& all)
{
  std::vector<uint32_t> out;
  for (uint32_t p : all)
  {
    const int k = carbuild::kindOf(carsetup::table(), c.model, p);
    if (k >= 0 && c.want.pick[k] != carbuild::kAsBuilt)
      out.push_back(p);
  }
  return out;
}

void customStep(Custom& c, double now)
{
  const carbuild::Table& t = carsetup::table();
  if (std::memcmp(c.is.pick, c.want.pick, sizeof c.is.pick) != 0)
  {
    const uint32_t lights = lightSetOf(c.dept);
    for (PartsBuild& b : g_byParts)
      if (b.v == c.v && b.rounds == 0)
      {
        // Not begun yet: it's built with them, and looked at once more when it's done.
        c.change = carbuild::between(t, c.model, c.built, {}, c.want, lights);
        b.look.whole = carbuild::apply(t, c.model, c.built, c.want, lights, &b.look.never);
        b.look.picked = pickedParts(c, b.look.whole);
        c.is = c.want, c.busy = true, c.rounds = c.calm = 0, c.since = 0, c.refused = 0;
        core::log("your car: the %s is built with your picks (%s): %d part(s) more, %d fewer", c.model.c_str(),
                  carbuild::text(c.want).c_str(), int(c.change.on.size()), int(c.change.off.size()));
        return;
      }
    if (stillBuilding(c.v))
      return;
    if (c.built.empty() && (c.built = vparts::list(c.v)).empty())
      return;
    const carbuild::Change next = carbuild::between(t, c.model, c.built, c.is, c.want, lights);
    if (c.busy)
      carbuild::then(&c.change, next);
    else
      c.change = next;
    c.is = c.want, c.busy = true, c.rounds = c.calm = 0, c.at = now, c.since = 0, c.refused = 0;
  }
  if (!c.busy || now < c.at || stillBuilding(c.v))
    return;
  if (c.since == 0)
    c.since = now;
  const std::vector<uint32_t> on = vparts::list(c.v);
  if ((on.empty() || !vparts::ready()) && now - c.since < 4.0)
  {
    c.at = now + 0.1;
    return;
  }
  std::vector<uint32_t> missing, extra;
  for (uint32_t p : c.change.on)
  {
    uint32_t cur = 0;
    if (!vparts::isSet(p) && std::find(on.begin(), on.end(), p) == on.end() &&
        !(slotOf(p) && vparts::slotItem(c.v, slotOf(p), &cur) && cur == p))
      missing.push_back(p);
  }
  for (uint32_t p : on)
    if (std::find(c.change.off.begin(), c.change.off.end(), p) != c.change.off.end() ||
        std::find(c.change.never.begin(), c.change.never.end(), p) != c.change.never.end())
      extra.push_back(p);
  const bool there = missing.empty() && extra.empty();
  if ((there && ++c.calm >= 2) || c.rounds >= 7)
  {
    std::string text;
    for (uint32_t p : missing)
      text += core::fmt(" %08X won't go on", p);
    for (uint32_t p : extra)
      text += core::fmt(" %08X won't come off", p);
    for (const std::vector<uint32_t>* l : {&missing, &extra})
      for (uint32_t p : *l)
        if (const int k = carbuild::kindOf(t, c.model, p); k >= 0)
          c.refused |= 1u << k;
    core::log("your car: the %s as you want it (%s), %d round(s) in %.1f s:%s", c.model.c_str(), carbuild::text(c.is).c_str(),
              c.rounds, now - c.since, text.empty() ? " all of it" : text.c_str());
    c.busy = false;
    elights::watch(c.v);
    return;
  }
  if (there) // once more in a moment: the game may bring something back with another part
  {
    c.at = now + 0.4;
    return;
  }
  c.calm = 0;
  if (game::has(kRemoveModItem))
    for (uint32_t p : extra)
      vh::invoke<void>(kRemoveModItem, c.v, uint64_t(p));
  vparts::openSlots(c.v, c.change.all);
  vparts::openThese(c.v, slotsOf(missing));
  std::stable_sort(missing.begin(), missing.end(), [](uint32_t a, uint32_t b) {
    return !vparts::opened({a}).empty() && vparts::opened({b}).empty(); // (what makes room for another first)
  });
  for (uint32_t p : missing)
  {
    // (Something else of the game's own in its place, a set of lights say.)
    const uint32_t slot = slotOf(p);
    uint32_t cur = 0;
    if (c.rounds && slot && vparts::slotItem(c.v, slot, &cur) && cur && cur != p && game::has(kRemoveModItem))
      vh::invoke<void>(kRemoveModItem, c.v, uint64_t(cur));
    if (!(c.rounds % 3 != 2 && vparts::add(c.v, p)) && game::has(kAddModItem))
      fitItem(c.v, p);
  }
  core::log("your car: the %s, round %d: %d part(s) off, %d on", c.model.c_str(), c.rounds + 1, int(extra.size()),
            int(missing.size()));
  ++c.rounds;
  c.at = now + 0.35;
}

void customTick(double now)
{
  g_custom.erase(std::remove_if(g_custom.begin(), g_custom.end(), [](const Custom& c) { return !game::exists(c.v); }),
                 g_custom.end());
  for (Custom& c : g_custom)
    customStep(c, now);
}

Custom* customOf(const Vehicle& v)
{
  for (Custom& c : g_custom)
    if (c.v == v)
      return &c;
  return nullptr;
}
} // namespace

bool customize(const Vehicle& v, const carbuild::Setup& s, const std::string& dept)
{
  if (!game::exists(v))
    return false;
  Custom* c = customOf(v);
  if (!c)
  {
    const std::string model = carsetup::model(game::model(v));
    if (model.empty())
      return false;
    Custom n;
    n.v = v, n.model = model, n.dept = dept;
    for (const PartsBuild& b : g_byParts)
      if (b.v == v)
        n.built = b.look.whole;
    for (const WholeBuild& w : g_whole)
      if (w.v == v)
        n.built = w.look.whole;
    g_custom.push_back(n);
    c = &g_custom.back();
  }
  c->want = s;
  return true;
}

bool customizing(const Vehicle& v)
{
  const Custom* c = customOf(v);
  return c && (c->busy || std::memcmp(c->is.pick, c->want.pick, sizeof c->is.pick) != 0);
}

uint32_t customRefused(const Vehicle& v)
{
  const Custom* c = customOf(v);
  return c && !c->busy ? c->refused : 0u;
}

const std::vector<uint32_t>& customBase(const Vehicle& v)
{
  static const std::vector<uint32_t> none;
  const Custom* c = customOf(v);
  return c ? c->built : none;
}

bool roofBar(const Vehicle& v)
{
  const Custom* c = customOf(v);
  return c && !c->built.empty() && carbuild::now(carsetup::table(), c->model, carbuild::Bar, c->built, c->is) != 0;
}

void upkeep(double now)
{
  burstTick(now);
  rollTick(now);
  keysTick(now);
  previewTick();
  customTick(now); // (before the building: a car that hasn't begun yet gets your picks in its list)
  partsStep(now);
  // Cars given a whole part list as one preset: is it on? The car's own part list says (the game's list, else the
  // native's). The livery tells the department's car from the model's default (what the preset native falls back
  // to when it doesn't know a number).
  for (size_t i = 0; i < g_whole.size();)
  {
    WholeBuild& w = g_whole[i];
    if (!game::exists(w.v))
    {
      game::freePreset(w.preset);
      g_whole.erase(g_whole.begin() + long(i));
      continue;
    }
    if (now < w.at)
    {
      ++i;
      continue;
    }
    std::vector<uint32_t> on = vparts::list(w.v);
    if (on.empty())
      on = itemsOn(w.v);
    ++w.looks;
    if (on.empty() && w.looks < 5)
    {
      w.at = now + 0.5; // the car's parts can't be read yet
      ++i;
      continue;
    }
    const Fit fit = fitOf(w.v, w.look, on);
    const uint32_t livery = fit.livery;
    const std::vector<uint32_t>& missing = fit.missing;
    const std::vector<int>& missingClosed = fit.closed; // each missing part's slot: 1 closed, 0 open, -1 can't be read
    const int wanted = fit.wanted, others = fit.others;
    const std::string &leftOut = fit.leftOut, &text = fit.text;
    // (An undercover car has none: the parts alone say whether the game took the list.)
    const bool liveryOn = fit.liveryOn;
    if (on.empty())
    {
      core::log("fleet: %s for %s: its parts can't be read; left as the game dressed it", w.model.name, w.dept.c_str());
    }
    else if (!liveryOn || missing.size() * 4 > w.look.whole.size())
    {
      // Not the department's car: the game didn't take the list. The older way, from the model's preset.
      core::log("fleet: %s for %s: the preset of LPDFR's own didn't take (%d of %d parts on, livery %08X %s, %d other "
                "parts): the model's preset and its slots instead",
                w.model.name, w.dept.c_str(), int(wanted - int(missing.size())), wanted, livery,
                liveryOn ? "on" : "not on", others);
      const WholeBuild keep = w;
      game::freePreset(keep.preset);
      g_whole.erase(g_whole.begin() + long(i));
      if (keep.look.plain)
        dressPlain(keep.v, keep.model, keep.look);
      else
        dressOld(keep.v, keep.model, &keep.look, keep.dept, keep.uniform);
      continue;
    }
    else if (!missing.empty() && w.rounds < 3 && missing != w.tried)
    {
      // Most of it is on: the car is made exactly the list, slot by slot. For each part left out, whatever is in its
      // slot (read with the game's own reader: the slot native says a painted slot is empty, so the black paint was
      // never taken off and the new paint was refused) comes off, then the part goes on: the fit native (the mod
      // shop's, what Kerosene's respray uses), the game's add on the second round, the fit native again on the third.
      // Looked at again a second later each time. First, every slot the list's parts open that is closed on the car
      // is opened: a closed slot is why a part is refused whatever puts it on (in the executable the fit native is
      // the game's add and nothing more, 0x04ABE000 -> 0x03D1E490 -> 0x03D1E560, the routine a preset uses too; none
      // of them checks a kit). Each part says how its slot was. A round that leaves the same parts out is the last.
      std::string did, slots;
      int put = 0;
      const int reopened = vparts::openSlots(w.v, w.look.whole, &slots);
      std::vector<uint32_t> missingSlots;
      for (uint32_t p : missing)
        missingSlots.push_back(slotOf(p));
      const std::vector<int> now2 = vparts::slotsClosed(w.v, missingSlots);
      for (size_t k = 0; k < missing.size(); ++k)
      {
        const uint32_t p = missing[k];
        const uint32_t slot = missingSlots[k];
        uint32_t cur = 0;
        const bool read = slot && vparts::slotItem(w.v, slot, &cur);
        if (!read && slot)
          cur = partIn(w.v, slot);
        if (cur && cur != p && game::has(kRemoveModItem))
          vh::invoke<void>(kRemoveModItem, w.v, uint64_t(cur));
        const bool viaAdd = w.rounds == 1 && vparts::ready() && vparts::add(w.v, p);
        if (!viaAdd && game::has(kAddModItem))
          fitItem(w.v, p);
        ++put;
        did += core::fmt(" %08X[%08X:%08X%s,%s]", p, slot, cur, read ? "" : "?",
                         missingClosed[k] < 0    ? "slot unread"
                         : missingClosed[k] == 0 ? "open"
                         : now2[k] == 0          ? "closed, opened"
                                                 : "closed");
      }
      core::log("fleet: %s for %s: round %d: %d of %d parts on, livery on%s; %d closed slot(s) opened:%s; %d put on "
                "(part[slot:was there,its slot]) by %s:%s",
                w.model.name, w.dept.c_str(), w.rounds + 1, wanted - int(missing.size()), wanted, leftOut.c_str(),
                reopened < 0 ? 0 : reopened, reopened < 0 ? " (the car's slots can't be read)" : slots.c_str(), put,
                w.rounds == 1 ? "the game's add" : "the fit native", did.c_str());
      ++w.rounds;
      w.tried = missing;
      w.at = now + 1.0;
      ++i;
      continue;
    }
    else
    {
      const std::string paintText = paintOf(w.look, on);
      core::log("fleet: %s for %s is the game's own build after %d round(s): %d of %d parts on, livery %08X on, %d other "
                "parts%s%s%s%s",
                w.model.name, w.dept.c_str(), w.rounds, wanted - int(missing.size()), wanted, livery, others,
                paintText.c_str(), leftOut.c_str(), missing.empty() ? "" : "; still left out:", text.c_str());
      if (w.look.plain)
        logUnlisted(w.v, w.model.name, w.look, on);
      // What's in the slot of each part that never went on, whether its slot is closed, and both colours for a paint.
      for (size_t k = 0; k < missing.size(); ++k)
      {
        const uint32_t p = missing[k];
        const uint32_t slot = slotOf(p);
        uint32_t cur = 0;
        const bool read = slot && vparts::slotItem(w.v, slot, &cur);
        int want[3] = {-1, -1, -1}, has[3] = {-1, -1, -1};
        const bool paint = slot && isPaintSlot(slot);
        if (paint)
        {
          paintRgb(p, want);
          if (cur)
            paintRgb(cur, has);
        }
        const int shutNow = missingClosed[k];
        core::log("fleet:   %08X: slot %08X holds %08X%s, the slot is %s%s", p, slot, cur,
                  read ? "" : " (slot not readable)", shutNow < 0 ? "unread" : shutNow ? "closed" : "open",
                  paint ? core::fmt(" (paint: wanted %d,%d,%d; there %d,%d,%d)", want[0], want[1], want[2], has[0], has[1],
                                    has[2])
                              .c_str()
                        : "");
      }
    }
    noteLivery(liveryOf(w.v));
    game::freePreset(w.preset);
    g_whole.erase(g_whole.begin() + long(i));
  }
  for (size_t i = 0; i < g_hidden.size();)
  {
    HiddenBuild& h = g_hidden[i];
    if (!game::exists(h.v))
    {
      showCrew(h); // the car is gone: whoever sat in it is on foot now
      g_hidden.erase(g_hidden.begin() + long(i));
      continue;
    }
    hideCrew(h); // a crew seated after the car was made
    if ((now - h.since > 0.5 && !stillBuilding(h.v)) || now >= h.until)
    {
      if (standsInIt(h, now))
      {
        ++i;
        continue;
      }
      reveal(h);
      core::log("fleet: a car built out of sight is ready after %.1f s", now - h.since);
      g_hidden.erase(g_hidden.begin() + long(i));
      continue;
    }
    ++i;
  }
  double t = core::now();
  // Each step timed: over 50 ms, it's named in the log (a hitch hunt).
  auto lap = [&](const char* what) {
    const double n = core::now(), ms = (n - t) * 1000.0;
    if (ms > 50.0)
      core::log("fleet: %s took %.0f ms", what, ms);
    t = n;
  };
  prewarm(now);
  lap("prewarm");
  // Saved looks going on: one part change every 60 ms at most (each one costs the game a rebuild of the car in its
  // next frame; two a frame still slowed it down for seconds).
  static double s_nextChange = 0;
  if (!g_jobs.empty() && now >= s_nextChange)
  {
    s_nextChange = now + 0.06;
    FitJob& j = g_jobs.front();
    int budget = 1;
    if (!game::exists(j.v))
      g_jobs.erase(g_jobs.begin());
    else
    {
      int slotsLooked = 0;
      while (budget > 0 && slotsLooked < 8 && j.at < j.slots.size())
      {
        const uint32_t slot = j.slots[j.at].first, want = j.slots[j.at].second;
        ++j.at;
        ++slotsLooked;
        uint32_t have = partIn(j.v, slot);
        if (have == want)
          continue;
        if (!have && want)
          have = occupantOf(j.v, slot, want);
        const double t0 = core::now();
        if (have && game::has(kRemoveModItem))
          vh::invoke<void>(kRemoveModItem, j.v, uint64_t(have));
        // Paint (and a factory paint, premix, finish, paint type) with the fit native, as the mod shop and Kerosene's
        // respray do (the game's add took it as done and nothing showed); any other part with the game's own add
        // first (no kit check: a police kit part goes on a model whose own kit lacks it), the fit native if it can't.
        if (want && (isPaintSlot(slot) || !vparts::add(j.v, want)))
          fitItem(j.v, want);
        const double took = (core::now() - t0) * 1000.0;
        if (took > 80.0)
          core::log("fleet: slot %08X part %08X took %.0f ms", slot, want, took);
        --budget;
      }
      // What's on the car: read once a frame from its own part list (asking the game "is this one installed?" for each
      // of 122 parts walked its list every time and froze the game for seconds), and 40 looked at a frame at most.
      std::vector<uint32_t> onCar;
      if (j.at >= j.slots.size() && j.extraAt < j.extra.size())
        onCar = vparts::list(j.v);
      int looked = 0;
      while (budget > 0 && looked < 40 && j.at >= j.slots.size() && j.extraAt < j.extra.size())
      {
        const uint32_t x = j.extra[j.extraAt++];
        ++looked;
        if (std::find(onCar.begin(), onCar.end(), x) != onCar.end())
          continue;
        const double t0 = core::now();
        if (!vparts::add(j.v, x))
          fitItem(j.v, x);
        const double took = (core::now() - t0) * 1000.0;
        if (took > 80.0)
          core::log("fleet: part %08X took %.0f ms", x, took);
        --budget;
      }
      if (j.at >= j.slots.size() && j.extraAt >= j.extra.size())
      {
        core::log("fleet: the saved look is on (%d slots, %d other parts); the game's add next", int(j.slots.size()),
                  int(j.extra.size()));
        g_recheck.push_back({j.v, j.wanted, now + 0.1, 160});
        j.verify.at = now + 1.0;
        g_verify.push_back(j.verify);
        g_jobs.erase(g_jobs.begin());
      }
    }
  }
  lap("the saved look's step");
  // One car at a time (two cars taking parts at once crashed the game, in its own code): only the first.
  for (size_t i = 0; i < g_recheck.size() && i < 1;)
  {
    Recheck& r = g_recheck[i];
    if (!game::exists(r.v))
    {
      g_recheck.erase(g_recheck.begin() + long(i));
      continue;
    }
    // Every other car waits for this one: half a minute at most, whatever holds it up.
    if (r.since == 0)
      r.since = now;
    if (now - r.since > 30.0)
    {
      core::log("fleet: a car's parts weren't done in 30 s: left as it is, the next car's turn");
      g_recheck.erase(g_recheck.begin() + long(i));
      continue;
    }
    if (now < r.at)
    {
      ++i;
      continue;
    }
    // The real car's other parts and the siren parts, six every few frames (all at once, the game hitched).
    if (!vparts::ready())
    {
      r.at = now + 0.25; // the catalog index is still being read
      ++i;
      continue;
    }
    std::string missing;
    int added = 0;
    const int n = vparts::complete(r.v, r.wanted, true, 1, &missing, &r.tried, &added);
    r.idle = added ? 0 : r.idle + 1;
    if (n <= 0 || --r.left <= 0 || r.idle >= 3)
    {
      core::log("fleet: parts done (%d pass(es) left); light bar %d%s%s", r.left, elights::lightBar(r.v),
                n > 0 ? "; still missing:" : "", n > 0 ? missing.c_str() : "");
      if (!r.wanted.empty())
        clearDecorations(r.v, r.wanted);
      g_recheck.erase(g_recheck.begin() + long(i));
      continue;
    }
    r.at = now + 0.08;
    ++i;
  }

  lap("the game's add step");
  // Presets finishing: when the parts haven't changed for 3/4 s (or after 6 s), the saved look goes on.
  for (size_t i = 0; i < g_pending.size();)
  {
    PendingLook& pl = g_pending[i];
    if (!game::exists(pl.v))
    {
      g_pending.erase(g_pending.begin() + long(i));
      continue;
    }
    if (now < pl.next)
    {
      ++i;
      continue;
    }
    pl.next = now + 0.25;
    std::vector<uint32_t> cur;
    cur.reserve(pl.parts.size());
    for (const auto& sp : pl.parts)
      cur.push_back(partIn(pl.v, sp.first));
    if (cur != pl.last)
    {
      pl.last = cur;
      pl.stableSince = now;
    }
    if (now - pl.stableSince < 0.75 && now < pl.giveUpAt)
    {
      ++i;
      continue;
    }
    // Another car still taking its parts: this one waits its turn (one at a time).
    if (!g_jobs.empty() || !g_recheck.empty())
    {
      pl.giveUpAt = std::max(pl.giveUpAt, now + 1.0);
      ++i;
      continue;
    }
    // A light bar? The light set is built as the preset's parts go on: give it 3 s, then try the next preset.
    const int bar = elights::lightBar(pl.v);
    const uint32_t current = pl.presets.empty() ? 0 : pl.presets[(pl.first + pl.tried - 1) % pl.presets.size()];
    if (bar == 0 && now - pl.appliedAt < 3.0)
    {
      ++i;
      continue;
    }
    if (bar == 0 && pl.tried < pl.presets.size())
    {
      const uint32_t next = pl.presets[(pl.first + pl.tried) % pl.presets.size()];
      core::log("fleet: preset %08X has no light bar; trying %08X", current, next);
      game::applyPreset(pl.v, next);
      ++pl.tried;
      pl.appliedAt = now;
      pl.stableSince = now;
      pl.giveUpAt = now + 6.0;
      pl.last.clear();
      ++i;
      continue;
    }
    if (bar == 1 && current)
      rememberBarPreset(pl.model, current);
    else if (bar == 0 && !pl.presets.empty())
      core::log("fleet: none of this model's %d police presets brought a light bar", int(pl.presets.size()));
    if (pl.parts.empty())
    {
      // A police car on its preset only: the siren parts (lights and sound) all the same.
      g_recheck.push_back({pl.v, {}, now, 60});
      g_pending.erase(g_pending.begin() + long(i));
      continue;
    }
    // Only the saved look's parts go on: a slot that was empty on the car you drove doesn't empty the preset's
    // (the preset's light bar and siren parts sit in slots the saved car may not have used).
    std::vector<std::pair<uint32_t, uint32_t>> preset, fit;
    int kept = 0;
    for (size_t k = 0; k < pl.parts.size(); ++k)
    {
      preset.push_back({pl.parts[k].first, cur[k]});
      if (pl.parts[k].second != 0)
        fit.push_back(pl.parts[k]);
      else if (cur[k] != 0)
        ++kept;
    }
    // Put on a couple of parts a frame (FitJob): each part change makes the game rebuild part of the car in its own
    // frame, and the whole look at once (some 70 changes) slowed the game to a crawl for seconds. The car is out of
    // sight, 100 m off, while it happens. Then the real car's other parts, then the game's add for whatever's left.
    {
      FitJob job;
      job.v = pl.v;
      job.slots = fit;
      job.extra = pl.extra;
      for (const auto& sp : pl.parts)
        if (sp.second)
          job.wanted.push_back(sp.second);
      for (uint32_t x : pl.extra)
        job.wanted.push_back(x);
      job.verify = {pl.v, fit, 0.0, 2, preset, bar == 1 ? current : 0u, pl.model};
      // A preset changes the car's spec, and the game then closes every slot again, the paint slots among them: the
      // parts that had opened them stay on and are never fitted again, so the look's paint was refused whatever put
      // it on. Every slot the car's parts and the look's open between them is opened again before the look goes on.
      std::vector<uint32_t> all = vparts::list(pl.v);
      all.insert(all.end(), job.wanted.begin(), job.wanted.end());
      std::string slots;
      const int reopened = vparts::openSlots(pl.v, all, &slots);
      if (reopened > 0)
        core::log("fleet: %d slot(s) the car's parts open were closed (the preset's change of spec) and are open again:%s",
                  reopened, slots.c_str());
      g_jobs.push_back(job);
    }
    core::log("fleet: preset on after %.1f s; the saved look fitted (%d of the preset's parts kept where the saved car had none)",
              now - (pl.giveUpAt - 6.0), kept);
    g_pending.erase(g_pending.begin() + long(i));
  }

  lap("the pending looks");
  for (size_t i = 0; i < g_verify.size() && g_jobs.empty() && g_recheck.empty();)
  {
    Verify& c = g_verify[i];
    if (!game::exists(c.v))
    {
      g_verify.erase(g_verify.begin() + long(i));
      continue;
    }
    if (now < c.at)
    {
      ++i;
      continue;
    }
    std::string which;
    const int off = partsOff(c.v, c.parts, &which);
    // The saved look took the preset's light bar off: the preset goes back on, and this model's saved look is
    // left off its cars from now on (the bar matters more than the exact look).
    if (c.barPreset && elights::lightBar(c.v) == 0)
    {
      core::log("fleet: the saved look took the light bar off: preset %08X put back; saved looks for this model are "
                "skipped from now on",
                c.barPreset);
      game::applyPreset(c.v, c.barPreset);
      if (std::find(g_skipSaved.begin(), g_skipSaved.end(), c.model) == g_skipSaved.end())
        g_skipSaved.push_back(c.model);
      g_verify.erase(g_verify.begin() + long(i));
      continue;
    }
    if (off == 0)
    {
      g_verify.erase(g_verify.begin() + long(i));
      continue;
    }
    if (--c.tries <= 0)
    {
      core::log("fleet: a rebuilt car still has %d part(s) unlike the saved one: %s", off, which.c_str());
      g_verify.erase(g_verify.begin() + long(i));
      continue;
    }
    // A part the game won't take on this car (the slot is left empty): the preset's own part goes back in that
    // slot instead (a police light bar is better than none), and that slot isn't fitted again.
    for (size_t k = 0; k < c.parts.size();)
    {
      const uint32_t slot = c.parts[k].first;
      auto ps = std::find_if(c.preset.begin(), c.preset.end(), [&](const auto& p) { return p.first == slot; });
      const bool paintSlot = isPaintSlot(slot);
      // A paint slot reads empty even while holding its paint: whether the paint took is read from the car's own
      // list of its parts (taking every "empty" reading for a refusal swapped a black that had taken for one that
      // didn't, and the car showed its factory silver).
      // What counts is the paint in that slot (the part list, each part's slot asked of the game) and its colour:
      // the wanted part merely being on the car somewhere isn't enough.
      if (paintSlot && c.parts[k].second != 0)
      {
        const uint32_t inSlot = occupantOf(c.v, slot, 0);
        int want[3], has[3];
        const bool same = inSlot == c.parts[k].second ||
                          (inSlot && paintRgb(c.parts[k].second, want) && paintRgb(inSlot, has) &&
                           std::abs(want[0] - has[0]) + std::abs(want[1] - has[1]) + std::abs(want[2] - has[2]) < 45);
        if (same || (!inSlot && !game::has(kItemSlot)))
        {
          c.parts.erase(c.parts.begin() + long(k)); // its colour is on: nothing more to do in that slot
          continue;
        }
        core::log("fleet: slot %08X holds %08X, not the paint %08X", slot, inSlot, c.parts[k].second);
      }
      if (paintSlot && c.parts[k].second != 0 && partIn(c.v, slot) != c.parts[k].second && c.refused.size() < 16 &&
          c.tries <= 4)
      {
        // A paint it won't take: the next of the same colour (black stays black), before giving the slot back.
        c.refused.push_back(c.parts[k].second);
        const uint32_t alt = samePaint(c.model, c.parts[k].second, c.refused, slot);
        if (alt)
        {
          core::log("fleet: slot %08X won't take %08X: trying %08X (the same colour)", slot, c.parts[k].second, alt);
          c.parts[k].second = alt;
          c.tries = std::max(c.tries, 3);
          ++k;
          continue;
        }
        // No other paint of that colour: it stays as it is (a paint slot can read empty while holding the paint,
        // and putting the old paint back undid a black that had taken).
        c.parts.erase(c.parts.begin() + long(k));
        continue;
      }
      if (!paintSlot && c.tries <= 4 && c.parts[k].second != 0 && partIn(c.v, slot) == 0 && ps != c.preset.end() &&
          ps->second != 0 && ps->second != c.parts[k].second)
      {
        core::log("fleet: slot %08X won't take %08X: the preset's %08X put back", slot, c.parts[k].second, ps->second);
        fitOnce(c.v, {{slot, ps->second}});
        c.parts.erase(c.parts.begin() + long(k));
        continue;
      }
      ++k;
    }
    core::log("fleet: %d part(s) of a rebuilt car changed after the fit, fitted again: %s", off, which.c_str());
    fitOnce(c.v, c.parts);
    c.at = now + 1.0;
    ++i;
  }
  lap("the verify step");
}

bool learnRealCar(const Vehicle& v, const std::string& dept, bool replaceSaved)
{
  if (!game::exists(v) || dept.empty() || isOurs(v) || v == g_preview)
    return false;
  const uint64_t m = game::model(v);
  const std::vector<Model> all = choices();
  if (std::none_of(all.begin(), all.end(), [&](const Model& c) { return c.key == m; }))
  {
    core::log("fleet: %016llX isn't a police model LPDFR knows: not learned", (unsigned long long)m);
    return false;
  }
  Look l = snapshot(v, dept);
  if (l.parts.empty())
    return false;
  if (replaceSaved)
  {
    const int before = savedCount(dept);
    g_saved.erase(std::remove_if(g_saved.begin(), g_saved.end(), [&](const Look& s) { return s.code == dept; }),
                  g_saved.end());
    if (before)
      core::log("fleet: %d car(s) saved for %s before replaced by a real one", before, dept.c_str());
  }
  if (!l.extra.empty())
  {
    // Saved before the full part list was kept: they can't build a working police car, this one can.
    const size_t before = g_saved.size();
    g_saved.erase(std::remove_if(g_saved.begin(), g_saved.end(),
                                 [&](const Look& s) { return s.code == dept && s.model == m && s.extra.empty(); }),
                  g_saved.end());
    if (g_saved.size() != before)
      core::log("fleet: %d older saved %s(s) for %s without the full part list dropped", int(before - g_saved.size()),
                modelName(m), dept.c_str());
  }
  if (savedCount(dept) >= kMaxLearned)
    return false;
  auto sorted = [](std::vector<std::pair<uint32_t, uint32_t>> p) {
    std::sort(p.begin(), p.end());
    return p;
  };
  const auto mine = sorted(l.parts);
  constexpr uint64_t kLawVehicle = 0x1A222320871FDED3ull, kVehicleClass = 0xB9A1D69F41F0839Eull;
  core::log("fleet: the real %s: law enforcement %d, class %d, siren on %d, %d part(s) beyond the known slots",
            modelName(m), game::has(kLawVehicle) ? int(vh::invoke<uint64_t>(kLawVehicle, v) & 0xFF) : -1,
            game::has(kVehicleClass) ? int(vh::invoke<uint64_t>(kVehicleClass, v) & 0xFF) : -1, game::sirenOn(v) ? 1 : 0,
            int(l.extra.size()));
  for (Look& s : g_saved)
    if (s.code == dept && s.model == m && sorted(s.parts) == mine)
    {
      // The same car learned before the full part list was kept: it gets its other parts now.
      if (l.extra.size() > s.extra.size())
      {
        s.extra = l.extra;
        core::log("fleet: a saved %s for %s got its other %d part(s) (light bar, sirens)", modelName(m), dept.c_str(),
                  int(l.extra.size()));
        return true;
      }
      return false;
    }
  g_savedCleared.erase(std::remove(g_savedCleared.begin(), g_savedCleared.end(), dept), g_savedCleared.end());
  g_saved.push_back(l);
  core::log("fleet: learned a real %s for %s: %s", modelName(m), dept.c_str(), lookText(l).c_str());
  return true;
}

bool hasFullLook(const std::string& dept)
{
  for (const Look& s : g_saved)
    if (s.code == dept && !s.extra.empty())
      return true;
  return false;
}

int savedCount(const std::string& dept)
{
  int n = 0;
  for (const Look& l : g_saved)
    n += l.code == dept;
  return n;
}

const Look* savedAt(const std::string& dept, int i)
{
  for (const Look& l : g_saved)
    if (l.code == dept && i-- == 0)
      return &l;
  return nullptr;
}

std::string savedName(const std::string& dept, int i)
{
  const Look* l = savedAt(dept, i);
  return l ? modelName(l->model) : std::string();
}

void labShowSaved(const std::string& dept, int i)
{
  const Look* l = savedAt(dept, i);
  if (!l)
    return;
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your vehicle to see the cars.");
  // Built as the units are from it: its parts put on by the same steps (a preset of the model's and only the slot parts,
  // as it was, showed another car).
  const Look look = readyLook(*l);
  makeRoom();
  Model m{};
  for (const Model& c : choices())
    if (c.key == look.model)
      m = c;
  if (!m.key || !game::loadModel(m.key, 4000))
    return core::notify("That car could not be made here.");
  const Vector3 at = game::offset(game::me(), 0.f, 7.f, 0.5f);
  Vehicle car;
  const bool made = game::createVehicle(m.key, at, game::heading(game::me()) + 90.f, &car);
  game::releaseModel(m.key);
  if (!made)
    return core::notify("That car could not be made here.");
  g_preview = car;
  g_ours.push_back(car);
  game::keep(car);
  keyless(car);
  core::log("fleet: showing saved car %d of %s (%d parts, %d others)", i + 1, dept.c_str(), int(look.parts.size()),
            int(look.extra.size()));
  dressOld(car, m, &look, dept, "");
  elights::watch(car);
  lightsOnly(car);
}

void labDeleteSaved(const std::string& dept, int i)
{
  const Look* l = savedAt(dept, i);
  if (!l)
    return;
  g_saved.erase(g_saved.begin() + (l - g_saved.data()));
  if (savedCount(dept) == 0)
    g_savedCleared.push_back(dept);
  clearPreview();
}

void clearPreview()
{
  if (game::exists(g_preview))
  {
    if (yours(g_preview))
      game::release(g_preview); // you took it: it's a car of the world's now
    else if (game::inSight(g_preview))
    {
      game::release(g_preview);
      g_oldPreviews.push_back(g_preview);
    }
    else
      game::removeVehicle(g_preview);
  }
  g_preview = Vehicle{};
}

void reload()
{
  g_wholePresets = g_useBuilder = g_keepRolling = -1;
  elights::reload();
  mimic::reload();
}

void clear()
{
  auto drop = [](Ped p) {
    if (!game::exists(p))
      return;
    game::unclaim(p);
    game::removePed(p);
  };
  for (HiddenBuild& h : g_hidden)
  {
    if (game::exists(h.v) && game::myVehicle() == h.v)
    {
      reveal(h); // you're in it
      continue;
    }
    for (const Ped& p : h.crew)
      if (p == game::me())
        ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
      else
        drop(p);
    game::removeVehicle(h.v);
  }
  g_hidden.clear();
  for (const Ped& p : g_jobPeople)
    drop(p);
  for (Vehicle& v : g_jobCars)
    if (game::exists(v) && game::myVehicle() == v)
      game::release(v); // you're in it
    else
      game::removeVehicle(v);
  g_jobPeople.clear();
  g_jobCars.clear();
  clearPreview();
}

void preview(const std::string& code, const std::string& uniform, bool sheriff)
{
  if (game::inVehicle(game::me()))
    return core::notify("Get out of your vehicle to see a preview.");
  makeRoom();
  // Each preview the agency's next model (all of them in turn), else the first car it would get.
  std::vector<Model> m = agencyKnown(code) ? agencyModels(code) : forDepartment(code, uniform, sheriff);
  if (m.empty())
    return;
  static int s_next = 0;
  const Model pick = m[size_t(s_next++) % m.size()];
  const Vector3 at = game::offset(game::me(), 0.f, 7.f, 0.f);
  g_preview = spawnVehicle({pick}, at, game::heading(game::me()) + 90.f, code, uniform);
  if (game::exists(g_preview))
  {
    game::keep(g_preview);
    lightsOnly(g_preview);
    core::notify("Preview: %s (%d of %d). Show it again for the next one; it goes once you walk away from it.", pick.name,
                 (s_next - 1) % int(m.size()) + 1, int(m.size()));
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

Model towTruck()
{
  return {game::modelKey("towtruck"),
          {0xC9BD063Cu, 0x7CA87402u, 0x689467FEu, 0xA2B88B4Du, 0x0BC580F5u, 0x61F6022Au, 0xACB622E5u, 0x938581E5u,
           0x13391A09u, 0x41E1775Du, 0xA2D2ECC9u, 0xFFBA5E01u, 0x471963A4u},
          "Yankee (tow truck)"};
}

Model ambulance()
{
  return {game::modelKey("ambulance"), {}, "Ambulance"};
}

Model helicopter()
{
  return {game::modelKey("polmav"), {}, "Police Maverick"};
}

bool agencyKnown(const std::string& dept)
{
  for (const AgencyCar& a : kAgencyCars)
    if (dept == a.dept)
      return true;
  return false;
}

namespace
{
// A point on screen (in front of the camera, inside the frame).
bool onScreen(Vector3 at)
{
  float sx = 0, sy = 0;
  return game::screenPos(game::vec(at.x, at.y, at.z + 1.f), &sx, &sy) && sx > 0.f && sx < 1.f && sy > 0.f && sy < 1.f;
}

// awaySpot's search. Passes: out of sight at minAway, out of sight at two thirds of it, then (unless unseenOnly)
// the same two in sight. A spot in view is only taken when there's no unseen one at any distance allowed.
bool findAway(Vector3 around, float nearD, float farD, float minAway, bool unseenOnly, Vector3* out, float* heading)
{
  const Vector3 me = game::pos(game::me());
  const std::vector<Vehicle> cars = game::nearbyVehicles(farD + 60.f, 48);
  const float start = core::randFloat(0.f, 360.f);
  const float dists[] = {(nearD + farD) * 0.5f, nearD, farD, nearD + (farD - nearD) * 0.25f};
  for (int pass = 0; pass < (unseenOnly ? 2 : 4); ++pass)
  {
    const float minD = pass % 2 == 0 ? minAway : minAway * 0.66f;
    const bool unseen = pass < 2;
    for (float dist : dists)
      for (int k = 0; k < 12; ++k)
      {
        const float a = (start + 30.f * float(k)) * 0.0174533f;
        const Vector3 probe = game::vec(around.x - std::sin(a) * dist, around.y + std::cos(a) * dist, around.z);
        Vector3 at;
        float h = 0.f;
        if (!roadAt(probe, &at, &h) || (at.x == 0.f && at.y == 0.f))
          continue;
        if (game::dist2d(at, around) < minD || game::dist2d(at, me) < minD)
          continue;
        if (unseen && onScreen(at))
          continue; // in view: one out of sight first, at every distance allowed
        if (std::any_of(cars.begin(), cars.end(), [&](const Vehicle& v) { return game::dist(game::pos(v), at) < 7.f; }))
          continue;
        const float r = h * 0.0174533f;
        if (-std::sin(r) * (around.x - at.x) + std::cos(r) * (around.y - at.y) < 0.f)
          h = std::fmod(h + 180.f, 360.f);
        *out = at;
        *heading = h;
        return true;
      }
  }
  return false;
}
} // namespace

bool awaySpot(Vector3 around, float nearD, float farD, float minAway, Vector3* out, float* heading)
{
  return findAway(around, nearD, farD, minAway, false, out, heading);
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
    *heading = game::headingFromGame(h[0]);
    // A unit coming in is turned to face where it's going: put down facing away, it drives off looking for a
    // place to turn round (on a divided road that can be a long way) and never gets closer.
    if (distance >= 50.f)
    {
      const float r = game::headingFromGame(h[0]) * 0.0174533f;
      if (-std::sin(r) * (around.x - at.x) + std::cos(r) * (around.y - at.y) < 0.f)
        *heading = std::fmod(game::headingFromGame(h[0]) + 180.f, 360.f);
    }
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
    *heading = game::headingFromGame(h[0]);
  return true;
}

// On the ground: the height of the ground just under a point (GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD, VISE; the plain
// GET_GROUND_Z_FOR_3D_COORD isn't in this build), kept only if it's near the height given (not a roof or a cave).
bool groundBelow(Vector3 from, float* out)
{
  constexpr uint64_t kGroundZ = 0x9CE61954D5D63565ull;
  alignas(16) float z[4] = {0, 0, 0, 0};
  alignas(16) float n[4] = {0, 0, 0, 0};
  if (!game::has(kGroundZ) ||
      !MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(from, Any(reinterpret_cast<uintptr_t>(z)), Any(reinterpret_cast<uintptr_t>(n))) ||
      z[0] == 0.f)
    return false;
  *out = z[0];
  return true;
}

Vector3 onGround(Vector3 at)
{
  constexpr uint64_t kGroundZ = 0x9CE61954D5D63565ull;
  if (!game::has(kGroundZ))
    return at;
  alignas(16) float z[4] = {0, 0, 0, 0};
  alignas(16) float n[4] = {0, 0, 0, 0};
  if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(game::vec(at.x, at.y, at.z + 1.5f), Any(reinterpret_cast<uintptr_t>(z)),
                                                 Any(reinterpret_cast<uintptr_t>(n))) &&
      z[0] != 0.f && std::fabs(z[0] - at.z) < 2.5f)
    at.z = z[0];
  return at;
}

bool footSpot(Vector3 around, Vector3* out)
{
  constexpr uint64_t kSafeCoord = 0x75BE663549E37178ull, kSideOfRoad = 0x737FF61BE90B904Eull;
  alignas(16) float o[4] = {0, 0, 0, 0};
  if (game::has(kSafeCoord) &&
      PATHFIND::GET_SAFE_COORD_FOR_PED(around, TRUE, Any(reinterpret_cast<uintptr_t>(o)), 16) && o[2] != 0.f &&
      game::dist2d(game::vec(o[0], o[1], 0.f), around) < 60.f)
  {
    *out = onGround(game::vec(o[0], o[1], o[2]));
    return true;
  }
  if (game::has(kSideOfRoad) && PATHFIND::GET_POSITION_BY_SIDE_OF_ROAD(around, -1, Any(reinterpret_cast<uintptr_t>(o))) &&
      o[2] != 0.f && game::dist2d(game::vec(o[0], o[1], 0.f), around) < 60.f)
  {
    *out = onGround(game::vec(o[0], o[1], o[2]));
    return true;
  }
  return false;
}

// A place on foot 15-30 m behind you (or round a corner) that isn't on screen: a partner put there walks up
// rather than appearing at your side. FALSE when none of a few tries is out of view.
bool hiddenSpot(Vector3* out)
{
  const Ped self = game::me();
  for (int k = 0; k < 10; ++k)
  {
    const float side = core::randFloat(-1.f, 1.f) * 14.f, back = -core::randFloat(15.f, 30.f);
    Vector3 spot;
    if (!footSpot(game::offset(self, side, back, 0.f), &spot))
      continue;
    float sx = 0, sy = 0;
    const bool seen = game::screenPos(game::vec(spot.x, spot.y, spot.z + 1.f), &sx, &sy) && sx > 0.f && sx < 1.f &&
                      sy > 0.f && sy < 1.f;
    if (!seen && game::dist2d(spot, game::pos(self)) > 10.f)
    {
      *out = spot;
      return true;
    }
  }
  return false;
}

bool onHighway(Vector3 node)
{
  // The road's own speed limit (each road node carries one: _GET_ROAD_NODE_SPEED_LIMIT, VISE): 55 mph and up is a
  // highway. (A "safe spot for a person within 25 m" test was used before: the game only answers it near you, so
  // calls set farther away were all taken for highways and none came.)
  constexpr uint64_t kNodeId = 0x58088992BEEB1557ull;   // GET_NTH_CLOSEST_VEHICLE_NODE_ID_WITH_HEADING
  constexpr uint64_t kNodeLimit = 0x59394921903842F9ull; // _GET_ROAD_NODE_SPEED_LIMIT(node, in mph)
  if (!game::has(kNodeId) || !game::has(kNodeLimit))
    return false;
  alignas(16) float heading[4] = {};
  alignas(16) int32_t lanes[4] = {};
  const int32_t id = int32_t(vh::invoke<uint64_t>(kNodeId, node, int32_t(1), reinterpret_cast<Any>(heading),
                                                   reinterpret_cast<Any>(lanes), int32_t(1), 3.f, FALSE));
  if (id == 0 || id == -1)
    return false;
  const float ms = vh::invoke<float>(kNodeLimit, id, FALSE);
  const bool highway = ms >= 24.5f && ms < 80.f;
  static int s_logged = 0;
  if (s_logged < 12)
  {
    ++s_logged;
    core::log("road node %.0f, %.0f: limit %.0f mph, %d lane(s)%s", node.x, node.y, ms * 2.237f, lanes[0],
              highway ? ": a highway" : "");
  }
  return highway;
}

bool roadNode(Vector3 at, safespot::Node* out)
{
  constexpr uint64_t kNodeId = 0x58088992BEEB1557ull, kNodeLimit = 0x59394921903842F9ull, kNodeProps = 0x578EFCBCA05A775Eull;
  Vector3 node;
  float h = 0.f;
  if (!roadAt(at, &node, &h))
    return false;
  *out = {};
  out->x = node.x, out->y = node.y, out->z = node.z, out->h = h;
  if (game::has(kNodeProps))
  {
    alignas(16) int32_t density[4] = {}, flags[4] = {};
    if (PATHFIND::GET_VEHICLE_NODE_PROPERTIES(node, Any(reinterpret_cast<uintptr_t>(density)), Any(reinterpret_cast<uintptr_t>(flags))))
      out->density = density[0], out->flags = unsigned(flags[0]);
  }
  if (game::has(kNodeId) && game::has(kNodeLimit))
  {
    alignas(16) float heading[4] = {};
    alignas(16) int32_t lanes[4] = {};
    const int32_t id = int32_t(vh::invoke<uint64_t>(kNodeId, node, int32_t(1), reinterpret_cast<Any>(heading),
                                                     reinterpret_cast<Any>(lanes), int32_t(1), 3.f, FALSE));
    if (id != 0 && id != -1)
    {
      const float ms = vh::invoke<float>(kNodeLimit, id, FALSE);
      if (ms > 1.f && ms < 80.f)
        out->mph = ms * 2.237f;
    }
  }
  return true;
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
  const float a = game::headingFromGame(h[0]) * 0.0174533f;
  *out = game::vec(node.x + std::cos(a) * 3.5f, node.y + std::sin(a) * 3.5f, node.z);
  return true;
}

void bringClose(const Vehicle& v, Vector3 around)
{
  if (!game::exists(v) || building(v))
    return; // still taking its parts (held where it was made): moved once it's whole
  Vector3 at;
  float h = game::heading(game::me());
  // A road out of your sight 40-80 m off, facing the scene, so it drives the last stretch in: popping up at the curb
  // beside you was seen. Then 80-140 m, still unseen. The curb only when no road is out of sight.
  const char* where = "out of sight";
  if (!findAway(around, 40.f, 80.f, 35.f, true, &at, &h) && !findAway(around, 80.f, 140.f, 50.f, true, &at, &h))
  {
    where = "in sight (nowhere out of sight)";
    // Along the road at the curb (it had your heading, across the road as often as not), and not onto another car.
    Vector3 node;
    const std::vector<Vehicle> cars = game::nearbyVehicles(120.f, 48);
    const Vehicle mine = game::myVehicle();
    auto taken = [&](Vector3 p) {
      return (game::exists(mine) && mine != v && game::dist(game::pos(mine), p) < 5.f) ||
             std::any_of(cars.begin(), cars.end(), [&](const Vehicle& c) { return c != v && game::dist(game::pos(c), p) < 5.f; });
    };
    const bool curb = curbNear(around, &at) && roadAt(around, &node, &h) && !taken(at);
    if (!curb && !roadNear(around, 30.f, &at, &h))
    {
      h = game::heading(game::me());
      const Vector3 behind = game::offset(game::me(), 0.f, -30.f, 0.f);
      at = game::vec(behind.x, behind.y, around.z);
    }
  }
  game::teleport(v, game::vec(at.x, at.y, at.z + 0.5f));
  game::setHeading(v, h);
  core::log("fleet: a unit that couldn't get through was brought %.0f m from the scene, %s", game::dist2d(at, around),
            where);
}

namespace
{
// A car dressed the older way: the model's police preset (or none, for a full copy of a real car), then the look's
// parts slot by slot once the preset is on.
void dressOld(const Vehicle& car, const Model& m, const Look* pick, const std::string& presetKey,
              const std::string& uniform)
{
  bool waitForPreset = false;
  size_t firstPreset = 0;
  // A car learned with the real car's full part list is built on the model's own kit, no preset: the police preset
  // switches the car to the police kit, and on that kit the real car's white paint is refused (the car stayed
  // black). Its police parts (light bar, sirens, livery) go on with the game's own add, which has no kit check:
  // Kerosene's test, a plain car given a police car's parts this way became the police car, siren included.
  const bool fullCopy = pick && !pick->extra.empty();
  if (fullCopy)
  {
    core::log("fleet: %s on its own kit, no preset (a full copy of the real car)", m.name);
    PendingLook pl{car, pick->parts, pick->extra, {}, core::now(), core::now() + 6.0, core::now() + 0.3};
    pl.model = m.key;
    pl.appliedAt = core::now() - 10.0; // no preset to wait for
    g_pending.push_back(pl);
  }
  else if (!m.presets.empty())
  {
    // The preset known to bring a light bar for this model, else the department's.
    firstPreset = std::hash<std::string>{}(presetKey) % m.presets.size();
    const uint32_t bar = barPresetOf(m.key);
    for (size_t k = 0; k < m.presets.size(); ++k)
      if (bar && m.presets[k] == bar)
        firstPreset = k;
    // A game recipe's own base preset (the one with nothing left over that its department doesn't have).
    const uint32_t preset = pick && pick->preset ? pick->preset : m.presets[firstPreset];
    const bool applied = game::applyPreset(car, preset);
    bool known = false;
    for (auto& lp : g_lastPreset)
      if (lp.first == presetKey)
        lp.second = preset, known = true;
    if (!known)
      g_lastPreset.push_back({presetKey, preset});
    core::log("fleet: %s with preset %08X (%s)", m.name, preset, applied ? "applied" : "preset native missing");
    waitForPreset = applied;
  }
  else
    core::log("fleet: %s", m.name);
  // A car you saved (or LPDFR learned): it leaves with the department's preset on (its livery and light bar),
  // and the saved parts go on only once the game has finished putting the preset on (that takes a few
  // seconds, part by part; fitted any sooner, the preset's late parts wiped them).
  if (fullCopy)
  {
  }
  // The light bar hunt is for police cars only: an ambulance or the tow truck keeps the preset it was given
  // (trying their other presets for a light bar turned the tow truck into a box truck).
  else if (waitForPreset && (pick || (presetKey != "EMS" && presetKey != "Tow_Truck" && presetKey != "Tow_Flatbed")))
  {
    // Checked once the preset is on: a light bar, or the next preset; then the saved look (if any).
    PendingLook pl{car, pick ? pick->parts : std::vector<std::pair<uint32_t, uint32_t>>{}, {}, {}, core::now(),
                   core::now() + 6.0, core::now() + 0.3};
    pl.model = m.key;
    if (pick)
      pl.extra = pick->extra;
    // A game recipe brings its own light set after the preset: no hunting other presets for a light bar (that
    // would trade the recipe's base for another department's paint and parts).
    pl.presets = pick && pick->preset ? std::vector<uint32_t>{} : m.presets;
    pl.first = firstPreset;
    pl.tried = 1;
    pl.appliedAt = core::now();
    g_pending.push_back(pl);
    if (pick)
      core::log("fleet: %s will be rebuilt as a car saved for %s once its preset is on", m.name, presetKey.c_str());
  }
  else if (pick)
  {
    fitLook(car, pick->parts);
    g_verify.push_back({car, pick->parts, core::now() + 1.0, 6, {}});
    core::log("fleet: %s rebuilt as a car saved for %s", m.name, presetKey.c_str());
  }
  else if (const Look* look = lookFor("uniform_" + uniform, m.key))
  {
    fitLook(car, look->parts);
    core::log("fleet: fitted the look of the %s officers' %s", uniform.c_str(), m.name);
  }
}

// An undercover car the game didn't take the whole list of: its parts one by one on the model's own kit, as a full copy
// of a real car is built. Never the model's police presets: those are marked cars.
void dressPlain(const Vehicle& car, const Model& m, const Look& look)
{
  Look l = look;
  l.extra.swap(l.whole);
  l.whole.clear();
  l = readyLook(l);
  dressOld(car, m, &l, "", "");
}

// A whole part list (a game recipe's, an undercover car's) goes on as one preset of LPDFR's own: the game switches the
// car to the police spec, takes off every part the list doesn't have (the stickers and trim it rolled when it made the
// car among them) and adds the rest itself, as it does with a preset of its own. upkeep looks at the car a moment later
// and dresses it the older way if the game didn't take the list. FALSE: no such list, or the game made no preset of it.
bool dressPreset(const Vehicle& car, const Model& m, const Look& look, const std::string& dept, const std::string& uniform)
{
  if (!look.spec || look.whole.empty())
    return false;
  const uint32_t own = game::makePreset(look.spec, look.whole);
  if (!own)
    return false;
  game::applyPreset(car, own);
  // The preset changed the car's spec, and the game closes every slot again when it does: the paint slots among
  // them, opened by the paint type parts the car already had. Those parts stay on and are never fitted again, so
  // the slots stayed closed and the game dropped the preset's paint (the car came out black). Every slot the
  // list's own parts open is opened again here, before the game's next part update puts the list on.
  std::string slots;
  const int reopened = vparts::openSlots(car, look.whole, &slots);
  core::log("fleet: %s for %s as one preset of the game's own records (spec %08X, %d parts, number %08X); %s%s",
            m.name, dept.c_str(), look.spec, int(look.whole.size()), own,
            reopened < 0    ? "its closed slots can't be read yet (they are when the car is looked at)"
            : reopened == 0 ? "no slot its parts open was closed"
                            : core::fmt("%d slot(s) its parts open were closed by the change of spec and are open again:",
                                        reopened)
                                  .c_str(),
            slots.c_str());
  g_whole.push_back({car, m, look, dept, uniform, core::now() + 1.0, own});
  return true;
}

// A whole part list onto a car, the way lpdfr.ini's whole_car_presets says: 0 part by part (PartsBuild has why; the
// preset is there if a car doesn't come out right), 1 as a preset, 2 the older way. FALSE: the older way it is.
bool dressWhole(const Vehicle& car, const Model& m, const Look& look, const std::string& dept, const std::string& uniform,
                Dress how = Dress::AsSet)
{
  if (g_wholePresets < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_wholePresets = std::max(0, std::min(2, ini.geti("whole_car_presets", 0)));
  }
  if (how == Dress::AsSet)
    how = g_wholePresets == 1 ? Dress::Preset : g_wholePresets == 2 ? Dress::Slots : Dress::Parts;
  if (how == Dress::Preset)
    return dressPreset(car, m, look, dept, uniform);
  if (how != Dress::Parts || look.whole.empty())
    return false;
  PartsBuild b;
  b.v = car, b.model = m, b.look = look, b.dept = dept, b.uniform = uniform;
  b.at = core::now() + 0.1;
  g_byParts.push_back(b);
  vparts::ready(); // (asks for the game's parts to be looked up, if they aren't yet)
  core::log("fleet: %s for %s part by part (%d parts, %d car(s) before it)", m.name, dept.c_str(), int(look.whole.size()),
            int(g_byParts.size()) - 1);
  return true;
}

std::vector<Vehicle> g_undercover; // the undercover cars made
} // namespace

std::vector<uint32_t> buildList(int under, const std::string& dept, uint64_t model)
{
  if (under >= 0)
  {
    const UndercoverCar& u = kUndercoverCars[std::min(careerrules::kUndercover - 1, under)];
    return {u.parts, u.parts + u.count};
  }
  for (const Look& l : g_saved)
    if (l.code == dept && l.model == model)
      return {};
  for (const AgencyRecipe& r : kAgencyRecipes)
    if (r.whole > 0 && dept == r.dept && game::modelKey(r.model) == model)
      return {r.parts, r.parts + r.whole};
  return {};
}

const char* undercoverName(int i)
{
  return kUndercoverCars[std::max(0, std::min(careerrules::kUndercover - 1, i))].name;
}

std::vector<std::string> undercoverPaints()
{
  std::vector<std::string> out;
  for (const UndercoverPaint& p : kUndercoverPaints)
    out.push_back(p.name);
  return out;
}

bool undercover(const Vehicle& v)
{
  return game::exists(v) && std::find(g_undercover.begin(), g_undercover.end(), v) != g_undercover.end();
}

uint64_t undercoverModel(int i)
{
  return game::modelKey(kUndercoverCars[std::max(0, std::min(careerrules::kUndercover - 1, i))].model);
}

Vehicle spawnUndercover(int i, int paint, Vector3 at, float heading)
{
  const UndercoverCar& u = kUndercoverCars[std::max(0, std::min(careerrules::kUndercover - 1, i))];
  const UndercoverPaint& c = kUndercoverPaints[std::max(0, std::min(int(std::size(kUndercoverPaints)) - 1, paint))];
  const Model m{game::modelKey(u.model), {}, u.name};
  Vehicle car;
  if (!game::loadModel(m.key, 4000))
  {
    core::log("fleet: undercover %s: its model didn't load in 4 s", u.name);
    return car;
  }
  // The game can refuse a car for a moment although its model is there (seen once with the Buffalo, right after going on
  // duty): asked again for up to 2 s before you get a marked one instead.
  bool made = false;
  int tries = 0;
  while (!made && tries < 8)
  {
    if (tries++ > 0)
      game::waitFrame(250);
    if (car.valid() && game::exists(car)) // it was made after all, only not there yet in that frame: never a second one
    {
      game::show(car);
      VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(car, FALSE, 0, FALSE);
      made = true;
      break;
    }
    made = game::createVehicle(m.key, game::vec(at.x, at.y, at.z + 0.5f), heading, &car);
  }
  if (tries > 1)
    core::log("fleet: undercover %s: %s after %d tries", u.name, made ? "made" : "the game refused it", tries);
  game::releaseModel(m.key);
  if (!made)
    return Vehicle{};
  keyless(car);
  g_ours.push_back(car);
  if (onBuilder())
    g_jobCars.push_back(car);
  keepRolling(car);
  g_undercover.erase(std::remove_if(g_undercover.begin(), g_undercover.end(), [](const Vehicle& v) { return !game::exists(v); }),
                     g_undercover.end());
  g_undercover.push_back(car);
  Look look;
  look.model = m.key;
  look.spec = u.spec;
  look.whole.assign(u.parts, u.parts + u.count);
  look.whole.insert(look.whole.end(), std::begin(c.parts), std::end(c.parts));
  look.plain = true;
  core::log("fleet: undercover %s, %s (%d parts)", u.name, c.name, int(look.whole.size()));
  if (!dressWhole(car, m, look, "undercover", ""))
    dressPlain(car, m, look);
  elights::watch(car);
  return car;
}

Vehicle spawnVehicle(const std::vector<Model>& models, Vector3 at, float heading, const std::string& presetKey,
                     const std::string& uniform, Dress how)
{
  Vehicle car;
  for (const Model& m : models)
  {
    if (!m.key || !game::loadModel(m.key, 4000))
      continue;
    const bool made = game::createVehicle(m.key, game::vec(at.x, at.y, at.z + 0.5f), heading, &car);
    game::releaseModel(m.key);
    if (made)
      keyless(car);
    if (!made)
      continue;
    g_ours.push_back(car);
    if (onBuilder())
      g_jobCars.push_back(car);
    keepRolling(car);
    // A car you saved (or LPDFR learned from a real one) for this department: rebuilt exactly, with no random
    // preset first (the game puts a preset's parts on over several frames, after ours, and they'd mix).
    std::vector<const Look*> mine;
    for (const Look& l : g_saved)
      if (!presetKey.empty() && l.code == presetKey && l.model == m.key)
        mine.push_back(&l);
    // Nothing saved for it: the agency's own build of this model, from the game's police configurations.
    const bool agencyBuild = mine.empty() && !presetKey.empty();
    if (agencyBuild)
      mine = agencyLooks(presetKey, m.key);
    const bool skipSaved = std::find(g_skipSaved.begin(), g_skipSaved.end(), m.key) != g_skipSaved.end();
    // Cars learned with the real car's full part list (light bar and sirens) first: a look without it can't
    // build a working police car.
    {
      std::vector<const Look*> full;
      for (const Look* l : mine)
        if (!l->extra.empty())
          full.push_back(l);
      if (!full.empty())
        mine.swap(full);
    }
    static uint32_t s_roll = uint32_t(GetTickCount());
    s_roll = s_roll * 1664525u + 1013904223u;
    const size_t pickIndex = mine.empty() ? 0 : size_t(s_roll >> 8) % mine.size();
    const Look* pick = mine.empty() || skipSaved ? nullptr : mine[pickIndex];
    // Built from a copy with its paint in the paint slots (a look kept from before, or one read while the game
    // couldn't say a part's slot, may still have it among the other parts).
    Look built;
    if (pick)
    {
      built = readyLook(*pick);
      pick = &built;
    }
    if (pick)
      core::log("fleet: built from %s %d of %d for %s (%d parts, %d others)",
                agencyBuild ? "the agency's own build" : "saved car", int(pickIndex) + 1, int(mine.size()),
                presetKey.c_str(), int(pick->parts.size()), int(pick->extra.size()));
    if (how == Dress::None)
    {
      core::log("fleet: %s left as the game made it", m.name);
      return car;
    }
    // A game recipe's whole car.
    if (!agencyBuild || !pick || !dressWhole(car, m, *pick, presetKey, uniform, how))
    {
      if (agencyBuild && pick && !pick->whole.empty())
        core::log("fleet: %s's part list isn't put on as one (spec %08X): the model's preset and its slots", m.name,
                  pick->spec);
      dressOld(car, m, pick, presetKey, uniform);
    }
    // The parts the car already had aren't in its light table after the preset (the chassis: headlights, brake
    // lights, indicators): elights looks at the car while its parts settle and has the game register them again.
    elights::watch(car);
    noteLivery(liveryOf(car));
    return car;
  }
  return Vehicle{};
}

uint32_t partOn(const Vehicle& v, uint32_t slot)
{
  return game::exists(v) ? partIn(v, slot) : 0u;
}

bool fitPart(const Vehicle& v, uint32_t part, bool hard)
{
  if (!game::exists(v))
    return false;
  if (hard && vparts::ready() && vparts::add(v, part))
    return true;
  if (!game::has(kAddModItem))
    return false;
  fitItem(v, part);
  return true;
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
    if (!made)
      continue;
    if (onBuilder())
      g_jobPeople.push_back(p);
    return p;
  }
  return Ped{};
}

bool Drive::steer(const Ped& driver, const Vehicle& v, Vector3 goal, float speed, int how, float stopRange, double now)
{
  const bool first = at < 0;
  if (first || game::speed(v) > 1.f)
    movingAt = now;
  const double age = now - at;
  // (Slower at once; faster only after a while, or a car near the edge of two speeds is told again and again.)
  const bool due = first || game::dist2d(goal, to) > 6.f || how != style || speed < cruise - 0.5f ||
                   (speed > cruise + 0.5f && age > 15.0) || (now - movingAt > 5.0 && age > 6.0);
  if (!due || !game::driveTo(driver, v, goal, speed, how, stopRange))
    return false;
  to = goal, cruise = speed, style = how, at = now;
  return true;
}

namespace
{
// A car that stopped dead, looked at frame by frame for a second and a bit: a car that is braked loses speed over
// many frames, one that is reset loses it in one, one that is held in place doesn't move at all.
struct Burst
{
  Vehicle v;
  std::string who, text;
  Vector3 at{};
  double from = 0, last = 0;
  int waiting = 0, unloaded = 0, frames = 0, drops = 0;
  float speed = 0.f;
};
Burst g_burst;
int g_bursts = 0;

// ---- Kept rolling ----
struct Roller
{
  Vehicle v;
  std::string who;
  rolling::State s;
  Vector3 at{}, way{};
  bool real = false;       // told to keep the real physics, not the cheap far-away one
  bool pushed = false;     // its speed was given back this frame (for the frame by frame line)
  bool countOnly = false;  // the drive test: its speed isn't given back, only how often it was gone is counted
  int gone = 0;
  int said = 0;
  double saidAt = -100;
};
std::vector<Roller> g_rollers;

Roller* rollerOf(const Vehicle& v)
{
  for (Roller& r : g_rollers)
    if (r.v == v)
      return &r;
  return nullptr;
}

// Somebody or something right in front of it: it stopped for them, whatever stopped it.
bool inFrontOf(const Vehicle& car, Vector3 at, Vector3 way)
{
  const float half = game::halfLength(car, 2.5f);
  auto close = [&](Vector3 p, float room, float width) {
    const float x = p.x - at.x, y = p.y - at.y;
    const float ahead = x * way.x + y * way.y, side = std::fabs(x * way.y - y * way.x);
    return ahead > 0.f && ahead < half + room && side < width && std::fabs(p.z - at.z) < 3.f;
  };
  const float reach = game::distTo(car) + 15.f;
  for (const Vehicle& o : game::nearbyVehicles(reach, 160))
    if (o != car && close(game::pos(o), game::halfLength(o, 2.5f) + 1.f, 2.f))
      return true;
  const Vehicle mine = game::myVehicle();
  if (game::exists(mine) && mine != car && close(game::pos(mine), game::halfLength(mine, 2.5f) + 1.f, 2.f))
    return true;
  for (const Ped& p : game::nearbyPeds(reach, 160))
    if (!game::inVehicle(p) && close(game::pos(p), 1.5f, 1.4f))
      return true;
  return !game::inVehicle(game::me()) && close(game::pos(game::me()), 1.5f, 1.4f);
}

void rollTick(double now)
{
  constexpr uint64_t kInput = 0x2FB102F52A8CC950ull, kHalted = 0xFC25F193BFBAD843ull, kBody = 0x81CC3E91BDEEC47Aull,
                     kForward = 0x60ED09180606D50Bull, kVelocity = 0x91692E90E3664484ull, kNoCheap = 0x2646BDFDE8E92878ull;
  if (g_rollers.empty())
    return;
  if (g_keepRolling < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_keepRolling = ini.geti("units_keep_rolling", 1) != 0 ? 1 : 0;
  }
  g_rollers.erase(std::remove_if(g_rollers.begin(), g_rollers.end(), [](const Roller& r) { return !game::exists(r.v); }),
                  g_rollers.end());
  if (!game::has(kForward))
    return;
  static int s_said = 0;
  for (Roller& r : g_rollers)
  {
    if (!g_keepRolling && !r.countOnly)
      continue;
    r.pushed = false;
    const Ped driver = game::driverOf(r.v);
    if (!game::exists(driver) || driver == game::me() || game::isPlayer(driver) || game::dead(driver) || held(r.v) ||
        game::halting(r.v))
    {
      r.s.on = false;
      r.s.asked = 0.f;
      continue;
    }
    // SET_DISABLE_SUPERDUMMY(vehicle, true): in the executable it sets one flag on the car and nothing else. Far away
    // the game drives cars with a cheaper physics; units on their way keep the real one, within 200 m of you (further
    // out the ground under them may not be loaded: there it's the game's choice again).
    const Vector3 at = game::pos(r.v), tip = game::offset(r.v, 0.f, 1.f, 0.f);
    const float away = game::distTo(r.v);
    if (r.real ? away > 260.f : away < 200.f)
    {
      r.real = !r.real;
      if (game::has(kNoCheap))
        VEHICLE::SET_DISABLE_SUPERDUMMY(r.v, r.real ? TRUE : FALSE);
    }
    rolling::Frame f;
    f.t = now;
    f.speed = game::speed(r.v);
    f.ahead = r.s.on ? (at.x - r.at.x) * r.way.x + (at.y - r.at.y) * r.way.y + (at.z - r.at.z) * r.way.z : 0.f;
    f.health = game::has(kBody) ? VEHICLE::GET_VEHICLE_BODY_HEALTH(r.v) : 1000.f;
    if (f.speed > 1.f && game::has(kInput))
    {
      alignas(16) float out[4] = {};
      if (vh::invoke<uint64_t>(kInput, r.v, uint64_t(0x0E83633Cu), reinterpret_cast<Any>(out)) & 0xFF)
        f.brake = out[0];
    }
    r.at = at;
    r.way = game::vec(tip.x - at.x, tip.y - at.y, tip.z - at.z);
    const int gaveUp = r.s.failed;
    const float speed = rolling::look(r.s, f);
    if (r.s.failed != gaveUp && s_said < 60)
    {
      ++s_said;
      core::log("kept rolling: %s doesn't take its speed back, left alone for 2 s", r.who.empty() ? "a unit" : r.who.c_str());
    }
    if (speed <= 0.f)
      continue;
    if ((game::has(kHalted) && (vh::invoke<uint64_t>(kHalted, r.v) & 0xFF) != 0) || inFrontOf(r.v, at, r.way))
    {
      rolling::leave(r.s);
      continue;
    }
    if (r.countOnly)
    {
      ++r.gone;
      rolling::leave(r.s);
      continue;
    }
    if (r.s.other && game::has(kVelocity))
      ENTITY::SET_ENTITY_VELOCITY(r.v, game::vec(r.way.x * speed, r.way.y * speed, r.way.z * speed));
    else
      VEHICLE::SET_VEHICLE_FORWARD_SPEED(r.v, speed, FALSE);
    rolling::given(r.s, speed);
    r.pushed = true;
    if (s_said < 60 && (r.said == 0 || now - r.saidAt > 8.0))
    {
      ++s_said, ++r.said;
      r.saidAt = now;
      core::log("kept rolling: %s lost all its speed in one frame (%.0f km/h, %.0f m from you, brake %.1f): given back; "
                "%d time(s) so far, %d kept it",
                r.who.empty() ? "a unit" : r.who.c_str(), speed * 3.6f, game::distTo(r.v), r.s.last.brake, r.s.lost, r.s.back);
    }
  }
}

void burstTick(double now)
{
  constexpr uint64_t kWaiting = 0x23CEEE22A1E33D17ull, kLoaded = 0xAD4630A3414E9FF6ull;
  Burst& b = g_burst;
  if (b.from == 0)
    return;
  if (!game::exists(b.v))
  {
    b = Burst{};
    return;
  }
  const Vector3 at = game::pos(b.v);
  const float s = game::speed(b.v) * 3.6f;
  const Roller* r = rollerOf(b.v);
  if (b.frames)
    b.text += core::fmt(" %s%.0f:%.1f/%.0f", r && r->pushed ? "R" : "", (now - b.last) * 1000.0, s, game::dist(at, b.at) * 100.f);
  b.drops += b.frames && b.speed - s > 4.f ? 1 : 0;
  b.waiting += game::has(kWaiting) && ENTITY::IS_ENTITY_WAITING_FOR_WORLD_COLLISION(b.v) ? 1 : 0;
  b.unloaded += game::has(kLoaded) && !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(b.v) ? 1 : 0;
  b.at = at, b.last = now, b.speed = s;
  ++b.frames;
  if (now - b.from < 1.3)
    return;
  core::log("drive watch: %s frame by frame, %.0f m from you (%d frames; %d sudden drops; waiting for the ground in %d, "
            "the ground not loaded in %d), ms:km/h/cm moved (R: its speed was given back the frame before):%s",
            b.who.c_str(), game::distTo(b.v), b.frames, b.drops, b.waiting, b.unloaded, b.text.c_str());
  b = Burst{};
}
} // namespace

void watchDrive(const Vehicle& v, const Ped& driver, const char* who, float want, double now)
{
  constexpr uint64_t kInput = 0x2FB102F52A8CC950ull, kBurnout = 0x03F9F3B7C0AFD657ull, kWheels = 0xD69AB11FF2A2EE6Aull,
                     kHalted = 0xFC25F193BFBAD843ull, kMission = 0x1A12B354ACB51459ull;
  struct Sample
  {
    float speed, throttle, brake, hand;
    int mission;
    bool burnout, wheels, halted;
  };
  struct Watch
  {
    Vehicle v;
    std::vector<Sample> last;
    double next = 0, said = -100, slowSince = 0;
  };
  static std::vector<Watch> s_all;
  static int s_said = 0;
  if (Roller* r = rollerOf(v))
    if (r->who.empty())
      r->who = who;
  if (s_said >= 60 || !game::exists(v) || !game::exists(driver) || game::driverOf(v) != driver)
    return; // (the inputs are only there with a driver at the wheel)
  auto it = std::find_if(s_all.begin(), s_all.end(), [&](const Watch& w) { return w.v == v; });
  if (it == s_all.end())
  {
    s_all.erase(std::remove_if(s_all.begin(), s_all.end(), [](const Watch& w) { return !game::exists(w.v); }), s_all.end());
    s_all.push_back({v});
    it = s_all.end() - 1;
  }
  Watch& w = *it;
  if (now < w.next)
    return;
  w.next = now + 0.25;
  auto input = [&](uint32_t key) {
    alignas(16) float out[4] = {};
    if (!game::has(kInput) || !(vh::invoke<uint64_t>(kInput, v, uint64_t(key), reinterpret_cast<Any>(out)) & 0xFF))
      return -9.f;
    return out[0];
  };
  auto flag = [&](uint64_t native) { return game::has(native) && (vh::invoke<uint64_t>(native, v) & 0xFF) != 0; };
  w.last.push_back({game::speed(v), input(0xEA0151DCu), input(0x0E83633Cu), input(0x281E61A5u),
                    game::has(kMission) ? int(uint32_t(vh::invoke<uint64_t>(kMission, v))) : -1, flag(kBurnout), flag(kWheels),
                    flag(kHalted)});
  if (w.last.size() > 14)
    w.last.erase(w.last.begin());
  const float s = w.last.back().speed;
  if (s >= 3.f || want < 8.f)
    w.slowSince = now;
  float top = 0.f;
  for (const Sample& x : w.last)
    top = std::max(top, x.speed);
  const bool dead = s < 4.f && top > 9.f, stuck = now - w.slowSince > 3.0;
  if (want < 8.f || (!dead && !stuck) || now - w.said < 8.0)
    return;
  w.said = now;
  ++s_said;
  if (g_burst.from == 0 && g_bursts < 8)
  {
    ++g_bursts;
    g_burst.v = v;
    g_burst.who = who;
    g_burst.from = now;
  }
  std::string text;
  for (const Sample& x : w.last)
    text += core::fmt(" %.0f:%.1f/%.1f/%.1f%s%s%s", x.speed * 3.6f, x.throttle, x.brake, x.hand, x.burnout ? "B" : "",
                      x.wheels ? "" : "a", x.halted ? "H" : "");
  core::log("drive watch: %s %s (asked for %.0f km/h, mission %d, engine %.2f), each 0.25 s km/h:throttle/brake/handbrake "
            "(B burnout, a not on all wheels, H halted):%s",
            who, dead ? "stopped dead" : "isn't getting going", want * 3.6f, w.last.back().mission, game::engineHealth(v),
            text.c_str());
}

void keepRolling(const Vehicle& v)
{
  if (game::exists(v) && !rollerOf(v))
    g_rollers.push_back({v});
}

void countOnly(const Vehicle& v)
{
  keepRolling(v);
  if (Roller* r = rollerOf(v))
    r->countOnly = true, r->gone = 0;
}

int timesGone(const Vehicle& v)
{
  const Roller* r = rollerOf(v);
  return r ? r->gone : 0;
}

bool driveStraight(const Ped& driver, const Vehicle& car, Vector3 at, float speed)
{
  // TASK_VEHICLE_DRIVE_STRAIGHT_TO_POINT(driver, vehicle, point, speed m/s, radius 2.0, 0, false): VISE drove cars
  // with it in game (the driver steers at the point and holds the speed).
  constexpr uint64_t kStraight = 0x69A0F5D6F7600D04ull;
  if (!game::exists(driver) || !game::exists(car) || !game::has(kStraight))
    return false;
  game::noteDrive(car);
  vh::invoke<void>(kStraight, driver, car, at, speed, 2.0f, 0, FALSE);
  return true;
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

namespace
{
std::vector<std::function<void()>> g_background;
bool g_builderUp = false;
} // namespace

void builderMain()
{
  g_builderFiber = GetCurrentFiber();
  for (;;)
  {
    if (!g_builderUp)
    {
      g_builderUp = true;
      core::log("fleet: the builder fiber is running (units are made beside the main script, which keeps drawing)");
    }
    if (g_background.empty())
    {
      WAIT(0);
      continue;
    }
    // Taken off the list before it runs: the main script adds to the list while this job waits.
    const std::function<void()> job = std::move(g_background.front());
    g_background.erase(g_background.begin());
    job();
    g_jobCars.clear(); // whoever asked for them has them now
    g_jobPeople.clear();
    WAIT(0);
  }
}

bool builderRunning()
{
  return g_builderUp;
}

void inBackground(std::function<void()> job)
{
  if (!job)
    return;
  // lpdfr.ini backup_builder = 0: everything on the main script, as before (should the builder fiber ever misbehave).
  if (g_useBuilder < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_useBuilder = ini.geti("backup_builder", 1) != 0 ? 1 : 0;
    if (!g_useBuilder)
      core::log("fleet: backup_builder = 0: units are made on the main script");
  }
  if (!g_useBuilder)
  {
    job();
    return;
  }
  if (!g_builderUp)
  {
    static bool s_told = false;
    if (!s_told)
      core::log("fleet: no builder fiber (ViceHook older than 0.11.0?): units are made on the main script, which waits");
    s_told = true;
    job();
    return;
  }
  g_background.push_back(std::move(job));
}
}
