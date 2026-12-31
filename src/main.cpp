#include "affairs.h"
#include "airlight.h"
#include "bare.h"
#include "codefive.h"
#include "codefour.h"
#include "drivetest.h"
#include "escort.h"
#include "evidence.h"
#include "evidencepages.h"
#include "evidencescene.h"
#include "footage.h"
#include "handsup.h"
#include "onfoot.h"
#include "arrestscene.h"
#include "mdt.h"
#include "mimic.h"
#include "meeting.h"
#include "panelrules.h"
#include "police.h"
#include "hud.h"
#include "radio.h"
#include "repair.h"
#include "shiftscreen.h"
#include "sobriety.h"
#include "threats.h"
#include "booking.h"
#include "fleet.h"
#include "curtain.h"
#include "lang.h"
#include "mainmenu.h"
#include "offroad.h"
#include "api.h"
#include "witness.h"
#include "xpbar.h"

HMODULE g_module = nullptr;

namespace
{
// The game can load a plugin twice (straight from mods and as ViceHook's reloadable copy).
// All copies share this block: the newest copy that started owns the game, the others idle.
struct Shared
{
  volatile LONGLONG owner;
  volatile LONG blips[64];
  volatile uint64_t uniform[8];
};
Shared* g_shared = nullptr;
HANDLE g_mapping = nullptr;
LONGLONG g_token = 0;

bool attach()
{
  wchar_t name[64];
  swprintf(name, 64, L"Local\\LPDFR.Shared.%lu", GetCurrentProcessId());
  g_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), name);
  if (!g_mapping)
    return false;
  g_shared = static_cast<Shared*>(MapViewOfFile(g_mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
  return g_shared != nullptr;
}

bool owner()
{
  return g_shared && g_shared->owner == g_token;
}

// Nothing in here waits: it also runs in the handler before a reload, where a script can't.
void shutdownWorld()
{
  shiftscreen::clear(); // first: you're yourself again, where you stood
  threats::clear();
  footage::clear();
  evidencescene::clear();
  evidencepages::clear();
  evidence::clear();
  repair::clear();
  mdt::clear();
  ambient::clear();
  dispatch::clear();
  criminals::clear();
  town::clear();
  street::clear();
  drivetest::clear();
  tactics::clear();
  k9::clear();
  k9partner::clear();
  partner::clear();
  pursuit::clear();
  transport::clear();
  escort::clear();
  handsup::clear();
  onfoot::clear();
  sobriety::clear();
  codefour::clear();
  codefive::clear();
  arrestscene::clear();
  coroner::clear();
  fire::clear();
  tow::clear();
  shouldermic::clear();
  witness::clear();
  holster::clear();
  weaponparts::clear();
  radar::clear();
  elights::clear();
  scene::clear();
  callouts::clear();
  backup::clear();
  contacts::clearAll();
  if (duty::on())
    duty::set(false);
  duty::shutdown();
  motorpool::shutdown();
  fleet::clear(); // after everyone who asked for a car: what is still being built is nobody's by now
  lightbar::clear();
}

// Where LPDFR's time goes each frame: every 30 s the average and worst frame, and the parts that cost the most,
// go to lpdfr.log ("perf: ..."). Measured around each part of the script's loop, without the time spent waiting for the
// game (WAIT, game::waitFrame).
namespace Perf
{
struct Slot
{
  const char* name;
  double total = 0, worst = 0;
};
std::vector<Slot> g_slots;
LARGE_INTEGER g_freq{}, g_frameStart{};
double g_frameTotal = 0, g_frameWorst = 0, g_nextReport = 0;
int g_frames = 0, g_menuFrames = 0;
int* g_kept = nullptr; // frames drawn by the second fiber (hudKeeper)
int g_gameSlow = 0;         // long frames that weren't LPDFR's, and the longest
double g_gameLongest = 0, g_waitedAtStart = 0;
const char* g_heavyName = nullptr; // the costliest section of this frame, and its time
double g_heavyMs = 0;

double ms(LARGE_INTEGER a, LARGE_INTEGER b)
{
  return double(b.QuadPart - a.QuadPart) * 1000.0 / double(g_freq.QuadPart);
}

void add(const char* name, double v)
{
  if (v > g_heavyMs)
    g_heavyMs = v, g_heavyName = name;
  for (Slot& s : g_slots)
    if (s.name == name)
    {
      s.total += v;
      s.worst = std::max(s.worst, v);
      return;
    }
  g_slots.push_back({name, v, v});
}

// Long frames: the time from one script frame to the next (the game's whole frame, LPDFR's work and the game's).
// One over 120 ms is logged when LPDFR had a part in it (5 ms or more); the game's own are only counted.
LARGE_INTEGER g_lastStart{};
double g_nextSlowLog = 0;

void frameStart()
{
  if (!g_freq.QuadPart)
    QueryPerformanceFrequency(&g_freq);
  QueryPerformanceCounter(&g_frameStart);
  if (g_lastStart.QuadPart)
  {
    const double gap = ms(g_lastStart, g_frameStart) - (game::waited() - g_waitedAtStart);
    const double now = core::now();
    if (gap > 120.0 && g_heavyMs < 5.0)
    {
      ++g_gameSlow;
      g_gameLongest = std::max(g_gameLongest, gap);
    }
    else if (gap > 120.0 && now >= g_nextSlowLog)
    {
      g_nextSlowLog = now + 0.5;
      core::log("slow frame: %.0f ms (LPDFR before it: %s %.1f ms)", gap, g_heavyName ? g_heavyName : "-", g_heavyMs);
    }
  }
  g_lastStart = g_frameStart;
  g_waitedAtStart = game::waited();
  g_heavyName = nullptr;
  g_heavyMs = 0;
}

void frameEnd(double now)
{
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  const double f = ms(g_frameStart, t) - (game::waited() - g_waitedAtStart);
  g_frameTotal += f;
  g_frameWorst = std::max(g_frameWorst, f);
  ++g_frames;
  g_menuFrames += ui::isOpen() ? 1 : 0;
  if (g_nextReport == 0)
    g_nextReport = now + 30.0;
  if (now < g_nextReport || g_frames == 0)
    return;
  std::sort(g_slots.begin(), g_slots.end(), [](const Slot& a, const Slot& b) { return a.total > b.total; });
  std::string top;
  for (size_t i = 0; i < g_slots.size() && i < 10 && g_slots[i].total / g_frames >= 0.03; ++i)
    top += core::fmt(" %s %.2f (worst %.1f)", g_slots[i].name, g_slots[i].total / g_frames, g_slots[i].worst);
  // The game's frame rate too (script frames a second), and how many of them had the menu open, to tell a slow
  // game from a slow menu.
  core::log("perf: %.2f ms a frame on average, worst %.1f ms, over %d frames (%.0f fps, menu open in %d%s%s); most:%s",
            g_frameTotal / g_frames, g_frameWorst, g_frames, double(g_frames) / 30.0, g_menuFrames,
            g_gameSlow ? core::fmt(", the game's own long frames %d, the longest %.0f ms", g_gameSlow, g_gameLongest).c_str() : "",
            g_kept && *g_kept ? core::fmt(", HUD kept up through %d frames of waiting", *g_kept).c_str() : "", top.c_str());
  if (g_kept)
    *g_kept = 0;
  g_gameSlow = 0;
  g_gameLongest = 0;
  g_slots.clear();
  g_frameTotal = g_frameWorst = 0;
  g_frames = g_menuFrames = 0;
  g_nextReport = now + 30.0;
}

struct Scope
{
  const char* name;
  LARGE_INTEGER t0;
  double waited0;
  explicit Scope(const char* n) : name(n), waited0(game::waited())
  {
    QueryPerformanceCounter(&t0);
  }
  ~Scope()
  {
    LARGE_INTEGER t1;
    QueryPerformanceCounter(&t1);
    add(name, ms(t0, t1) - (game::waited() - waited0));
  }
};
}
#define PERF(name, expr)                                                                                               \
  do                                                                                                                   \
  {                                                                                                                    \
    Perf::Scope perfScope_(name);                                                                                      \
    expr;                                                                                                              \
  } while (0)

// Their commands, over the police menu's first page.
void openInteraction(const Ped& p)
{
  mainmenu::open();
  contacts::openFor(p);
}

// Someone in a car you could pull over: also a call's suspect (known, but nobody has stopped them yet).
bool canPullOver(const Ped& p)
{
  return p.valid() && game::inVehicle(p) && !contacts::isStopped(p) && !contacts::inCustody(p) && !pursuit::involves(p);
}

// Hotkeys: interact, traffic stop and radio work with the menu open or closed.
void handleKeys()
{
  if (!duty::on())
  {
    if (ui::isOpen() || shiftscreen::up())
      return; // (you're choosing it right now)
    if (input::pressed(input::Action::Interact) || input::pressed(input::Action::Traffic) ||
        input::pressed(input::Action::Radio))
      core::notify("Go on duty first: open the menu (%s) and choose Go on duty.",
                   input::prompt(input::Action::Menu).c_str());
    return;
  }
  const Ped self = game::me();
  if (input::pressed(input::Action::Interact))
  {
    const Ped target = contacts::interactionTarget();
    const Ped driver = contacts::stoppedDriverNear(25.f);
    if (target.valid())
      openInteraction(target);
    else if (driver.valid())
      openInteraction(driver);
    else
      core::notify("Nobody to talk to: face a person, aim at them, or drive behind a car.");
  }
  // (copying first: asking for a press uses it up, and the pull-over below would never see it.)
  if (Ped copies; contacts::copying(&copies) && input::pressed(input::Action::Traffic))
    contacts::stopThere(copies);
  else if (input::pressed(input::Action::Traffic))
  {
    const Ped target = contacts::interactionTarget();
    const Ped driver = contacts::stoppedDriverNear(game::inVehicle(self) ? 80.f : 25.f);
    if (canPullOver(target))
      contacts::stop(target);
    else if (target.valid() && contacts::isStopped(target))
      openInteraction(target);
    else if (driver.valid())
      openInteraction(driver);
    else
      core::notify(game::inVehicle(self) ? "No car in front of you to pull over." : "No traffic stop near you.");
  }
  if (input::pressed(input::Action::Radio))
  {
    // (A call that came up as you were pressing: the press was for backup. Once more takes the call.)
    if (callouts::pending() && callouts::offeredFor() >= 0.8)
      callouts::accept();
    else
    {
      if (callouts::pending())
        core::log("radio key: the call had been up for %.1f s, the page for backup opens instead", callouts::offeredFor());
      mainmenu::openUnits();
    }
  }
}

// Someone lying dead that you're looking at, close by (the living are found by contacts).
Ped downedTarget()
{
  Ped best;
  float bestOff = 0.22f; // of the screen, from its middle
  for (const Ped& p : game::nearbyPeds(10.f, 32))
  {
    if (!game::exists(p) || !game::dead(p) || !game::isHuman(p) || (backup::pronounced(p) && !coroner::enabled()))
      continue;
    float x = 0, y = 0;
    if (!game::screenPos(game::pos(p), &x, &y))
      continue;
    const float off = std::fabs(x - 0.5f) + std::fabs(y - 0.5f) * 0.6f;
    if (off < bestOff)
      bestOff = off, best = p;
  }
  return best;
}

// How far from the middle of the screen someone is (big: not in view).
float offCentre(const Ped& p)
{
  float x = 0, y = 0;
  if (!game::screenPos(game::pos(p), &x, &y))
    return 1e9f;
  return std::fabs(x - 0.5f) + std::fabs(y - 0.5f) * 0.6f;
}

// A backup officer you're looking at, close by.
Ped officerTarget()
{
  Ped best;
  float bestOff = 0.22f;
  for (const Ped& p : backup::officers())
  {
    if (game::distTo(p) > 8.f || !backup::canDismiss(p))
      continue;
    const float off = offCentre(p);
    if (off < bestOff)
      bestOff = off, best = p;
  }
  return best;
}

// Hold LT (or the right mouse button) on someone close: LPDFR's command list for them on the right of the
// screen. D-pad up / down (arrows) picks a command, A (Enter or 3) does it, d-pad right opens the full menu.
void handleContext()
{
  static Ped s_for;
  static int s_selected = 0;
  static std::string s_label; // the command picked, as it was last shown
  static bool s_none = false; // there was nothing but "More..." for them
  static panelrules::Guard s_guard;
  const Ped self = game::me();
  const double now = core::now();

  Ped facing;
  // (Not in the dark of a repair: nobody can see what the list would do.)
  if (duty::on() && !ui::isOpen() && !repair::up() && !input::screenTaken() && !game::inVehicle(self) && input::contextHeld() &&
      !scene::fistfight())
  {
    const Ped t = contacts::interactionTarget();
    if (t.valid() && game::distTo(t) < 20.f)
      facing = t;
    else if (!t.valid())
      facing = downedTarget();
    // Your backup officer, when they are what you're looking at.
    const Ped cop = officerTarget();
    if (cop.valid() && (!facing.valid() || offCentre(cop) < offCentre(facing)))
      facing = cop;
  }
  // Chasing someone on foot: no panel. The button is for bringing them down, or for ordering them to stop.
  if (facing.valid())
  {
    float nearest = 1e9f;
    for (const Ped& r : pursuit::runnersOnFoot())
      nearest = std::min(nearest, game::distTo(r));
    panelrules::Facing f;
    f.runner = pursuit::involves(facing);
    f.onFoot = !game::inVehicle(facing);
    f.yours = contacts::isStopped(facing) || contacts::inCustody(facing);
    f.away = game::distTo(facing);
    if (!panelrules::shows(f, nearest))
    {
      if (f.runner)
        contacts::offerSurrender(facing);
      s_guard.changed(now); // (they give up and the panel comes: not with the press that was meant to tackle them)
      facing = Ped{};
    }
  }
  std::vector<contacts::ContextAction> acts = prompt::take(); // first: what you're being asked right now
  input::setContextMode(facing.valid());
  if (facing != s_for)
  {
    if (s_for.valid() && facing.valid())
      s_guard.changed(now); // (someone else stepped into view)
    s_for = facing;
    s_selected = 0;
    s_none = false;
    s_label.clear();
  }
  if (!facing.valid())
    return;

  const bool officer = backup::canDismiss(facing);
  if (officer)
  {
    if (contacts::custodyCount() > 0 && !transport::allTaken())
      acts.push_back({"Take my prisoners in", [] { transport::call(); }});
    acts.push_back({"Release this unit", [p = facing] { backup::dismissUnit(p); }});
    acts.push_back({"Release all units", [] { backup::dismiss(true); }});
  }
  else if (game::dead(facing))
    acts.push_back({backup::pronounced(facing) ? "Call the coroner" : "Call medic", [p = facing] { backup::medic(p); }});
  else
    for (contacts::ContextAction& a : contacts::contextActions(facing))
      acts.push_back(std::move(a));
  const bool body = officer || game::dead(facing); // a body or your own officer has no full menu
  const int n = int(acts.size()) + (body ? 0 : 1); // the commands, then "More..."
  auto labelOf = [&](int i) { return i < int(acts.size()) ? acts[size_t(i)].label : std::string("More..."); };
  // The list changes as you learn more about them: the highlight stays on its command. If that one is gone, a press
  // meant for it does nothing.
  // (While somebody is being cuffed or searched there's only "More...": the highlight doesn't hold on to that one, it's
  // back on the first command afterwards.)
  if (s_none && !acts.empty())
    s_guard.changed(now);
  s_none = !body && acts.empty();
  bool gone = !s_label.empty();
  for (int i = 0; i < n && gone; ++i)
    if (labelOf(i) == s_label)
      s_selected = i, gone = false;
  s_selected = std::max(0, std::min(n - 1, s_selected));
  if (input::contextPressed(0) || input::contextPressed(1))
  {
    s_selected = (s_selected + n - 1) % n;
    radio::sfx(radio::Sfx::Move);
  }
  if (input::contextPressed(4))
  {
    s_selected = (s_selected + 1) % n;
    radio::sfx(radio::Sfx::Move);
  }
  if (gone)
    s_guard.changed(now);
  const bool pressed = input::contextPressed(2), doIt = pressed && s_guard.ready(now);
  if (pressed && !doIt)
    core::log("command panel: a press left out, the list had just changed (now \"%s\")", labelOf(s_selected).c_str());
  s_label = s_none ? std::string() : labelOf(s_selected);
  const bool more = !body && input::contextPressed(3);

  std::vector<std::pair<std::string, std::string>> rows;
  for (const auto& a : acts)
    rows.push_back({"", a.label});
  if (!body)
    rows.push_back({"", "More..."});
  std::string doing = officer ? backup::doing(facing) : contacts::status(facing);
  if (officer && doing.empty())
    doing = "With you";
  ui::commandPanel(officer ? std::string("Backup officer") : persona::name(facing), doing, rows, s_selected);
  const std::pair<std::string, const char*> hints[] = {
      {input::contextMoveHint(), "Choose"},
      {input::contextHint(2), "Do it"},
      {body ? std::string() : input::contextHint(3), "Full menu"}};
  for (const auto& h : hints)
    if (!h.first.empty()) // (an action with no button of its own)
      ui::hintRaw(h.first, h.second);

  if (more || (!body && doIt && s_selected == n - 1))
  {
    radio::sfx(radio::Sfx::Open);
    openInteraction(facing);
  }
  else if (doIt)
  {
    radio::sfx(radio::Sfx::Select);
    core::log("command panel: \"%s\" for %s", acts[size_t(s_selected)].label.c_str(), game::ref(facing).c_str());
    acts[size_t(s_selected)].run();
  }
}

// The person you'd talk to gets a marker over their head (on foot, on duty).
// Name plates: over the person you'd talk to, and over everyone on the call you're on (on the edge of the
// screen when they're out of view), so you can find who you're meant to deal with.
struct Tagged
{
  Ped ped;
  ui::Plate plate;
  bool onCall = false; // on the call: shown on the screen's edge too
};
std::vector<Tagged> g_plates;

// Who has a plate and what it says: worked out seven times a second.
void findPlates()
{
  g_plates.clear();
  if (!duty::on() || ui::isOpen())
    return;
  const bool driving = game::inVehicle(game::me());
  const Ped t = driving ? Ped{} : contacts::interactionTarget();
  std::vector<callouts::Person> people = callouts::people();
  for (const callouts::Person& who : meeting::people()) // (someone who remembers you)
    people.push_back(who);
  for (const callouts::Person& who : witness::people()) // (somebody who saw what you did)
    people.push_back(who);

  auto plateFor = [&](const Ped& p, const callouts::Person* cp) {
    ui::Plate pl;
    pl.name = persona::name(p);
    pl.focus = p == t;
    if (cp)
    {
      pl.tag = cp->tag;
      pl.sub = cp->sub;
      pl.accent = cp->accent;
    }
    else if (contacts::inCustody(p))
      pl.tag = "CUSTODY", pl.sub = contacts::status(p), pl.accent = ui::kGrey;
    else if (pursuit::involves(p))
      pl.tag = "FLEEING", pl.sub = "Stop them", pl.accent = ui::kRed;
    else if (contacts::known(p))
      pl.sub = contacts::status(p), pl.accent = ui::kAmber;
    else
      pl.key = input::prompt(input::Action::Interact), pl.sub = "Talk";
    if (pl.focus && cp)
      pl.key = input::prompt(input::Action::Interact), pl.sub = "Talk  \xC2\xB7  " + pl.sub;
    return pl;
  };

  bool targetIn = false;
  for (const callouts::Person& cp : people)
  {
    g_plates.push_back({cp.ped, plateFor(cp.ped, &cp), true});
    targetIn = targetIn || cp.ped == t;
  }
  if (!targetIn && t.valid())
    g_plates.push_back({t, plateFor(t, nullptr), false});
  // Whoever runs from you on foot, while one of you sees them.
  for (const Ped& p : pursuit::seenOnFoot())
  {
    const auto it = std::find_if(g_plates.begin(), g_plates.end(), [&](const Tagged& o) { return o.ped == p; });
    if (it == g_plates.end())
      g_plates.push_back({p, plateFor(p, nullptr), true});
    else
      it->onCall = true;
  }
}

// Drawn every frame, where they are now.
void drawPlates()
{
  if (g_plates.empty() || !duty::on() || ui::isOpen())
    return;
  // Above the head, a little higher than the hair.
  auto draw = [&](const Ped& p, const ui::Plate& pl) {
    float x = 0, y = 0;
    if (game::screenPos(game::offset(p, 0.f, 0.f, 1.05f), &x, &y))
    {
      ui::nameplate(x, y, pl);
      return true;
    }
    return false;
  };
  const Vector3 cam = game::camPos(), fwd = game::camForward();
  for (Tagged& tag : g_plates)
  {
    if (!game::exists(tag.ped))
      continue;
    const float d = game::distTo(tag.ped);
    ui::Plate& pl = tag.plate;
    pl.distance = d;
    if (!tag.onCall)
    {
      if (d <= 25.f)
        draw(tag.ped, pl);
      continue;
    }
    if (d > 250.f || (d < 120.f && draw(tag.ped, pl)))
      continue;
    // Out of view (or far): a chip on the screen's edge in their direction.
    const Vector3 at = game::pos(tag.ped);
    const float dx = at.x - cam.x, dy = at.y - cam.y;
    const float fx = fwd.x, fy = fwd.y;
    const float angle = std::atan2(fx * dy - fy * dx, fx * dx + fy * dy); // anticlockwise from ahead
    ui::edgeMarker(-angle, pl);
  }
}

void drawTargetMarker(double now)
{
  static double s_next = 0;
  if (now >= s_next || !duty::on())
  {
    s_next = now + 0.15;
    findPlates();
  }
  drawPlates();
}

// Your light bar stays on when you get out. The game switches it off as you start getting out, so the
// state is remembered from the last few seconds you sat in the car, and the car is told to keep its
// engine running and its siren without a driver.
void keepLightBar(double now)
{
  constexpr uint64_t kSirenNoDriver = 0x4691430DE010F97Cull, kKeepEngine = 0x17C5DC7CEAB64580ull,
                     kMutedSirens = 0xA8F21F3C1960BF50ull;
  static Vehicle s_car;
  static bool s_inside = false;
  static double s_lastOn = -100, s_reapplyUntil = 0, s_nextReapply = 0;
  // Only police cars and other emergency vehicles: any other car is left as the game has it.
  static Vehicle s_seen;
  static bool s_emergency = false;
  Vehicle v = game::myVehicle();
  if (v != s_seen || !s_emergency)
  {
    constexpr uint64_t kLawVehicle = 0x1A222320871FDED3ull;
    if (v != s_seen)
      s_emergency = game::exists(v) && (fleet::madeHere(v) || v == duty::patrolCar() ||
                                        (game::has(kLawVehicle) && (vh::invoke<uint64_t>(kLawVehicle, v) & 0xFF)));
    s_emergency = s_emergency || (game::exists(v) && v == lightbar::car());
    s_seen = v;
  }
  if (!s_emergency)
    v = Vehicle{};
  if (game::exists(v))
  {
    if (!s_inside || v != s_car)
    {
      // Getting in: your car keeps its engine and lights when you leave it, and its siren is yours to sound.
      if (game::has(kKeepEngine))
        VEHICLE::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED(v, TRUE);
      if (game::has(kSirenNoDriver))
        AUDIO::SET_SIREN_WITH_NO_DRIVER(v, TRUE);
      // With the light bar stages on, the mute is theirs (muted while off, so the next tap is lights only).
      if (game::has(kMutedSirens) && !lightbar::active())
        vh::invoke<void>(kMutedSirens, v, FALSE);
      s_lastOn = -100;
    }
    s_inside = true;
    s_car = v;
    if (game::sirenOn(v))
      s_lastOn = now;
    else if (lightbar::active() && v == lightbar::car() && lightbar::stage() == 0)
      s_lastOn = -100; // (you switched them off yourself, just before you got out: they stay off)
    return;
  }
  if (s_inside)
  {
    s_inside = false;
    if (now - s_lastOn < 5.0 && game::exists(s_car) && !lightbar::offByPlugin())
    {
      s_reapplyUntil = now + 3.0;
      core::log("light bar: on when you got out, kept on");
    }
  }
  if (now < s_reapplyUntil && now >= s_nextReapply && game::exists(s_car))
  {
    s_nextReapply = now + 0.3;
    if (game::has(kSirenNoDriver))
      AUDIO::SET_SIREN_WITH_NO_DRIVER(s_car, TRUE);
    game::engine(s_car, true);
    fleet::lightsOnly(s_car);
  }
}

// The prompts for what you're facing: worked out seven times a second (it asks the game about everyone near you) and
// shown every frame.
std::vector<std::pair<std::string, std::string>> g_prompts;

void hint(input::Action a, const std::string& text)
{
  g_prompts.push_back({input::prompt(a), text});
}

void findHints()
{
  // Only what isn't on screen already: the status bar shows the respond key for a waiting call and where to book
  // prisoners, so neither is repeated here, and the menu key isn't shown all the time (only when it has something
  // for you here). One hint per key.
  const Ped self = game::me();
  if (pursuit::active() && pursuit::unitCount() < 4 && !callouts::pending())
    hint(input::Action::Radio, "Pursuit options");
  const Ped target = contacts::interactionTarget();
  bool trafficHint = false;
  if (game::inVehicle(self))
  {
    if (canPullOver(target))
    {
      hint(input::Action::Traffic, "Pull over " + persona::name(target));
      trafficHint = true;
    }
  }
  else if (target.valid() && !pursuit::involves(target) && game::distTo(target) < 20.f)
  {
    if (input::contextHeld())
      return; // the command panel is showing
    // The panel opens within 20 m (handleContext): no hint for someone it wouldn't open for.
    const std::string hold = input::holdLabel();
    if (!hold.empty())
      g_prompts.push_back({hold, "Commands: " + persona::name(target)});
  }
  const Ped driver = contacts::stoppedDriverNear(25.f);
  bool moving = false;
  const Ped loud = contacts::loudspeakerTarget(&moving);
  if (contacts::copying())
    hint(input::Action::Traffic, "Stop right there");
  else if (!trafficHint && game::inVehicle(self) && loud.valid())
    hint(input::Action::Traffic, moving ? "Traffic stop: tell them to stop there" : "Traffic stop: loudspeaker");
  else if (!trafficHint && driver.valid() && driver != target)
    hint(input::Action::Traffic, "Traffic stop");
  if (mdt::usable())
  {
    const bool keys = input::device() == input::Device::Keyboard;
    const std::string how = !keys ? mdt::padName() : mdt::key() ? input::keyName(mdt::key()) : std::string();
    if (!how.empty())
      g_prompts.push_back({how, "MDT"});
  }
  Vehicle car;
  if (!(contacts::custodyCount() > 0 && duty::canBook()) && contacts::vehicleToSearch(&car).valid())
    hint(input::Action::Menu, "Police menu: search the vehicle");
}

void addHints(double now)
{
  static double s_next = 0;
  static bool s_held = false;
  const bool held = input::contextHeld();
  if (!duty::showPrompts || ui::isOpen() || !duty::on())
  {
    g_prompts.clear();
    s_next = 0;
    return;
  }
  if (now >= s_next || held != s_held)
  {
    s_next = now + 0.15;
    s_held = held;
    g_prompts.clear();
    findHints();
  }
  for (const auto& p : g_prompts)
    ui::hintRaw(p.first, p.second);
}

hud::Status g_lastStatus;
double g_lastStatusAt = -100;

// At the station: an officer comes out for your prisoners once you've stopped (booking.cpp; lpdfr.ini booking_escort). FALSE
// when that's off, and when you've stood there a while and nobody came: then you book them in the menu.
int g_bookingEscort = -1; // -1: not read yet
bool officerComesOut()
{
  if (g_bookingEscort < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_bookingEscort = ini.geti("booking_escort", 1) != 0 && ini.geti("booking_walk_in", 1) != 0 ? 1 : 0;
  }
  static double s_stood = 0, s_asked = 0; // standing there since, and when this was last asked
  const double now = core::now();
  const Vehicle car = game::myVehicle();
  if (now - s_asked > 2.0 || (game::exists(car) && game::speed(car) > 0.5f))
    s_stood = now;
  s_asked = now;
  return g_bookingEscort == 1 && now - s_stood < 9.0;
}

// The status bar along the top (hud.cpp): who you are, what you're doing, the call or chase, your shift.
void findStatus()
{
  hud::Status s;
  s.unit = duty::shortName(duty::department());
  s.callsign = radio::callsign();
  s.shift = duty::shiftTime();
  s.custody = contacts::custodyCount();
  s.backup = backup::count();
  const Vector3 here = game::pos(game::me());
  uint32_t color = 0;
  const std::string chase = pursuit::hudLine(&color);
  std::string title, where;
  float dist = 0.f;
  bool code3 = false;
  const int call = callouts::status(&title, &dist, &where, &code3);
  std::string chaseTitle, chaseDetail;
  if (affairs::statusLine(&s.title, &s.where))
    s.state = hud::State::Busy;
  else if (!chase.empty() && pursuit::status(&chaseTitle, &chaseDetail))
  {
    s.state = hud::State::Pursuit;
    s.title = chaseTitle + "  \xC2\xB7  " + radio::district(here);
    s.where = chaseDetail;
  }
  else if (callouts::in1099())
  {
    // 10-99 until you say 10-8 (the police menu).
    s.state = hud::State::Emergency;
    s.title = "Shots fired: officer needs assistance";
    s.where = radio::district(here) + "  \xC2\xB7  go 10-8 from the police menu when it's over";
  }
  else if (call == 1)
  {
    s.state = hud::State::Dispatch;
    s.title = title;
    s.where = core::fmt("%s  \xC2\xB7  %s", where.c_str(), core::distance(dist).c_str());
    s.key = input::prompt(input::Action::Radio);
    s.code3 = code3;
  }
  else if (call >= 2)
  {
    s.state = call == 3 ? hud::State::OnScene : hud::State::EnRoute;
    s.title = title;
    s.where = core::fmt("%s  \xC2\xB7  %s", where.c_str(), core::distance(dist).c_str());
    s.code3 = code3;
    if (callouts::wrappingUp())
    {
      // The suspects are dealt with: what's left is to find out what happened.
      Vector3 scene;
      s.state = hud::State::OnScene;
      s.code3 = false;
      const std::string next = cases::nextStep();
      s.where = next.empty() ? std::string("Case still open") : "Still open: " + next;
      if (cases::wayBack(&scene))
      {
        s.where += "  \xC2\xB7  ";
        s.where += core::fmt("scene %s", core::distance(game::dist2d(scene, game::pos(game::me()))).c_str());
      }
    }
  }
  else if (bool traffic = false; contacts::stoppedCount(&traffic) > 0)
  {
    // 10-11 on a traffic stop; a felony stop or someone detained on foot otherwise. Dispatch holds your calls.
    s.state = hud::State::TrafficStop;
    const Ped driver = contacts::stoppedDriverNear(150.f);
    const std::string five = codefive::hudLine();
    if (driver.valid() && (contacts::highRisk(driver) || !five.empty()))
      s.title = "Code 5 stop: " + persona::name(driver);
    else if (traffic)
      s.title = driver.valid() ? "Traffic stop: " + persona::name(driver) : std::string("Traffic stop");
    else
    {
      const Ped who = contacts::voiceTarget();
      s.title = who.valid() && contacts::isStopped(who) ? "Detained: " + persona::name(who) : std::string("Person detained");
    }
    s.where = five.empty() ? radio::district(here) + "  \xC2\xB7  calls held" : five;
  }
  else if (contacts::custodyCount() > 0 && !transport::allTaken())
  {
    // 10-15: prisoners in custody (the hint line says where to book them).
    s.state = hud::State::Custody;
    s.title = contacts::custodyCount() == 1 ? std::string("Prisoner in custody")
                                            : core::fmt("%d prisoners in custody", contacts::custodyCount());
    s.where = radio::district(here) + "  \xC2\xB7  calls held";
  }
  else if (callouts::busy())
  {
    s.state = hud::State::Busy;
    s.title = "Busy: dispatch is holding your calls";
    s.where = radio::district(here);
  }
  else
  {
    s.state = hud::State::Patrol;
    s.title = "Patrolling " + radio::district(here);
    s.where = callouts::available() ? "Available for calls" : "Calls held";
  }
  const std::string signing = codefour::hudLine();
  const std::string testing = !signing.empty() ? signing : mimic::active() ? mimic::hudLine() : sobriety::hudLine();
  // Everybody on their way to you, two at most on the line.
  const std::string trans = transport::hudLine(), towing = tow::hudLine(),
                    coronerLine = coroner::hudLine(), fireLine = fire::hudLine();
  const auto joined = [](std::initializer_list<std::string> lines) {
    std::string out;
    int n = 0;
    for (const std::string& l : lines)
      if (!l.empty() && n++ < 2)
        out += (out.empty() ? "" : "  \xC2\xB7  ") + l;
    return out;
  };
  if (!testing.empty())
    s.hint = testing, s.hintColor = ui::kAmber;
  else if (s.custody && !transport::allTaken())
  {
    const std::string coming = booking::hudLine();
    s.hint = !coming.empty()      ? coming
             : !duty::canBook()   ? core::fmt("Take your suspects to %s (%s) or call a transport",
                                              duty::stationName().c_str(), duty::stationDistance().c_str())
             : officerComesOut() ? std::string("At the station: stop here, an officer comes out for them")
                                  : core::fmt("At the station: book your suspects in the menu (%s)",
                                              input::prompt(input::Action::Menu).c_str());
    s.hint = joined({s.hint, !towing.empty() ? towing : coronerLine});
    s.hintColor = duty::canBook() ? ui::kGreen : ui::kAmber;
  }
  else if (const std::string job = call >= 2 && chase.empty() && s.where.rfind("Still open", 0) != 0 ? callouts::hudLine(&color)
                                                                                                     : std::string();
           !job.empty()) // what to do on the call now: before who's coming (the fire crew waits for some of it)
    s.hint = job, s.hintColor = ui::kAmber;
  else if (const std::string coming = joined({trans, towing, coronerLine, fireLine}); !coming.empty())
    s.hint = coming, s.hintColor = coming == fireLine ? ui::kAmber : ui::kGrey;
  else if (std::string crime; ambient::status(&crime))
    s.hint = crime, s.hintColor = ui::kAmber;
  else if (const std::string lying = evidencescene::hint(); !lying.empty()) // (nothing more pressing)
    s.hint = lying, s.hintColor = ui::kGrey;
  mainmenu::lookCallOff();
  g_lastStatus = s;
  g_lastStatusAt = core::now();
}

// Worked out seven times a second, drawn every frame.
void drawStatusBar()
{
  if (core::now() - g_lastStatusAt >= 0.15)
    findStatus();
  if (!mdt::up())
    return hud::statusBar(g_lastStatus);
  // The MDT has it all on its own screen.
  mdt::Header h;
  h.unit = g_lastStatus.unit;
  h.department = duty::jurisdiction();
  h.callsign = g_lastStatus.callsign;
  h.shift = g_lastStatus.shift;
  h.state = hud::stateName(g_lastStatus.state);
  h.color = hud::stateColor(g_lastStatus.state);
  mdt::setHeader(h);
}

void drawHud()
{
  if (duty::on())
    drawStatusBar();
}

// The moment for the XP bar: on duty, nothing of LPDFR's open, and nobody to chase or to fight. What you earn meanwhile waits.
xpbar::Time g_barTime = xpbar::Time::Busy;
void findBarTime()
{
  const Ped self = game::me();
  g_barTime = curtain::aside() || input::screenTaken() ? xpbar::Time::Unseen
              : !duty::on() || !game::exists(self) || game::dead(self) || ui::isOpen() || mdt::up() || shiftscreen::up() || repair::up() ||
                      pursuit::active() || codefive::working() || scene::fistfight() || !scene::attackers().empty()
                  ? xpbar::Time::Busy
              : contacts::stoppedCount() > 0 ? xpbar::Time::Stop
                                             : xpbar::Time::Free;
}

// While the main script waits for the game (a model loading, people or a car being made, the way to the station): the
// HUD stays up, as it last was, and an open menu keeps the keys. Nothing of the modules is asked here: one of them is
// in the middle of its work.
bool g_drawn = false;    // the main script drew this frame
int g_keptFrames = 0;    // frames the second fiber drew in its place (the perf line says how many)

void drawWaiting()
{
  const bool taken = input::screenTaken(); // by a plugin: the keys are its, and none of this is drawn on it
  if (!taken)
    ui::keepFromGame();
  if (shiftscreen::up())
    shiftscreen::redraw();
  else if (repair::up())
    repair::redraw();
  else if (!taken && mdt::up())
    mdt::redraw();
  else if (!taken && duty::on() && core::now() - g_lastStatusAt < 30.0)
  {
    hud::statusBar(g_lastStatus);
    drawPlates();
  }
  hud::draw(core::now());
  xpbar::draw(core::now(), taken || curtain::aside() ? xpbar::Time::Unseen : g_barTime);
  if (!ui::isOpen() && !repair::up())
  {
    evidencepages::redraw();
    ui::drawHints();
  }
  g_drawn = true;
}

// Started with the game (auto_start=1, the default), or by typing lpdfr in the ViceHook console (` key).
// ViceHook writes every console line to ViceConsole.log, which is read here.
bool g_active = false;
bool g_running = false; // the player is in the world and the modules are loaded
long long g_consoleRead = -1;
double g_nextConsole = 0;

std::wstring consoleLog()
{
  return core::dataDir() + L"..\\ViceConsole.log";
}

// Returns the console commands typed since the last call.
std::vector<std::string> consoleCommands()
{
  std::vector<std::string> out;
  HANDLE h = CreateFileW(consoleLog().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE)
    return out;
  LARGE_INTEGER size{};
  GetFileSizeEx(h, &size);
  if (g_consoleRead < 0 || size.QuadPart < g_consoleRead)
    g_consoleRead = size.QuadPart; // start at the end: only lines typed from now on count
  if (size.QuadPart > g_consoleRead)
  {
    std::string text(size_t(size.QuadPart - g_consoleRead), '\0');
    LARGE_INTEGER at{};
    at.QuadPart = g_consoleRead;
    SetFilePointerEx(h, at, nullptr, FILE_BEGIN);
    DWORD got = 0;
    ReadFile(h, &text[0], DWORD(text.size()), &got, nullptr);
    text.resize(got);
    const size_t lastNl = text.find_last_of(char(10));
    if (lastNl != std::string::npos)
    {
      g_consoleRead += (long long)(lastNl + 1);
      size_t start = 0;
      while (start <= lastNl)
      {
        const size_t end = text.find(char(10), start);
        std::string line = text.substr(start, end - start);
        start = end + 1;
        const size_t prompt = line.find("] > ");
        if (prompt == std::string::npos)
          continue;
        std::string cmd = line.substr(prompt + 4);
        while (!cmd.empty() && (cmd.back() == '\r' || cmd.back() == ' '))
          cmd.pop_back();
        for (char& c : cmd)
          c = char(tolower(static_cast<unsigned char>(c)));
        out.push_back(cmd);
      }
    }
  }
  CloseHandle(h);
  return out;
}

void stopWorld()
{
  radio::clearLater();
  shutdownWorld();
  uniform::takeOff();
  ui::close();
}

// `lpdfr reload`: every module reads its part of lpdfr.ini again.
void reloadSettings()
{
  core::reloadUnits();
  bare::load();
  lang::load();
  duty::load();
  partner::load();
  k9partner::load();
  motorpool::load();
  callouts::load();
  radar::reload();
  platereader::reload();
  voice::reload();
  lightbar::reload();
  holster::reload();
  weaponparts::clear(); // (aim_light is read again after it)
  shouldermic::reload();
  mdt::reload();
  shiftscreen::reload();
  curtain::reload();
  xpbar::reload();
  booking::reload();
  g_bookingEscort = -1;
  mainmenu::reload();
  scene::reload();
  wash::reload();
  fleet::reload();
  coroner::reload();
  arrestscene::reload();
  handsup::reload();
  sobriety::reload();
  escort::reload();
  airlight::reload();
  codefour::reload();
  codefive::reload();
  evidence::reload();
  evidencescene::reload();
}

// Before Insert's reload: the game is put back as it was, since the copy that comes next knows nothing of this
// one's shift (it left story missions off, no wanted level, and every unit and prisoner standing where they were).
// The uniform stays on: the next copy picks it up (changing back waits, which can't be done here).
void beforeReload()
{
  if (!g_running || !owner())
    return;
  g_running = false;
  core::log("reload: the shift and everything LPDFR made is put away");
  radio::clearLater();
  shutdownWorld();
  ui::close();
  core::flushLog(true);
}

// What the binding just made clashes with, or that the key can't be used.
void bindingNotices()
{
  const std::string refused = input::captureRefused();
  if (!refused.empty())
    core::notify("%s is used in the menus: press another key.", refused.c_str());
  if (!input::captureFinished())
    return;
  duty::save();
  core::Ini ini;
  ini.load(core::iniPath());
  const std::string clash = input::capturedClash(ini);
  if (clash.empty())
    core::notify("Binding saved.");
  else
    core::notify("Binding saved, but it's also used for: %s.", clash.c_str());
}

void scriptMain()
{
  api::bindScript();
  game::setFrameHook(drawWaiting);
  if (!g_shared && !attach())
  {
    core::log("could not create the shared block: this copy does nothing");
    for (;;)
      WAIT(1000);
  }
  InterlockedExchange64(&g_shared->owner, g_token);
  game::blipRegistry(g_shared->blips, 64);
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_active = ini.geti("auto_start", 1) != 0;
  }

  double lastTick = 0;
  bool stopped = false;
  bool menuWasOpen = false;
  for (;;)
  {
    if (!owner())
    {
      curtain::shutdown(); // (the copy that runs has its own)
      if (g_running)
      {
        core::log("another LPDFR copy took over: this copy stops");
        radio::clearLater();
        shutdownWorld();
        ui::close();
        g_running = false;
      }
      g_consoleRead = -1;
      if (g_shared->owner == 0)
        InterlockedCompareExchange64(&g_shared->owner, g_token, 0);
      WAIT(250);
      continue;
    }
    curtain::tick();
    const double t = core::now();
    if (t >= g_nextConsole)
    {
      g_nextConsole = t + 0.5;
      for (const std::string& cmd : consoleCommands())
      {
        if (cmd == "lpdfr" || cmd == "lpdfr on" || cmd == "lpdfr start")
        {
          if (!g_active)
            core::log("console: started");
          g_active = true;
        }
        else if (cmd == "lpdfr off" || cmd == "lpdfr stop")
        {
          if (g_active)
          {
            core::log("console: stopped");
            if (g_running)
              stopWorld();
            stopped = g_running;
            g_running = false;
            showNotification("LPDFR stopped. Type lpdfr in the console to start it again.");
          }
          g_active = false;
        }
        else if (cmd == "lpdfr reload" && g_running)
        {
          reloadSettings();
          core::notify("LPDFR settings and %d callouts reloaded.", callouts::definitionCount());
        }
      }
    }
    if (!g_active)
    {
      static bool told = false;
      if (!told)
      {
        told = true;
        game::removeLeftoverBlips();
        core::log("v%s idle: type lpdfr in the ViceHook console (` key) to start", MOD_VERSION);
      }
      // Stopped with `lpdfr off`: Discord goes on saying you're off duty, not what you did last on shift.
      if (stopped && game::exists(game::me()))
        discord::tick(t);
      WAIT(0);
      continue;
    }
    if (!g_running)
    {
      // Wait for the player to be in the world (story mode loaded).
      if (!game::exists(game::me()))
      {
        WAIT(250);
        continue;
      }
      g_running = true;
      stopped = false;
      game::removeLeftoverBlips();
      lang::load();
      duty::load();
      partner::load();
      k9partner::load();
      motorpool::load();
      callouts::load();
      mainmenu::open();
      ui::close();
      mainmenu::setMdtTabs();
      core::log("v%s ready (game %u, ViceHook %06X): %s opens the menu", MOD_VERSION, getGameVersion(),
                getHookVersion(), input::keyName(input::key(input::Action::Menu)).c_str());
      const std::string key = input::keyName(input::key(input::Action::Menu)), button = input::padName(input::Action::Menu);
      if (getHookVersion() < 0x002400) // 0.36.0
      {
        const std::string old = core::fmt("Your ViceHook is too old: LPDFR needs 0.36.0 or newer. %s or %s opens the police menu.",
                                          key.c_str(), button.c_str());
        hud::notify(old, 12.0);
        core::log("notify: %s", old.c_str());
      }
      else
        core::notify("%s %s ready. %s (keyboard) or %s (controller) opens the police menu.", MOD_NAME, MOD_VERSION, key.c_str(),
                     button.c_str());
    }

    const double now = core::now();
    // Keys pressed before LPDFR ran, or while it waited for the game, are dropped: they'd open the menu by themselves.
    if (now - lastTick > 0.5)
      input::reset();
    lastTick = now;
    input::setBlockWhileHeld(duty::on() && !scene::fistfight()); // (in a fist fight the buttons are the game's)
    input::tick(now, ui::isOpen());
    bindingNotices();
    Perf::frameStart();
    if (game::exists(game::me()))
    {
      PERF("offroad", offroad::tick(now));
      PERF("lightbar", lightbar::tick(now));
      PERF("uniform", uniform::tick(now));
      PERF("duty", duty::tick(now));
      PERF("motorpool", motorpool::tick(now));
      PERF("on foot", onfoot::tick(now));
      PERF("escort", escort::tick(now)); // (before the arrests: whoever is held is let go of when one begins)
      PERF("arrest", arrestscene::tick(now));
      PERF("hands up", handsup::tick(now));
      PERF("sobriety", sobriety::tick(now));
      PERF("contacts", contacts::tick(now));
      PERF("api", api::tick(now));
      PERF("callouts", callouts::tick(now));
      PERF("pursuit", pursuit::tick(now));
      PERF("transport", transport::tick(now));
      PERF("coroner", coroner::tick(now));
      PERF("fire", fire::tick(now));
      PERF("tow", tow::tick(now));
      PERF("holster", holster::tick(now));
      PERF("shouldermic", shouldermic::tick(now));
      PERF("aimlight", weaponparts::aimTick(now));
      PERF("radar", radar::tick(now));
      PERF("plates", platereader::tick(now));
      PERF("scene", scene::tick(now));
      PERF("voice", voice::tick(now));
      PERF("fleet", fleet::upkeep(now));
      PERF("elights", elights::tick(now));
      PERF("wash", wash::tick(now));
      PERF("vparts", vparts::tick());
      PERF("code five", codefive::tick(now)); // (before the units: what they do there is up to it)
      PERF("backup", backup::tick(now));
      PERF("discord", discord::tick(now));
      PERF("update", update::tick(now));
      PERF("lang", lang::tick(now));
      playing::tick();
      PERF("court", court::tick(now));
      PERF("criminals", criminals::tick(now));
      PERF("dispatch", dispatch::tick(now));
      PERF("footage", footage::tick(now));
      PERF("evidence", evidence::tick(now));
      PERF("evidence scene", evidencescene::tick(now));
      PERF("threats", threats::tick(now)); // (first: who was a danger to you decides what the career makes of it)
      PERF("career", career::tick(now));
      PERF("witness", witness::tick(now));
      PERF("town", town::tick(now));
      PERF("street", street::tick(now));
      PERF("ambient", ambient::tick(now));
      drivetest::tick(now);
      PERF("tactics", tactics::tick(now));
      PERF("k9", k9::tick(now));
      PERF("partner", partner::tick(now));
      PERF("k9 partner", k9partner::tick(now));
      PERF("code four", codefour::tick(now));
      // (With dispatch_incidents on, what you hear about other units is real: no made-up chatter on top.)
      PERF("chatter", radio::chatterTick(now, duty::on() && !dispatch::enabled(),
                                         callouts::active() || pursuit::active() || callouts::pending() ||
                                             contacts::stoppedCount() > 0 || contacts::custodyCount() > 0 ||
                                             voice::transmitting()));
      PERF("context", handleContext());
      if (!repair::up()) // (the window is dark)
        PERF("keys", handleKeys());
      PERF("hints", addHints(now));
      PERF("keeplights", keepLightBar(now));
    }
    PERF("radio", radio::tick(now));
    if (game::exists(game::me()) && !ui::isOpen() && !shiftscreen::up() && !repair::up() && !input::screenTaken())
      PERF("marker", drawTargetMarker(now));
    PERF("start", shiftscreen::tick(now));
    PERF("repair", repair::tick(now));
    PERF("mdt", mdt::tick(now));
    PERF("ui", ui::tick(now));
    mdt::after();
    shiftscreen::after();
    repair::after();
    if (menuWasOpen && !ui::isOpen())
      fleet::clearPreview();
    menuWasOpen = ui::isOpen();
    if (!repair::up())
      PERF("hud", drawHud());
    PERF("hudDraw", hud::draw(now));
    findBarTime();
    PERF("xpbar", xpbar::draw(now, g_barTime));
    if (!repair::up())
      PERF("evidence page", evidencepages::draw(now));
    if (!repair::up())
      PERF("hintsDraw", ui::drawHints());
    g_drawn = true;
    Perf::frameEnd(now);
    WAIT(0);
  }
}
}

