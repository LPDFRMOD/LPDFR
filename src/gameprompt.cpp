// Commands in the game's own prompts. See gameprompt.h.
//
// The interaction-text locator and call below are ported from VISE (github.com/letilav0/VISE,
// core/src/interaction_text.cpp and profiles/1.0.2.1.json "interaction_text"), MIT License,
// Copyright (c) the VISE contributors.
#include "gameprompt.h"

namespace gameprompt
{
int mode = int(Mode::Menu);

namespace
{
// ---- Natives (hashes from VISE's native database for 1.0.2.1; signatures are its best reading) ----
constexpr uint64_t kRegisterStandalone = 0x80354D9FD1E3C19Full;   // i32 def, v3 pos, h entity, v3 offset, b offsetFromEntity, b, i32, b -> i32
constexpr uint64_t kUnregisterStandalone = 0x00F6E2618E1D85F7ull; // i32 ->
constexpr uint64_t kGrant = 0x1E2183CFA8476A5Bull;                // i32 ->
constexpr uint64_t kCompleted = 0xBBCAC00C33D6CC3Cull;            // i32 -> b
constexpr uint64_t kInteractionValid = 0xBF3072E0CFFAE89Eull;     // i32 -> b (VISE's "is valid" check)
constexpr uint64_t kRegisterGroup = 0x4C941FA2C85614FEull;        // u32 def, v3, h entity, v3, b, b, i32, b, b -> i32
constexpr uint64_t kUnregisterGroup = 0xD00BBC05BA38C563ull;      // i32 ->
constexpr uint64_t kAddOption = 0xA484B343073ABC02ull;            // i32 group, u32 def -> i32
constexpr uint64_t kGrantGroup = 0x2BE0C75F0255927Cull;           // i32 ->
constexpr uint64_t kGroupValid = 0x930F936E10AE013Eull;           // i32 -> b
constexpr uint64_t kIncludeGroup = 0xD3A9B7AF2AB611C6ull;         // i32 ->
// A plain press prompt definition in game 1.0.2.1 (VISE prompt_helpers).
constexpr uint32_t kPlainPress = 0x86466347u;

// ---- Byte patterns ----
struct Pattern
{
  std::vector<int> bytes; // -1 = any
};

Pattern parse(const char* text)
{
  Pattern p;
  for (const char* s = text; *s;)
  {
    while (*s == ' ')
      ++s;
    if (!*s)
      break;
    if (s[0] == '?')
    {
      p.bytes.push_back(-1);
      s += (s[1] == '?') ? 2 : 1;
      continue;
    }
    p.bytes.push_back(int(std::strtoul(std::string(s, 2).c_str(), nullptr, 16)));
    s += 2;
  }
  return p;
}

struct Range
{
  const uint8_t* start;
  size_t size;
};
std::vector<Range> g_code;
uint64_t g_base = 0;

bool readableRange(const void* p, size_t n)
{
  const uint8_t* at = static_cast<const uint8_t*>(p);
  const uint8_t* end = at + n;
  while (at < end)
  {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(at, &mi, sizeof(mi)) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
      return false;
    at = static_cast<const uint8_t*>(mi.BaseAddress) + mi.RegionSize;
  }
  return true;
}

// The game image's executable sections.
bool codeRanges()
{
  if (!g_code.empty())
    return true;
  g_base = reinterpret_cast<uint64_t>(getGameBase());
  const uint8_t* base = reinterpret_cast<const uint8_t*>(g_base);
  if (!base || !readableRange(base, 0x1000))
    return false;
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
  if (dos->e_magic != IMAGE_DOS_SIGNATURE)
    return false;
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
  if (!readableRange(nt, sizeof(*nt)) || nt->Signature != IMAGE_NT_SIGNATURE)
    return false;
  const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
  for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
  {
    if (!(sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE))
      continue;
    const uint8_t* start = base + sec[i].VirtualAddress;
    const size_t size = std::max<size_t>(sec[i].Misc.VirtualSize, 0);
    if (size && readableRange(start, size))
      g_code.push_back({start, size});
  }
  return !g_code.empty();
}

bool inCode(const uint8_t* p, size_t n)
{
  for (const Range& r : g_code)
    if (p >= r.start && p + n <= r.start + r.size)
      return true;
  return false;
}

bool matchesAt(const uint8_t* p, const Pattern& pat)
{
  if (!inCode(p, pat.bytes.size()))
    return false;
  for (size_t i = 0; i < pat.bytes.size(); ++i)
    if (pat.bytes[i] >= 0 && p[i] != uint8_t(pat.bytes[i]))
      return false;
  return true;
}

std::vector<const uint8_t*> scan(const Pattern& pat, size_t limit)
{
  std::vector<const uint8_t*> out;
  if (pat.bytes.empty() || pat.bytes[0] < 0)
    return out;
  const uint8_t first = uint8_t(pat.bytes[0]);
  for (const Range& r : g_code)
  {
    const uint8_t* p = r.start;
    const uint8_t* end = r.start + r.size;
    while (p + pat.bytes.size() <= end)
    {
      p = static_cast<const uint8_t*>(memchr(p, first, size_t(end - p)));
      if (!p || p + pat.bytes.size() > end)
        break;
      bool ok = true;
      for (size_t i = 1; i < pat.bytes.size() && ok; ++i)
        ok = pat.bytes[i] < 0 || p[i] == uint8_t(pat.bytes[i]);
      if (ok)
      {
        out.push_back(p);
        if (out.size() > limit)
          return out;
      }
      ++p;
    }
  }
  return out;
}

// Where the rel32 displacement at `at` points (the instruction ends right after it).
const uint8_t* rel32(const uint8_t* at)
{
  if (!inCode(at, 4))
    return nullptr;
  int32_t d;
  memcpy(&d, at, 4);
  return at + 4 + d;
}

// Exactly one match, optionally whose rel32 at `refAt` points at `refTo`.
const uint8_t* findOne(const char* name, const char* text, int refAt = -1, const uint8_t* refTo = nullptr)
{
  std::vector<const uint8_t*> hits = scan(parse(text), 64);
  if (refAt >= 0)
    hits.erase(std::remove_if(hits.begin(), hits.end(), [&](const uint8_t* h) { return rel32(h + refAt) != refTo; }),
               hits.end());
  if (hits.size() != 1)
  {
    core::log("game prompts: %s matches %d places (needs exactly 1)", name, int(hits.size()));
    return nullptr;
  }
  return hits[0];
}

// ---- The game's interaction text routine ----
struct TextHook
{
  int state = 0; // 0 not tried, 1 ready, 2 unavailable
  void* nativeLock = nullptr;
  void (*lock)(void*) = nullptr;
  void (*unlock)(void*) = nullptr;
  void (*setText)(int32_t, const char*) = nullptr;
} g_text;

bool textHook()
{
  if (g_text.state)
    return g_text.state == 1;
  g_text.state = 2;
  if (getGameVersion() != 1794606036u)
  {
    core::log("game prompts: text hook is for game build 1794606036 only");
    return false;
  }
  const double t0 = core::now();
  if (!codeRanges())
  {
    core::log("game prompts: the game image's code could not be read");
    return false;
  }
  const uint8_t* setText = findOne("set_text", "41 56 56 57 53 48 83 EC 38 48 89 D3 E8 ?? ?? ?? ?? 48 85 DB 0F 84 ?? ?? ?? ?? "
                                               "48 89 C6 48 85 C0 0F 84 ?? ?? ?? ??");
  if (!setText)
    return false;
  const uint8_t* impl = findOne("impl", "56 48 83 EC 20 89 CE 48 89 D1 E8 ?? ?? ?? ?? 89 F1 48 89 C2 48 83 C4 20 5E E9 ?? ?? ?? ??",
                                0x1A, setText);
  if (!impl)
    return false;
  const uint8_t* handler = findOne("handler",
                                   "56 48 83 EC 30 83 79 10 00 48 89 CE 0F 88 ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
                                   "48 8B 06 48 8B 0D ?? ?? ?? ?? 48 8B 50 08",
                                   0x88, impl);
  if (!handler)
    return false;
  const uint8_t* nativeLock = rel32(handler + 0x15);
  const uint8_t* lock = rel32(handler + 0x1A);
  const uint8_t* unlock = rel32(handler + 0x94);
  if (!nativeLock || !lock || !unlock || !matchesAt(lock, parse("41 57 41 56 56 57 55 53 48 83 EC 28 8B 69 1C 48")) ||
      !matchesAt(unlock, parse("48 8B 01 FF 49 10 75 ?? 49 B8 00 00 00 00 FF FF")))
  {
    core::log("game prompts: the lock routines are not what they should be");
    return false;
  }
  g_text.nativeLock = const_cast<uint8_t*>(nativeLock);
  g_text.lock = reinterpret_cast<void (*)(void*)>(const_cast<uint8_t*>(lock));
  g_text.unlock = reinterpret_cast<void (*)(void*)>(const_cast<uint8_t*>(unlock));
  g_text.setText = reinterpret_cast<void (*)(int32_t, const char*)>(const_cast<uint8_t*>(setText));
  g_text.state = 1;
  core::log("game prompts: text routine found in %.0f ms (set_text +%llX)", (core::now() - t0) * 1000.0,
            (unsigned long long)(setText - reinterpret_cast<const uint8_t*>(g_base)));
  return true;
}

void setText(int id, const std::string& text)
{
  if (!id || !textHook())
    return;
  std::string t = text.substr(0, 255);
  for (char& c : t)
    if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F)
      c = ' ';
  g_text.lock(g_text.nativeLock);
  g_text.setText(id, t.c_str());
  g_text.unlock(g_text.nativeLock);
}

// ---- Interactions ----
struct Shown
{
  Ped target;
  std::vector<std::string> labels;
  bool group = false; // made with the group API
  int groupId = 0;
  std::vector<int> ids; // option per label (group), or the one scrolling prompt
  std::vector<bool> wasDone;
  std::string text;     // the words on the scrolling prompt now
};
Shown g_shown;
bool g_groupFailed = false; // the group API gave nothing once: world prompts from then on
double g_nextTry = 0;
std::string g_status = "off";

bool natives(std::initializer_list<uint64_t> ids)
{
  for (uint64_t id : ids)
    if (!game::has(id))
      return false;
  return true;
}

void removeShown()
{
  if (g_shown.group)
  {
    if (g_shown.groupId && natives({kUnregisterGroup}))
      vh::invoke<void>(kUnregisterGroup, int32_t(g_shown.groupId));
  }
  else
    for (int id : g_shown.ids)
      if (id && natives({kInteractionValid, kUnregisterStandalone}) && vh::invoke<bool>(kInteractionValid, int32_t(id)))
        vh::invoke<void>(kUnregisterStandalone, int32_t(id));
  g_shown = Shown{};
}

bool makeGroup(const Ped& target, const std::vector<std::string>& labels)
{
  if (!natives({kRegisterGroup, kAddOption, kGrantGroup}))
    return false;
  const Vector3 zero = game::vec(0.f, 0.f, 0.f);
  const int group = vh::invoke<int32_t>(kRegisterGroup, kPlainPress, zero, target, zero, FALSE, FALSE, int32_t(0), FALSE, FALSE);
  core::log("game prompts: _REGISTER_INTERACTION_GROUP on %s -> %d", game::ref(target).c_str(), group);
  if (!group)
    return false;
  g_shown.group = true;
  g_shown.groupId = group;
  int made = 0;
  for (const std::string& l : labels)
  {
    const int opt = vh::invoke<int32_t>(kAddOption, int32_t(group), kPlainPress);
    core::log("game prompts: _ADD_INTERACTION_OPTION(%d) '%s' -> %d", group, l.c_str(), opt);
    setText(opt, l);
    g_shown.ids.push_back(opt);
    made += opt != 0;
  }
  if (game::has(kIncludeGroup))
    vh::invoke<void>(kIncludeGroup, int32_t(group));
  vh::invoke<void>(kGrantGroup, int32_t(group));
  const bool valid = game::has(kGroupValid) && vh::invoke<bool>(kGroupValid, int32_t(group));
  core::log("game prompts: group %d granted, valid %d, %d option(s)", group, valid ? 1 : 0, made);
  return made > 0;
}

bool makePrompts(const Ped& target)
{
  if (!natives({kRegisterStandalone, kGrant, kCompleted}))
    return false;
  const Vector3 zero = game::vec(0.f, 0.f, 0.f);
  // One prompt above the person; its words change as you scroll through the commands.
  const int id = vh::invoke<int32_t>(kRegisterStandalone, int32_t(kPlainPress), zero, target, game::vec(0.f, 0.f, 1.0f),
                                     TRUE, FALSE, int32_t(0), FALSE);
  core::log("game prompts: _REGISTER_STANDALONE_INTERACTION on %s -> %d", game::ref(target).c_str(), id);
  if (!id)
    return false;
  vh::invoke<void>(kGrant, int32_t(id));
  g_shown.ids.push_back(id);
  return true;
}
}

