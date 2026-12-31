// Your body camera's footage (footage.h). The camera is a plugin's (the LPDFR Body Camera, or any other: sdk/lpdfr's
// bodyCamera): it says when it records and how much it keeps from before that. What happens in front of it is noted here as
// it happens: a car that comes at you, a gun in somebody's hand, your warning, your shot, the ambulance. When somebody
// complains, the part around that moment is cut out, if it was on tape, and goes with the complaint (footagerules.h).
//
// The officers with you wear one as well when the plugin says so: what yours missed, theirs may have.
//
// A few pictures go with it: the game's own picture at that moment, saved by ViceHook as a PNG in mods\lpdfr\bodycam. They're
// only looked at on your MDT, and deleted when no complaint needs them any more. lpdfr.ini: bodycam_pictures = 0 takes none.
#include "footage.h"

#include "affairs.h"
#include "police.h"

#include <ctime>

namespace footage
{
namespace
{
using footagerules::Moment;
using footagerules::Reel;
using footagerules::Seen;

constexpr uint64_t kIsShooting = 0x32F80E5ECB9E97D7ull; // IS_PED_SHOOTING, as scene.cpp
constexpr uint64_t kHeldWeapon = 0xA8FED2547BDA3A0Full;
constexpr uint64_t kFreeAiming = 0xB41E31626C906982ull;    // IS_PLAYER_FREE_AIMING
constexpr uint64_t kControlNormal = 0xACD84A9C13C36472ull; // GET_CONTROL_NORMAL
constexpr uint32_t kTasers[] = {0xF591E1D5u, 0x5BCC9B46u};
constexpr double kForget = 900.0;   // seconds
constexpr float kOfficerSees = 30.f; // metres

Camera g_cam;
Reel g_yours, g_theirs; // the officers with you
std::vector<Moment> g_moments;

struct Incident
{
  long long id = 0;
  double at = 0;
  uint64_t who = 0;
  Vector3 place{};
  bool force = false, worn = false, officerSaw = false, left = false;
  std::string said; // for the log
};
std::vector<Incident> g_incidents;

struct Still
{
  int id = 0, request = 0;
  std::string name;
  double at = 0;
  bool ready = false, failed = false, used = false;
};
std::vector<Still> g_stills;
int g_nextStill = 1, g_failed = 0;
double g_stillAt = -100;
bool g_pictures = true, g_loaded = false;
double g_next = 0;

uint64_t nameOf(const Ped& p)
{
  return p.valid() ? core::mix64(p.a) ^ p.b : 0;
}

bool active()
{
  return g_cam.there && affairs::on();
}

void set(bool on, bool there, Reel* reel, double now)
{
  reel->set(on && there, now, g_cam.buffered);
}

// ---- The pictures ----
std::wstring folder()
{
  return core::dataDir() + L"bodycam\\";
}

std::wstring wide(const std::string& s)
{
  std::wstring w(s.size(), L'\0');
  w.resize(size_t(std::max(0, MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), int(w.size())))));
  return w;
}

void removeFile(const std::string& name)
{
  if (name.rfind("still-", 0) == 0)
    DeleteFileW((folder() + wide(name)).c_str());
}

// Newer than the ViceHook this is built against (0.21): looked up.
using CaptureFn = int (*)(const char*, BOOL);
using CaptureStateFn = int (*)(int);
template <class F> F hook(const char* name)
{
  return reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), name)));
}

// The game's picture as it is now, without anything drawn on it. The id of it, -1 for none.
int picture(Seen what, double now)
{
  bool urgent = false;
  if (!g_pictures || g_failed >= 2 || !footagerules::picture(what, &urgent) || now - g_stillAt < (urgent ? footagerules::kUrgentGap : footagerules::kStillGap))
    return -1;
  static const CaptureFn s_capture = hook<CaptureFn>("captureScreen");
  if (!s_capture)
    return -1;
  if (g_stills.size() >= footagerules::kStills)
  {
    const auto old = std::find_if(g_stills.begin(), g_stills.end(), [](const Still& s) { return !s.used && (s.ready || s.failed); });
    if (old == g_stills.end())
      return -1;
    removeFile(old->name);
    g_stills.erase(old);
  }
  CreateDirectoryW(folder().c_str(), nullptr);
  Still s;
  s.id = g_nextStill++;
  s.at = now;
  s.name = core::fmt("still-%lld-%d.png", (long long)std::time(nullptr), s.id);
  s.request = s_capture((core::toUtf8(folder()) + s.name).c_str(), FALSE);
  g_stillAt = now;
  if (s.request <= 0)
  {
    if (++g_failed >= 2)
      core::log("footage: ViceHook can't save the game's picture here (ViceHook.log says why): no stills from now on");
    return -1;
  }
  g_stills.push_back(s);
  return s.id;
}

