// Vehicle parts through the game's own code: the full part list of a car, and the game's own "add this part" with no
// kit check. Used to make a rebuilt police car whole: every part the real one had (its visor lights and siren parts
// among them, which the fit native refuses on the copy) and the four parts every police preset shares (the siren, its
// lights and sound: tested in game by Kerosene on plain cars, motorbikes included).
//
// Ported from Kerosene (ACDevkit/Kerosene, MIT; licenses/Kerosene-LICENSE.txt): src/vehmods.cpp (inspect, parts,
// findItems, addPart) and src/siren.cpp (the four parts), themselves from Gamen0ut's pull request #70 and
// letilav0/VISE (MIT). Game build 1.0.2.1 only (PE stamp 1794606036): the add routine's first 22 bytes and the car
// resolver's first 8 are checked before anything is called, and every pointer read is checked readable first (MinGW
// has no __try).
#include "police.h"

#include <cstring>
#include <unordered_map>

namespace vparts
{
namespace
{
constexpr uint32_t kBuild = 1794606036u;
constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint64_t kVehicleResolveRva = 0x00D35050; // CVehicle* (const guid16*)
constexpr uint64_t kModCompC1ERva = 0x04E68150;     // CVehicleModComponent* (uint32 ecs handle)
constexpr uint64_t kAddPartRva = 0x03D1E560;        // (comp, const item def*, uint32 flag, bool)
constexpr uint64_t kPartGetRva = 0x01244DC0;        // void (uint32* out, uint32 ecs handle, uint32 slot hash): the part in
                                                    // a slot, paint included (Kerosene vehmods.cpp, from VISE)
constexpr uint64_t kItemDatabaseBaseRva = 0x0AB83EC0;
constexpr uint64_t kModItemCatalogRva = 0x0AB83EB8;
const uint8_t kAddPartSig[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55,
                               0x53, 0x48, 0x81, 0xEC, 0x58, 0x04, 0x00, 0x00, 0x48, 0x89, 0xCE};
const uint8_t kResolveSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8};
using ResolveFn = uint64_t (*)(const void*);
using CompFn = uint64_t (*)(uint32_t);
using AddPartFn = void (*)(uint64_t comp, uint64_t def, uint32_t flag, uint8_t b);
using PartGetFn = void (*)(uint32_t* out, uint32_t ecs, uint32_t slot);

// The four parts every police preset shares: a siren with its lights and sound (Kerosene, siren.cpp).
constexpr uint32_t kSirenParts[] = {0x4FD248B1u, 0xE98F6CA0u, 0xECEABCD5u, 0x8B99F1D5u};

uint64_t g_base = 0;
int g_state = 0;

bool pointerLike(uint64_t p)
{
  return p >= 0x10000ull && (p >> 47) == 0;
}

bool readable(uint64_t p, size_t n)
{
  return pointerLike(p) && core::readable(p, n);
}

// Readable ranges, remembered: the item database is one big block, so most reads hit the last range.
struct Range
{
  uint64_t lo = 0, hi = 0;
};
// Ranges known readable (pieces of the item database and the parts' heap): a check only for an address outside
// all of them. Kept for a few seconds (memory can be freed), in order of address.
std::vector<Range> g_ranges;
size_t g_lastRange = 0; // the one that answered last: mostly the next one too
double g_rangesAt = 0;
bool readableFast(uint64_t p, size_t n)
{
  const double now = core::now();
  if (now - g_rangesAt > 5.0)
  {
    g_ranges.clear();
    g_rangesAt = now;
  }
  if (g_lastRange < g_ranges.size() && p >= g_ranges[g_lastRange].lo && p + n <= g_ranges[g_lastRange].hi)
    return true;
  auto after = std::upper_bound(g_ranges.begin(), g_ranges.end(), p, [](uint64_t a, const Range& r) { return a < r.lo; });
  if (after != g_ranges.begin() && p + n <= (after - 1)->hi)
  {
    g_lastRange = size_t(after - 1 - g_ranges.begin());
    return true;
  }
  if (!pointerLike(p))
    return false;
  // The 64 KB around it when all of that is readable, else its own page.
  Range r;
  r.lo = p & ~uint64_t(0xFFFF);
  r.hi = r.lo + 0x10000;
  if (!core::readable(r.lo, 0x10000))
  {
    r.lo = p & ~uint64_t(0xFFF);
    r.hi = r.lo + 0x1000;
    if (!core::readable(p, 1))
      return false;
  }
  // What it overlaps is out of date (or the same region again).
  const auto from = std::find_if(g_ranges.begin(), g_ranges.end(), [&](const Range& o) { return o.hi > r.lo; });
  auto to = from;
  while (to != g_ranges.end() && to->lo < r.hi)
    ++to;
  g_ranges.insert(g_ranges.erase(from, to), r);
  return p + n <= r.hi || readable(p, n);
}

bool executable(uint64_t rva)
{
  MEMORY_BASIC_INFORMATION mi;
  return VirtualQuery(reinterpret_cast<void*>(g_base + rva), &mi, sizeof(mi)) && mi.State == MEM_COMMIT &&
         (mi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

bool bytesAre(uint64_t rva, const uint8_t* sig, size_t n)
{
  return executable(rva) && readable(g_base + rva, n) && std::memcmp(reinterpret_cast<void*>(g_base + rva), sig, n) == 0;
}

bool check()
{
  if (g_state)
    return g_state > 0;
  g_state = -1;
  g_base = reinterpret_cast<uint64_t>(getGameBase());
  uint32_t pe = 0, stamp = 0, size = 0;
  if (!g_base || !readable(g_base + 0x3C, 4))
    return false;
  std::memcpy(&pe, reinterpret_cast<void*>(g_base + 0x3C), 4);
  if (pe < 0x40 || pe > 0x1000 || !readable(g_base + pe, 0x60))
    return false;
  std::memcpy(&stamp, reinterpret_cast<void*>(g_base + pe + 8), 4);
  std::memcpy(&size, reinterpret_cast<void*>(g_base + pe + 0x18 + 0x38), 4);
  if (stamp != kBuild || size != kImageSize)
  {
    core::log("parts: off (only game build 1.0.2.1 is known)");
    return false;
  }
  if (!bytesAre(kAddPartRva, kAddPartSig, sizeof kAddPartSig))
  {
    core::log("parts: off (the game's add-part routine isn't what 1.0.2.1 has)");
    return false;
  }
  if (!bytesAre(kVehicleResolveRva, kResolveSig, sizeof kResolveSig))
  {
    core::log("parts: off (the vehicle resolver isn't what 1.0.2.1 has)");
    return false;
  }
  uint8_t b = 0;
  if (!executable(kModCompC1ERva) || !readable(g_base + kModCompC1ERva, 1) ||
      (b = *reinterpret_cast<uint8_t*>(g_base + kModCompC1ERva)) == 0xCC || b == 0x00)
  {
    core::log("parts: off (the mod component accessor isn't code)");
    return false;
  }
  g_state = 1;
  return true;
}

// The car's mod component (CVehicleModComponent, through the ECS accessor), 0 when it can't be found.
uint64_t compOf(const Vehicle& v)
{
  if (!check() || !game::exists(v))
    return 0;
  alignas(16) Vehicle cell = v;
  const uint64_t veh = reinterpret_cast<ResolveFn>(g_base + kVehicleResolveRva)(&cell);
  if (!readable(veh + 0x9C, 4))
    return 0;
  const uint32_t ecs = *reinterpret_cast<uint32_t*>(veh + 0x9C);
  if (!ecs)
    return 0;
  const uint64_t comp = reinterpret_cast<CompFn>(g_base + kModCompC1ERva)(ecs);
  return readable(comp + 0x300, 0x10) ? comp : 0;
}

struct Part
{
  uint64_t def;
  uint32_t hash;
};

// The parts fitted now: +0x304 count, +0x308 the item definitions, each one's hash at +0x20.
bool partsOf(uint64_t comp, std::vector<Part>* out)
{
  out->clear();
  if (!comp)
    return false;
  const uint32_t n = *reinterpret_cast<const uint32_t*>(comp + 0x304);
  const uint64_t arr = *reinterpret_cast<const uint64_t*>(comp + 0x308);
  if (n > 1024 || (n && !readable(arr, size_t(n) * 8)))
    return false;
  for (uint32_t i = 0; i < n; ++i)
  {
    const uint64_t d = reinterpret_cast<const uint64_t*>(arr)[i];
    if (!readableFast(d + 0x20, 4))
      return false;
    out->push_back({d, *reinterpret_cast<const uint32_t*>(d + 0x20)});
  }
  return true;
}

// The game's item definitions for these hashes, from its mod item catalog (each entry is a definition: +0x19 1 for a
// mod item, +0x20 its hash). Kept for the session.
std::vector<Part> g_defs;
bool g_catalogTrusted = false, g_catalogChecked = false;

uint64_t defFor(uint32_t hash)
{
  for (const Part& p : g_defs)
    if (p.hash == hash)
      return p.def;
  return 0;
}

// Hashes the catalog was searched for and doesn't have: never searched again this session.
std::vector<uint32_t> g_notInCatalog;

// The catalog's mod items by hash, built a slice a frame, by the clock: 12,000 entries a frame took up to 66 ms. It is
// built soon after LPDFR starts, a little a frame, so it's there before you go on duty; when a car is waiting for it
// (or you're on duty) the slices are bigger.
std::unordered_map<uint32_t, uint64_t> g_index;
uint32_t g_indexAt = 0;
bool g_indexDone = false, g_indexFailed = false;
bool g_indexAsked = false; // a car is waiting for it (also off duty: a car shown from the menu)

// Where the catalog is now. The index is of one catalog: if the game puts another in its place, it's built again.
struct Catalog
{
  uint64_t db = 0, offsetsAt = 0;
  uint32_t count = 0;
  bool operator==(const Catalog& o) const { return db == o.db && offsetsAt == o.offsetsAt && count == o.count; }
};
Catalog g_indexOf;

bool catalogNow(Catalog* out)
{
  if (!check() || !readable(g_base + kModItemCatalogRva, 8) || !readable(g_base + kItemDatabaseBaseRva, 8))
    return false;
  const uint64_t cat = *reinterpret_cast<const uint64_t*>(g_base + kModItemCatalogRva);
  out->db = *reinterpret_cast<const uint64_t*>(g_base + kItemDatabaseBaseRva);
  if (!readable(cat + 0x14, 0xC) || !pointerLike(out->db))
    return false;
  out->count = *reinterpret_cast<const uint32_t*>(cat + 0x14);
  out->offsetsAt = *reinterpret_cast<const uint64_t*>(cat + 0x18);
  return out->count != 0 && out->count <= 262144 && readable(out->offsetsAt, size_t(out->count) * 4);
}

// MS: how long this frame may take. NEEDED: somebody waits for it. FALSE when the catalog can't be read (for good when
// it was needed: every car waiting for the index would wait for ever; before that it may only not be there yet).
bool indexStep(double ms, bool needed)
{
  if (g_indexDone || g_indexFailed)
    return true;
  Catalog c;
  if (!catalogNow(&c))
  {
    g_indexFailed = needed;
    return false;
  }
  if (!(c == g_indexOf))
  {
    g_indexOf = c;
    g_index.clear();
    g_index.reserve(c.count);
    g_indexAt = 0;
  }
  const uint64_t db = c.db;
  const uint32_t count = c.count;
  const auto* offsets = reinterpret_cast<const uint32_t*>(c.offsetsAt);
  const double until = core::now() + ms / 1000.0;
  for (uint32_t done = 1; g_indexAt < count; ++g_indexAt, ++done)
  {
    if (done % 32 == 0 && core::now() >= until)
      break;
    const uint32_t off = offsets[g_indexAt];
    if (!off || !readableFast(db + off, 0x24))
      continue;
    const auto* e = reinterpret_cast<const uint8_t*>(db + off);
    if (e[0x19] != 1)
      continue;
    g_index.emplace(*reinterpret_cast<const uint32_t*>(e + 0x20), db + off);
  }
  if (g_indexAt >= count)
  {
    g_indexDone = true;
    core::log("parts: the item catalog read (%u entries, %d mod items)", count, int(g_index.size()));
  }
  return true;
}

// The catalog's definitions for these hashes (from the index; nothing until it's built).
void lookUp(const std::vector<uint32_t>& hashes)
{
  if (!g_indexDone)
    return;
  for (uint32_t h : hashes)
    if (h && !defFor(h))
    {
      auto it = g_index.find(h);
      if (it != g_index.end())
        g_defs.push_back({it->second, h});
    }
}

// The catalog's entries are the definitions the game's add takes only if the catalog's entry for a part a car holds
// is the very definition the car holds (Kerosene's test). Checked once, on the first car.
bool catalogTrusted(const std::vector<Part>& car)
{
  if (g_catalogChecked)
    return g_catalogTrusted;
  if (car.empty() || !g_indexDone)
    return false;
  g_catalogChecked = true;
  lookUp({car.front().hash});
  const uint64_t found = defFor(car.front().hash);
  g_catalogTrusted = found == car.front().def;
  core::log("parts: the item catalog's %08X is %llX, the car holds %llX: %s", car.front().hash,
            (unsigned long long)found, (unsigned long long)car.front().def,
            g_catalogTrusted ? "the catalog is used" : "only definitions seen on cars are used");
  if (!g_catalogTrusted)
    g_defs.clear();
  return g_catalogTrusted;
}
} // namespace

std::vector<uint32_t> list(const Vehicle& v)
{
  std::vector<uint32_t> out;
  std::vector<Part> ps;
  if (partsOf(compOf(v), &ps))
    for (const Part& p : ps)
      out.push_back(p.hash);
  return out;
}

void learnFrom(const Vehicle& v)
{
  // The definitions on a real car are the game's own: kept for this session, whatever the catalog says.
  std::vector<Part> ps;
  if (!partsOf(compOf(v), &ps))
    return;
  for (const Part& p : ps)
    if (!defFor(p.hash))
      g_defs.push_back(p);
}

void learnAround()
{
  static double s_next = 0;
  const double now = core::now();
  if (now < s_next)
    return;
  s_next = now + 30.0;
  // Police cars around you hold the police parts' definitions too (the siren parts among them).
  constexpr uint64_t kLawVehicle = 0x1A222320871FDED3ull;
  if (!game::has(kLawVehicle))
    return;
  for (const Vehicle& c : game::nearbyVehicles(250.f, 48))
    if (vh::invoke<uint64_t>(kLawVehicle, c) & 0xFF)
      learnFrom(c);
}

void tick()
{
  static double s_early = 0;
  static bool s_wasOn = false;
  const double now = core::now();
  const bool on = duty::on();
  if (on && !s_wasOn && g_indexDone)
  {
    Catalog c;
    if (catalogNow(&c) && !(c == g_indexOf))
    {
      core::log("parts: the game's item catalog has changed: read again");
      g_indexDone = false;
    }
  }
  s_wasOn = on;
  if (on || g_indexAsked)
    indexStep(3.0, true);
  else if (s_early == 0)
    s_early = now + 5.0; // the world has just loaded
  else if (now >= s_early && !indexStep(0.7, false))
    s_early = now + 10.0; // not there yet
}

bool ready()
{
  if (g_indexDone || g_indexFailed)
    return true;
  g_indexAsked = true;
  return false;
}

bool slotItem(const Vehicle& v, uint32_t slot, uint32_t* out)
{
  *out = 0;
  if (!compOf(v)) // no mod component: the game's reader has nothing to read
    return false;
  static int s_ok = 0;
  if (!s_ok)
  {
    uint8_t b = 0;
    s_ok = executable(kPartGetRva) && readable(g_base + kPartGetRva, 1) &&
                   (b = *reinterpret_cast<uint8_t*>(g_base + kPartGetRva)) != 0xCC && b != 0x00
               ? 1
               : -1;
    if (s_ok < 0)
      core::log("parts: the game's slot reader isn't code here");
  }
  if (s_ok < 0)
    return false;
  alignas(16) Vehicle cell = v;
  const uint64_t veh = reinterpret_cast<ResolveFn>(g_base + kVehicleResolveRva)(&cell);
  if (!readable(veh + 0x9C, 4))
    return false;
  const uint32_t ecs = *reinterpret_cast<uint32_t*>(veh + 0x9C);
  if (!ecs)
    return false;
  uint32_t item = 0;
  reinterpret_cast<PartGetFn>(g_base + kPartGetRva)(&item, ecs, slot);
  *out = item == 0xFFFFFFFFu || item == slot ? 0u : item;
  return true;
}

// ---- Closed slots ----
// A car's part component holds a bit per slot (+0x3D0, 0x84 bytes): set, the slot is closed. A part for a closed slot
// is never fitted (the game's part update, 0x012A9930: 0x0031A5D0 puts it off while the bit is set, 0x051D6B50 drops
// it once nothing else changes) and a part already in a slot that closes is taken off. Fitting a part runs its rules
// (0x05292F40): a rule of type 3 opens a slot (0x00468C20), type 2 closes one (0x00468E40); taking the part off does
// the reverse. The bits are copied whole from the spec's record whenever the car's spec changes (0x03D452C0, called
// by the preset routine 0x03815BE0), and the parts that stay on through the change are not fitted again: the slots
// they had opened are closed again and stay closed. The paint type parts every car has open the paint slots, so a
// car made plain and then given a police preset drops the preset's paint (and its rim colours): it came out black.
// The rules are in slot_locks.inc (tools/gen_slot_locks.py, from the game's vehicle data).
#include "slot_locks.inc"
namespace
{
constexpr uint64_t kSlotCatalogRva = 0x093F35B8; // the slots, in the order of the bits: +0x14 count, +0x18 offsets
constexpr uint64_t kOpenSlotRva = 0x00468C20;    // void (comp, uint32 slot): one closing less, the bit off at the last
const uint8_t kOpenSlotSig[] = {0x56, 0x57, 0x48, 0x8B, 0x05, 0x8F, 0xA9, 0xF8,
                                0x08, 0x48, 0x85, 0xC0, 0x41, 0x0F, 0x94, 0xC0};
constexpr uint32_t kSlotBits = 0x420;
using OpenSlotFn = void (*)(uint64_t comp, uint32_t slot);

// Each slot's bit, read once from the game's slot catalog (the place of the slot in it, as 0x00468C20 finds it).
std::unordered_map<uint32_t, uint32_t> g_slotBit;
int g_slotBits = 0; // 0 not read, 1 read, -1 can't be

bool slotBitsRead()
{
  if (g_slotBits)
    return g_slotBits > 0;
  if (!check())
    return false;
  g_slotBits = -1;
  const char* why = "the game's slot list can't be read";
  if (readable(g_base + kSlotCatalogRva, 8) && readable(g_base + kItemDatabaseBaseRva, 8))
  {
    const uint64_t cat = *reinterpret_cast<const uint64_t*>(g_base + kSlotCatalogRva);
    const uint64_t db = *reinterpret_cast<const uint64_t*>(g_base + kItemDatabaseBaseRva);
    if (readable(cat + 0x14, 0xC) && pointerLike(db))
    {
      const uint32_t count = *reinterpret_cast<const uint32_t*>(cat + 0x14);
      const uint64_t offsetsAt = *reinterpret_cast<const uint64_t*>(cat + 0x18);
      if (count && count <= 65536 && readable(offsetsAt, size_t(count) * 4))
      {
        const auto* offsets = reinterpret_cast<const uint32_t*>(offsetsAt);
        for (uint32_t i = 0; i < count; ++i)
          if (offsets[i] && readableFast(db + offsets[i], 0x24))
            g_slotBit.emplace(*reinterpret_cast<const uint32_t*>(db + offsets[i] + 0x20), i);
      }
    }
  }
  if (!g_slotBit.empty())
    why = bytesAre(kOpenSlotRva, kOpenSlotSig, sizeof kOpenSlotSig) ? nullptr
                                                                    : "the game's slot opener isn't what 1.0.2.1 has";
  if (why)
  {
    core::log("parts: %s: closed slots are left closed", why);
    return false;
  }
  g_slotBits = 1;
  core::log("parts: the game's slot list read (%d slots)", int(g_slotBit.size()));
  return true;
}

// Checked once, on the first car: the game tests a part's slot by the number the part's definition carries (+0x6C,
// 0x0031A5D0 and 0x03819090), and opens a slot by its place in the slot catalog (0x00468C20). They must be the same
// number for every part on the car, or the bits aren't what they're taken for here and nothing is read or opened
// (nor before a car with parts has been looked at).
bool slotBitsAgree(uint64_t comp)
{
  static int s_agree = 0;
  if (s_agree)
    return s_agree > 0;
  std::vector<Part> ps;
  if (!partsOf(comp, &ps))
    return false;
  int same = 0, all = 0;
  for (const Part& p : ps)
  {
    if (!readableFast(p.def + 0x6C, 2) || !readableFast(p.def + 0x10, 8))
      continue;
    const uint64_t meta = *reinterpret_cast<const uint64_t*>(p.def + 0x10);
    if (!readableFast(meta + 0x0C, 4))
      continue;
    const auto it = g_slotBit.find(*reinterpret_cast<const uint32_t*>(meta + 0x0C));
    ++all;
    same += it != g_slotBit.end() && it->second == *reinterpret_cast<const uint16_t*>(p.def + 0x6C) ? 1 : 0;
  }
  if (all < 8)
    return false;
  s_agree = same * 10 >= all * 9 ? 1 : -1;
  core::log("parts: %d of %d parts on a car carry their slot's place in the game's slot list: closed slots %s", same, all,
            s_agree > 0 ? "can be read and opened" : "are left alone");
  return s_agree > 0;
}

// 1 closed, 0 open (or a slot that can't be closed), -1 can't be read.
int closedOn(uint64_t comp, uint32_t slot)
{
  if (!comp || !slotBitsRead() || !readableFast(comp + 0x3D0, 0x84) || !slotBitsAgree(comp))
    return -1;
  const auto it = g_slotBit.find(slot);
  if (it == g_slotBit.end() || it->second >= kSlotBits)
    return 0;
  return (reinterpret_cast<const uint32_t*>(comp + 0x3D0)[it->second >> 5] >> (it->second & 31)) & 1;
}
} // namespace

bool isSet(uint32_t part)
{
  return std::binary_search(std::begin(kPartSets), std::end(kPartSets), part);
}

std::vector<uint32_t> opened(const std::vector<uint32_t>& parts)
{
  std::vector<uint32_t> out, shut;
  for (uint32_t p : parts)
  {
    const SlotRule key{p, 0};
    const auto byPart = [](const SlotRule& a, const SlotRule& b) { return a.part < b.part; };
    for (auto r = std::equal_range(std::begin(kSlotOpeners), std::end(kSlotOpeners), key, byPart); r.first != r.second;
         ++r.first)
      if (std::find(out.begin(), out.end(), r.first->slot) == out.end())
        out.push_back(r.first->slot);
    for (auto r = std::equal_range(std::begin(kSlotClosers), std::end(kSlotClosers), key, byPart); r.first != r.second;
         ++r.first)
      shut.push_back(r.first->slot);
  }
  out.erase(std::remove_if(out.begin(), out.end(),
                           [&](uint32_t s) { return std::find(shut.begin(), shut.end(), s) != shut.end(); }),
            out.end());
  return out;
}

std::vector<int> slotsClosed(const Vehicle& v, const std::vector<uint32_t>& slots)
{
  std::vector<int> out;
  const uint64_t comp = slots.empty() ? 0 : compOf(v);
  for (uint32_t slot : slots)
    out.push_back(slot ? closedOn(comp, slot) : -1);
  return out;
}

int openSlots(const Vehicle& v, const std::vector<uint32_t>& parts, std::string* which)
{
  const uint64_t comp = compOf(v);
  if (!comp || !slotBitsRead() || !slotBitsAgree(comp))
    return -1;
  int n = 0;
  for (uint32_t slot : opened(parts))
  {
    if (closedOn(comp, slot) != 1)
      continue;
    // The game's own opener, as fitting the part would have called it: once for each closing of the slot (a part
    // taken off while the slot was closed counts as one more), at most 8.
    for (int k = 0; k < 8 && closedOn(comp, slot) == 1; ++k)
      reinterpret_cast<OpenSlotFn>(g_base + kOpenSlotRva)(comp, slot);
    const bool open = closedOn(comp, slot) == 0;
    n += open ? 1 : 0;
    if (which)
      *which += core::fmt(" %08X%s", slot, open ? "" : "(still closed)");
  }
  return n;
}

bool add(const Vehicle& v, uint32_t hash)
{
  if (!ready())
    return false;
  const uint64_t comp = compOf(v);
  if (!comp)
    return false;
  uint64_t def = defFor(hash);
  if (!def)
  {
    lookUp({hash});
    def = defFor(hash);
  }
  if (!def || !readable(def + 0x20, 4) || *reinterpret_cast<const uint32_t*>(def + 0x20) != hash)
    return false;
  reinterpret_cast<AddPartFn>(g_base + kAddPartRva)(comp, def, 0, 1);
  return true;
}

int complete(const Vehicle& v, const std::vector<uint32_t>& wanted, bool siren, int maxAdds, std::string* left,
             std::vector<uint32_t>* tried, int* addedOut)
{
  if (addedOut)
    *addedOut = 0;
  const uint64_t comp = compOf(v);
  std::vector<Part> have;
  if (!partsOf(comp, &have))
  {
    core::log("parts: this car's parts can't be read");
    return -1;
  }
  std::vector<uint32_t> want = wanted;
  if (siren)
    for (uint32_t h : kSirenParts)
      want.push_back(h);
  std::vector<uint32_t> missing;
  for (uint32_t h : want)
    if (h && std::none_of(have.begin(), have.end(), [&](const Part& p) { return p.hash == h; }) &&
        std::find(missing.begin(), missing.end(), h) == missing.end())
      missing.push_back(h);
  if (left)
  {
    left->clear();
    for (uint32_t h : missing)
      *left += core::fmt(" %08X", h);
  }
  if (missing.empty())
    return 0;
  for (const Part& p : have) // what this car holds is the game's own too
    if (!defFor(p.hash))
      g_defs.push_back(p);
  if (catalogTrusted(have))
    lookUp(missing);
  if (std::any_of(missing.begin(), missing.end(), [](uint32_t h) { return !defFor(h); }))
    learnAround();
  int added = 0, unknown = 0;
  std::string none;
  for (uint32_t h : missing)
  {
    if (added >= maxAdds)
      break; // a few a frame: each one makes the game rebuild part of the car
    // Each part twice at most: one the game refuses isn't pushed on it again and again.
    if (tried && std::count(tried->begin(), tried->end(), h) >= 2)
      continue;
    const uint64_t def = defFor(h);
    if (!def || !readable(def + 0x20, 4) || *reinterpret_cast<const uint32_t*>(def + 0x20) != h)
    {
      ++unknown;
      none += core::fmt(" %08X", h);
      continue;
    }
    reinterpret_cast<AddPartFn>(g_base + kAddPartRva)(comp, def, 0, 1);
    ++added;
    if (tried)
      tried->push_back(h);
  }
  (void)unknown;
  if (addedOut)
    *addedOut = added;
  return int(missing.size());
}
} // namespace vparts