void tick(const Ped& target, bool ltHeld, const std::vector<std::string>& labels, int selected,
          const std::function<void(int)>& onPress)
{
  const Mode m = Mode(mode);
  // World prompts only while LT is held (like the game's own lock-on menu); the group is offered while
  // you face the person, so the game can show it when you hold LT.
  const bool usePrompts = m == Mode::Prompts || (m == Mode::Menu && g_groupFailed);
  const bool want = m != Mode::Off && target.valid() && game::exists(target) && !labels.empty() && (!usePrompts || ltHeld);
  if (!want)
  {
    if (!g_shown.ids.empty() || g_shown.groupId)
      removeShown();
    g_status = m == Mode::Off ? "off" : usePrompts ? "world prompts (idle)" : "LT menu (idle)";
    return;
  }
  // The group is made again when the commands change; the scrolling prompt only when the person changes.
  const bool same = g_shown.target == target && g_shown.group == !usePrompts && (usePrompts || g_shown.labels == labels);
  bool alive = same && (g_shown.groupId || !g_shown.ids.empty());
  if (alive && !g_shown.group && game::has(kInteractionValid))
    for (int id : g_shown.ids)
      alive = alive && (!id || vh::invoke<bool>(kInteractionValid, int32_t(id)));
  if (alive && g_shown.group && game::has(kGroupValid))
    alive = vh::invoke<bool>(kGroupValid, int32_t(g_shown.groupId));

  if (!alive)
  {
    const double now = core::now();
    if (now < g_nextTry)
      return;
    g_nextTry = now + 1.0;
    removeShown();
    g_shown.target = target;
    g_shown.labels = labels;
    bool ok = false;
    if (!usePrompts)
    {
      ok = makeGroup(target, labels);
      if (!ok)
      {
        removeShown();
        g_groupFailed = true;
        core::log("game prompts: the LT-menu group API gave nothing usable; using the game's world prompts instead");
        core::notify("LPDFR: the game's LT menu didn't take the commands; showing them as game prompts instead.");
        return;
      }
    }
    else
      ok = makePrompts(target);
    g_shown.wasDone.assign(g_shown.ids.size(), false);
    g_status = ok ? (g_shown.group ? "LT menu" : "world prompts") : "failed (see lpdfr.log)";
    if (!ok)
    {
      removeShown();
      g_nextTry = now + 10.0;
      return;
    }
  }

  // The scrolling prompt shows the selected command.
  if (!g_shown.group && !g_shown.ids.empty())
  {
    selected = std::max(0, std::min(int(labels.size()) - 1, selected));
    const std::string text = labels.size() > 1
                                 ? core::fmt("< %s >  %d/%d", labels[size_t(selected)].c_str(), selected + 1, int(labels.size()))
                                 : labels[size_t(selected)];
    if (text != g_shown.text)
    {
      setText(g_shown.ids[0], text);
      g_shown.text = text;
    }
    g_shown.labels = labels;
  }

  // Presses.
  if (!game::has(kCompleted))
    return;
  for (size_t i = 0; i < g_shown.ids.size(); ++i)
  {
    const int id = g_shown.ids[i];
    if (!id)
      continue;
    const bool done = vh::invoke<bool>(kCompleted, int32_t(id));
    if (done && !g_shown.wasDone[i])
    {
      const int chosen = g_shown.group ? int(i) : std::max(0, std::min(int(labels.size()) - 1, selected));
      core::log("game prompts: '%s' chosen", labels[size_t(chosen)].c_str());
      g_shown.wasDone[i] = true;
      removeShown(); // the command changes what's offered: made again next frame
      onPress(chosen);
      return;
    }
    g_shown.wasDone[i] = done;
  }
}

void clear()
{
  removeShown();
}

void retry()
{
  removeShown();
  g_groupFailed = false;
  g_nextTry = 0;
}

bool showing()
{
  return Mode(mode) != Mode::Off && (g_shown.groupId != 0 || !g_shown.ids.empty());
}

bool scrolling()
{
  return Mode(mode) != Mode::Off && !g_shown.group && !g_shown.ids.empty();
}

const char* modeName()
{
  switch (Mode(mode))
  {
  case Mode::Off: return "Off";
  case Mode::Menu: return "In the game's LT menu";
  case Mode::Prompts: return "As game prompts";
  }
  return "?";
}

std::string status()
{
  std::string s = g_status;
  if (g_text.state == 1)
    s += ", words on";
  else if (g_text.state == 2)
    s += ", no words (text routine not found)";
  return s;
}
}