void stillsTick(double now)
{
  static const CaptureStateFn s_state = hook<CaptureStateFn>("captureScreenState");
  for (Still& s : g_stills)
  {
    if (s.ready || s.failed)
      continue;
    const int state = s_state ? s_state(s.request) : -1;
    s.ready = state == 1;
    s.failed = state < 0 || (state == 0 && now - s.at > 15.0);
    if (s.failed)
      core::log("footage: the picture %s didn't come out", s.name.c_str());
    if (s.failed && ++g_failed >= 2)
      core::log("footage: no stills from now on");
    if (s.ready)
      g_failed = 0;
  }
}

Still* find(int id)
{
  for (Still& s : g_stills)
    if (s.id == id)
      return &s;
  return nullptr;
}

// ---- What happens in front of it ----
void shots()
{
  static bool s_pulled = true; // the trigger, in the last frame
  const Ped me = game::me();
  const uint32_t held = game::has(kHeldWeapon) ? uint32_t(vh::invoke<uint64_t>(kHeldWeapon, me)) : 0;
  const bool taser = std::find(std::begin(kTasers), std::end(kTasers), held) != std::end(kTasers);
  if (game::has(kIsShooting) && (vh::invoke<uint64_t>(kIsShooting, me) & 0xFF))
    return saw(taser ? Seen::Taser : Seen::Shot);
  // (Should the game not count the taser as shooting: it's in your hand, you aim, and you pull the trigger.)
  static const Hash s_attack = Hash(core::joaat("INPUT_ATTACK"));
  const bool pulled = !taser || !game::has(kControlNormal) || vh::invoke<float>(kControlNormal, 0, s_attack) > 0.5f, was = s_pulled;
  s_pulled = pulled;
  if (taser && pulled && !was && game::has(kFreeAiming) && (vh::invoke<uint64_t>(kFreeAiming, game::playerId()) & 0xFF))
    saw(Seen::Taser);
}

void around(double now)
{
  for (const Ped& p : contacts::gaveUpAway(-1.f))
    if (contacts::gaveUp(p))
      saw(Seen::GaveUp, p);
  if (backup::emsCount() > 0)
    saw(Seen::Medics);
  if (Vehicle car; lightbar::driven(&car) > 0)
    saw(Seen::Responding);
  for (Incident& i : g_incidents)
    if (i.force && !i.left && now - i.at > 40.0 && now - i.at < 130.0 && backup::emsCount() == 0 && !pursuit::active() && !scene::gunfight() &&
        game::dist2d(game::pos(game::me()), i.place) > 60.f)
    {
      i.left = true;
      if (!(footagerules::watch(g_moments, g_yours, i.at, i.who).facts & iarules::kMedics))
        saw(Seen::Left);
    }
}
} // namespace

void camera(const Camera& c)
{
  const double now = core::now();
  const bool was = g_cam.there;
  g_cam = c;
  set(c.recording, c.there, &g_yours, now);
  set(c.officersRecording && c.officers, c.there, &g_theirs, now);
  if (was != c.there)
    core::log("footage: a body camera is %s, the officers' %s", c.there ? "on" : "gone", c.there && c.officers ? "too" : "not");
}

bool recording()
{
  return g_cam.there && g_yours.rolling();
}

bool officersRecording()
{
  return g_cam.there && g_theirs.rolling();
}

void saw(Seen what, const Ped& who)
{
  if (!active())
    return;
  const double now = core::now();
  const int at = footagerules::note(&g_moments, what, nameOf(who), now);
  if (at >= 0)
    g_moments[size_t(at)].still = picture(what, now);
}

void mark(long long id, const Ped& victim, bool force)
{
  if (!active())
    return;
  const double now = core::now();
  Incident i;
  i.id = id;
  i.at = now;
  i.who = nameOf(victim);
  i.place = game::pos(victim);
  i.force = force;
  i.worn = true;
  // Somebody who's only hurt is known a few seconds later: it was when you hit them.
  if (force && !game::dead(victim))
    for (const Moment& m : g_moments)
      if (m.what == Seen::Hit && m.who == i.who && now - m.at < 12.0)
      {
        i.at = m.at;
        break;
      }
  std::vector<Ped> officers = backup::officers();
  if (partner::present())
    officers.push_back(partner::ped());
  for (const Ped& o : officers)
    i.officerSaw = i.officerSaw || (game::exists(o) && !game::dead(o) && game::dist(game::pos(o), i.place) < kOfficerSees && game::clearLos(o, victim));
  Moment m;
  m.at = m.last = i.at, m.what = Seen::Down, m.who = i.who;
  m.still = picture(Seen::Down, now);
  // (In order: it may lie a few seconds back.)
  g_moments.insert(std::upper_bound(g_moments.begin(), g_moments.end(), m, [](const Moment& a, const Moment& b) { return a.at < b.at; }), m);
  g_incidents.push_back(i);
  if (g_incidents.size() > 24)
    g_incidents.erase(g_incidents.begin());
}