// Beside the main script: a frame it didn't get to draw (it is inside a ViceHook call that waits for the game to make
// somebody, at a scene or for a tow truck) is drawn here, or the whole HUD blinked off until it was done.
void hudKeeper()
{
  Perf::g_kept = &g_keptFrames;
  for (;;)
  {
    if (owner())
      curtain::tick();
    if (!g_drawn && g_running && g_active && owner() && game::exists(game::me()))
    {
      drawWaiting();
      ++g_keptFrames;
    }
    g_drawn = false;
    WAIT(0);
  }
}

// Loader steps go straight to lpdfr.log (no ViceHook calls under the loader lock), so a crash
// during a reload shows how far this plugin got.
void loaderNote(HMODULE module, const char* what)
{
  wchar_t path[MAX_PATH];
  const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
  if (!n || n >= MAX_PATH)
    return;
  std::wstring file(path, n);
  file = file.substr(0, file.find_last_of(L"\\/") + 1) + L"lpdfr";
  CreateDirectoryW(file.c_str(), nullptr);
  file += L"\\lpdfr.log";
  HANDLE h = CreateFileW(file.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE)
    return;
  SYSTEMTIME t;
  GetLocalTime(&t);
  char line[160];
  const int len = snprintf(line, sizeof(line), "[%02d:%02d:%02d.%03d] loader: %s (module %p)\r\n", t.wHour,
                           t.wMinute, t.wSecond, t.wMilliseconds, what, static_cast<void*>(module));
  DWORD written = 0;
  if (len > 0)
    WriteFile(h, line, DWORD(len), &written, nullptr);
  CloseHandle(h);
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved)
{
  switch (reason)
  {
  case DLL_PROCESS_ATTACH:
    loaderNote(module, "loading");
    g_module = module;
    g_token = LONGLONG(reinterpret_cast<uintptr_t>(module));
    DisableThreadLibraryCalls(module);
    if (attach())
    {
      game::blipRegistry(g_shared->blips, 64);
      uniform::bind(g_shared->uniform);
    }
    scriptRegister(module, scriptMain);
    // ViceHook 0.11.0+: a second fiber, for making units without the main script (and the HUD it draws) waiting.
    if (auto more = reinterpret_cast<void (*)(HMODULE, void (*)())>(
            GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "scriptRegisterAdditionalThread")))
    {
      more(module, fleet::builderMain);
      more(module, hudKeeper);
    }
    // ViceHook 0.10.0+: a handler run just before a reload, outside the loader lock.
    if (auto reg = reinterpret_cast<void (*)(HMODULE, void (*)())>(
            GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "unloadHandlerRegister")))
      reg(module, [] {
        api::unloadPlugins(); // LPDFR's plugins first: they may still call LPDFR as they go
        // Inside the game's frame: tell the threads to stop, never wait for them (each holds a reference to this
        // module and lets go of it as its very last step, so nothing is unmapped under them).
        radio::shutdown(false);
        voice::shutdown(false);
        discord::shutdown(false);
        update::shutdown(false);
        playing::shutdown();
        curtain::shutdown();
        beforeReload(); // after the radio is stopped: signing off starts no sound or download
      });
    keyboardHandlerRegister(input::onKeyboard);
    loaderNote(module, "loaded");
    break;
  case DLL_PROCESS_DETACH:
    loaderNote(module, "unloading");
    radio::shutdown(reserved != nullptr);
    voice::shutdown(false);
    discord::shutdown(false);
    update::shutdown(false);
    playing::shutdown();
    curtain::shutdown();
    if (g_shared)
    {
      InterlockedCompareExchange64(&g_shared->owner, 0, g_token);
      UnmapViewOfFile(g_shared);
      g_shared = nullptr;
    }
    if (g_mapping)
      CloseHandle(g_mapping);
    keyboardHandlerUnregister(input::onKeyboard);
    scriptUnregister(module);
    loaderNote(module, "unloaded");
    break;
  }
  return TRUE;
}