void attach(iarules::Allegation* a)
{
  Incident* i = nullptr;
  for (Incident& k : g_incidents)
    if (k.id == a->id)
      i = &k;
  if (!i)
    return;
  footagerules::Cut cut = footagerules::watch(g_moments, g_yours, i->at, i->who);
  if (!cut.facts && i->officerSaw)
    if (cut = footagerules::watch(g_moments, g_theirs, i->at, i->who); cut.facts)
      cut.facts |= iarules::kOtherCamera;
  if (!cut.facts)
  {
    if (i->worn && !(a->facts & iarules::kOnCamera))
      a->facts |= iarules::kCameraOff;
    if (i->said.empty())
      core::log("footage: %s: nobody's camera has it", a->what.c_str());
    i->said = "nothing";
    return;
  }
  a->facts = (a->facts & ~(iarules::kCameraOff | iarules::kOtherCamera | iarules::kProvoked | iarules::kGaveUp | iarules::kGunfight)) | cut.facts;
  a->camera = footagerules::write(cut.shown);
  std::string stills;
  int count = 0;
  for (const Moment& m : cut.shown)
  {
    // (The pictures are what you saw: with another officer's footage there are none.)
    Still* s = m.still >= 0 && count < 4 && !(cut.facts & iarules::kOtherCamera) ? find(m.still) : nullptr;
    if (!s || s->failed)
      continue;
    stills += (stills.empty() ? "" : ",") + std::to_string(int(m.at < 0 ? m.at - 0.5 : m.at + 0.5)) + "=" + s->name;
    s->used = true;
    ++count;
  }
  if (!stills.empty())
    a->stills = stills;
  const std::string said = a->camera + core::fmt(" facts %u, %d picture(s)", cut.facts, count);
  if (said != i->said)
    core::log("footage: %s: on %s camera: %s", a->what.c_str(), cut.facts & iarules::kOtherCamera ? "another officer's" : "your", said.c_str());
  i->said = said;
}

std::vector<Picture> pictures(const std::string& stills)
{
  std::vector<Picture> out;
  for (const std::string& one : iarules::cut(stills, ','))
  {
    const size_t at = one.find('=');
    if (at == std::string::npos || one.compare(at + 1, 6, "still-") != 0 || one.find_first_of("\\/:", at) != std::string::npos)
      continue;
    out.push_back({std::atoi(one.c_str()), core::toUtf8(folder()) + one.substr(at + 1)});
  }
  return out;
}

void keep(const std::vector<std::string>& stills)
{
  std::string all;
  for (const std::string& s : stills)
    all += s + ",";
  const double now = core::now();
  // (One from the last minutes may still be asked for.)
  for (Still& s : g_stills)
    s.used = all.find(s.name) != std::string::npos;
  const auto fresh = [&](const std::string& name) {
    return std::any_of(g_stills.begin(), g_stills.end(), [&](const Still& s) { return s.name == name && now - s.at < 300.0; });
  };
  WIN32_FIND_DATAW f{};
  const HANDLE h = FindFirstFileW((folder() + L"still-*.png").c_str(), &f);
  if (h == INVALID_HANDLE_VALUE)
    return;
  int gone = 0;
  do
  {
    const std::string name = core::toUtf8(f.cFileName);
    if (all.find(name) != std::string::npos || fresh(name))
      continue;
    removeFile(name);
    g_stills.erase(std::remove_if(g_stills.begin(), g_stills.end(), [&](const Still& s) { return s.name == name; }), g_stills.end());
    ++gone;
  } while (FindNextFileW(h, &f));
  FindClose(h);
  if (gone > 0)
    core::log("footage: %d old picture(s) deleted", gone);
}

void tick(double now)
{
  if (!g_loaded)
  {
    g_loaded = true;
    core::Ini ini;
    ini.load(core::iniPath());
    g_pictures = ini.geti("bodycam_pictures", 1) != 0;
  }
  if (!active())
    return;
  shots();
  if (now < g_next)
    return;
  g_next = now + 0.5;
  around(now);
  stillsTick(now);
  while (!g_moments.empty() && now - g_moments.front().last > kForget)
    g_moments.erase(g_moments.begin());
  if (g_moments.size() > 500)
    g_moments.erase(g_moments.begin(), g_moments.begin() + 100);
}

void clear()
{
  g_moments.clear();
  g_incidents.clear();
  g_yours.clear();
  g_theirs.clear();
  g_cam.recording = g_cam.officersRecording = false; // (the plugin says so again)
}
} // namespace footage
