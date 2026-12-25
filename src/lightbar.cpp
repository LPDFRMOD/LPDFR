// Light bar stages: in an emergency vehicle you drive, the game's own siren button goes
//   1st tap: lights only, siren silent
//   2nd tap: lights and siren
//   3rd tap: both off
// From lights only, a quick double tap (lightbar_quick_off seconds) switches the lights off without the
// siren, and a keyboard key (lightbar_off_key, O) switches everything off from any stage. Pushing the left
// stick up while driving no longer blips the siren (lightbar_stick_blip = 1 brings the blip back).
//
// Ported to C++ for LPDFR from Lightbar by keiranross, https://github.com/keiranross/lightbar
// (a Luau script for VISE), licensed GPL-3.0 like LPDFR. Changes: settings are read from lpdfr.ini, the
// off key is read through LPDFR's keyboard helpers and ignored while an LPDFR menu is open, and LPDFR's
// own "keep the light bar on when you get out" leaves the mute to this module.
//
// How it works (game build 1.0.2.1, from Lightbar's notes): a tap of the siren button runs the game's
// toggle, which switches the lights (and with them the siren) on or off. The sound is a separate "muted
// sirens" flag on the car. So: while the lights are off the car is muted ahead of time, so the next "on"
// is lights only; at the 2nd tap the game switches the lights off, and this unmutes the car and puts the
// lights straight back on (_SET_VEHICLE_SPECIAL_LIGHTS, the same switch the tap uses), now with the siren;
// the 3rd tap's "off" is left alone and the car is muted again.
//
// The stick blip: pushing the left stick up while driving sounds the siren briefly. Every tick in the
// vehicle the stick's up/down action is switched off (unless its down-only half reads a push down, left to
// the game), and while the up-only half reads a push the action is debounced, which the game holds until
// the stick is back at the centre, also on frames between ticks.

#include "police.h"
#include "fleet.h"

#include <cctype>

namespace lightbar
{
namespace
{
constexpr uint64_t kVehicleClass = 0xB9A1D69F41F0839Eull;   // GET_VEHICLE_CLASS
constexpr uint64_t kLawVehicle = 0x1A222320871FDED3ull;     // _IS_LAW_ENFORCEMENT_VEHICLE
constexpr uint64_t kSeatPed = 0x8F49AC9944BF22DDull;        // GET_PED_IN_VEHICLE_SEAT
constexpr uint64_t kSirenOn = 0x2BD8340A7E0612F6ull;        // IS_VEHICLE_SIREN_ON
constexpr uint64_t kSirenAudioOn = 0xC32047AEEAF9E21Bull;   // IS_VEHICLE_SIREN_AUDIO_ON
constexpr uint64_t kMutedSirens = 0xA8F21F3C1960BF50ull;    // SET_VEHICLE_HAS_MUTED_SIRENS
constexpr uint64_t kSpecialLights = 0x1B9107B9A2DDFF65ull;  // _SET_VEHICLE_SPECIAL_LIGHTS
constexpr uint64_t kControlNormal = 0xACD84A9C13C36472ull;  // GET_CONTROL_NORMAL
constexpr uint64_t kDisableControl = 0xF863094301664992ull; // DISABLE_CONTROL_ACTION
constexpr uint64_t kDebounce = 0xDD8467BEF78551EAull;       // _DEBOUNCE_CONTROL_ACTION

constexpr int kEmergencyClass = 18;
constexpr int kRestoreTicks = 3;      // ticks to wait for the lights to come back on at the 2nd tap
constexpr int kAudioCheckTicks = 30;  // how often lights only checks that the siren is still silent
constexpr uint32_t kStickUD = 0x8A81C00Cu;   // left stick up/down in a vehicle: the siren blip reads this
constexpr uint32_t kStickUp = 0xDEBD7EF6u;   // its up half alone
constexpr uint32_t kStickDown = 0x16D73E1Du; // its down half alone
constexpr float kStickPushed = 0.3f, kStickLeaving = 0.1f;

const char* const kNames[] = {"off", "lights only", "lights and siren"};

struct Settings
{
  bool enabled = true, stickBlip = false, lightsOnly = true, policeOnly = false;
  bool headlightFix = true; // lpdfr.ini headlight_fix
  double quickOff = 0.4;
  int offKey = 'O';
};

Settings g_set;
bool g_loaded = false;

Vehicle g_car;
bool g_inCar = false;
int g_stage = 0;
double g_stageAt = 0; // when the stage last changed
int g_restoring = 0;
double g_sirenAt = -1;
bool g_sirenTaken = false; // a plugin sounds the siren (takeSiren): the game's own stays silent at every stage
bool g_offByPlugin = false; // a plugin switched the lights off: they stay off when you get out
unsigned g_ticks = 0;
bool g_offWasDown = false;

struct Known
{
  Vehicle v;
  bool emergency;
};
std::vector<Known> g_known; // emergency check per vehicle handle (handles are reused: kept small)

bool yes(uint64_t r)
{
  return (r & 0xFF) != 0;
}

int keyCode(std::string s)
{
  for (char& c : s)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  if (s.empty() || s == "NONE")
    return 0;
  if (s.size() == 1 && (std::isalnum(static_cast<unsigned char>(s[0]))))
    return s[0];
  if (s.size() >= 2 && s[0] == 'F')
  {
    const int n = std::atoi(s.c_str() + 1);
    if (n >= 1 && n <= 12)
      return VK_F1 + n - 1;
  }
  core::log("lightbar: lightbar_off_key \"%s\" is not a letter, digit or F1-F12: using O", s.c_str());
  return 'O';
}

void mute(const Vehicle& v, bool muted);
void giveSirenBack(const Vehicle& v);

// The stages are on: by lpdfr.ini, or because a plugin sounds the siren and goes by them.
bool staged()
{
  return g_set.lightsOnly || g_sirenTaken;
}

void loadSettings()
{
  const bool was = g_set.enabled && staged();
  core::Ini ini;
  ini.load(core::iniPath());
  auto flag = [&](const char* k, const char* d) { return std::atoi(ini.get(k, d).c_str()) != 0; };
  g_set.enabled = flag("lightbar", "1");
  g_set.stickBlip = flag("lightbar_stick_blip", "0");
  g_set.lightsOnly = flag("lightbar_lights_only", "1");
  g_set.policeOnly = flag("lightbar_police_only", "0");
  g_set.headlightFix = flag("headlight_fix", "1");
  g_set.quickOff = std::atof(ini.get("lightbar_quick_off", "0.4").c_str());
  if (!(g_set.quickOff >= 0 && g_set.quickOff <= 3))
    g_set.quickOff = 0.4;
  g_set.offKey = keyCode(ini.get("lightbar_off_key", "O"));
  g_loaded = true;
  g_known.clear(); // lightbar_police_only may have changed
  // The stages were just switched off while you drive: the car isn't left with the mute they put on it.
  if (was && !(g_set.enabled && staged()) && g_inCar)
  {
    if (game::exists(g_car))
      giveSirenBack(g_car);
    core::log("lightbar: the stages are off now: the car has its siren back");
    g_car = {};
    g_inCar = false;
    g_stage = g_restoring = 0;
    g_sirenAt = -1;
  }
}

bool isEmergency(const Vehicle& v)
{
  for (const Known& k : g_known)
    if (k.v == v)
      return k.emergency;
  if (g_known.size() >= 64)
    g_known.clear();
  // The game's police flag, or a police car LPDFR built (built on the model's own kit, the game calls it a plain SUV).
  bool e = (game::has(kLawVehicle) && yes(vh::invoke<uint64_t>(kLawVehicle, v))) || fleet::madeHere(v);
  if (!e && !g_set.policeOnly && game::has(kVehicleClass))
    e = int(vh::invoke<uint64_t>(kVehicleClass, v) & 0xFFFFFFFF) == kEmergencyClass;
  g_known.push_back({v, e});
  return e;
}

// The emergency vehicle you're driving, or an empty handle.
Vehicle drivenEmergencyVehicle()
{
  const Ped me = game::me();
  const Vehicle v = game::myVehicle();
  if (!game::exists(v))
    return {};
  const Ped driver = vh::invoke<Entity>(kSeatPed, v, int32_t(-1));
  if (driver != me)
    return {};
  return isEmergency(v) ? v : Vehicle{};
}

bool lightsOn(const Vehicle& v)
{
  return yes(vh::invoke<uint64_t>(kSirenOn, v));
}

bool soundOn(const Vehicle& v)
{
  return game::has(kSirenAudioOn) && yes(vh::invoke<uint64_t>(kSirenAudioOn, v));
}

void mute(const Vehicle& v, bool muted)
{
  vh::invoke<void>(kMutedSirens, v, muted || g_sirenTaken ? TRUE : FALSE);
}

void giveSirenBack(const Vehicle& v)
{
  vh::invoke<void>(kMutedSirens, v, FALSE);
}

void setLights(const Vehicle& v, bool on)
{
  vh::invoke<void>(kSpecialLights, v, on ? TRUE : FALSE);
}

void setStage(int n, const char* why)
{
  g_offByPlugin = false;
  g_stage = n;
  g_stageAt = core::now();
  core::log("lightbar: stage %d, %s (%s)", n, kNames[n], why);
}

// Each tick in the vehicle: the game reads the stick's up/down as centred, unless the down-only half reads a
// push down (that reaches the game); the up half is debounced as soon as it leaves the centre.
void holdStick()
{
  const float down = vh::invoke<float>(kControlNormal, int32_t(0), kStickDown);
  if (!(down > kStickPushed))
    vh::invoke<void>(kDisableControl, int32_t(0), kStickUD, FALSE);
  if (game::has(kDebounce))
  {
    const float up = vh::invoke<float>(kControlNormal, int32_t(0), kStickUp);
    if (up > kStickLeaving)
      vh::invoke<void>(kDebounce, int32_t(0), kStickUD);
  }
}

void getIn(const Vehicle& v)
{
  g_car = v;
  g_inCar = true;
  g_restoring = 0;
  g_sirenAt = -1;
  g_offByPlugin = false;
  const bool on = lightsOn(v);
  if (!staged())
  {
    mute(v, false);
    g_stage = on ? 2 : 0;
  }
  else if (on)
    g_stage = soundOn(v) ? 2 : 1;
  else
  {
    g_stage = 0;
    mute(v, true); // the next tap is lights only
  }
  core::log("lightbar: driving an emergency vehicle, %s", kNames[g_stage]);
}

void getOut()
{
  // Lights off: the car gets its siren back for whoever drives it next. Lights only stays muted.
  if (staged() && game::exists(g_car) && g_stage == 0)
    giveSirenBack(g_car);
  core::log("lightbar: out of the emergency vehicle, %s", kNames[g_stage]);
  g_car = {};
  g_inCar = false;
  g_restoring = 0;
  g_sirenAt = -1;
}

bool offKeyPressed()
{
  if (!g_set.offKey)
    return false;
  const bool down = game::keyDown(g_set.offKey) && game::gameFocused() && !ui::menuUp() && !input::typing();
  const bool pressed = down && !g_offWasDown;
  g_offWasDown = down;
  return pressed;
}

bool ready()
{
  static int ok = -1;
  if (ok < 0)
  {
    ok = 1;
    for (uint64_t h : {kSeatPed, kSirenOn, kMutedSirens, kSpecialLights, kControlNormal, kDisableControl})
      if (!game::has(h))
        ok = 0;
    if (!game::has(kLawVehicle) && !game::has(kVehicleClass))
      ok = 0;
    core::log(ok ? "lightbar: ready (tap the siren button for lights, again for the siren, again for off)"
                 : "lightbar: a game function is missing; the siren button works as in the game");
  }
  return ok == 1;
}

// ---- Headlights of a car LPDFR built ----
// The headlight button (INPUT_VEH_HEADLIGHT: a tap of B on a pad, holding it ducks) switches a car's lights. On a car
// LPDFR built, one line goes to the log when you get in (the light switch and the flags behind the lamps with their
// locks; when the low beams aren't among the flags they are registered again, and a second line says so with what
// the car's light slots hold), one after each tap (what it changed) and one when the lights change by themselves. A tap the game answers with no change at all is answered here (lpdfr.ini headlight_fix = 0 leaves
// it to the game): the lights go on, or off when they were lit, through the game's own switch (elights.cpp has how
// the switch works).
constexpr uint64_t kJustPressed = 0xE224B6D0A7FBE8EFull; // IS_CONTROL_JUST_PRESSED
constexpr uint64_t kPressed = 0x6A8DA5B50C5DE432ull;     // IS_CONTROL_PRESSED
constexpr uint32_t kHeadlight = 0xF1301666u;             // INPUT_VEH_HEADLIGHT
constexpr double kTapLongest = 0.35, kTapAnswer = 0.6;
constexpr int kHeadLines = 40; // log lines about one car's headlights at most

struct Head
{
  Vehicle car;
  int key = -2;       // the lights as last logged
  int before = -2;    // the lights when the button went down
  double downAt = -1; // the button is down since
  double upAt = -1;   // a tap ended then: its answer is looked at kTapAnswer later
  double held = 0;
  double nextLook = 0;
  int lines = 0;
};
Head g_head;

// What the car's light slots hold: the headlights and their tint, the bulbs, the lamp set, the emergency light set
// and the chassis (whose light set has the lamps of the low and high beams).
std::string lightSlots(const Vehicle& v)
{
  struct Slot
  {
    uint32_t hash;
    const char* name;
  };
  static const Slot kSlots[] = {{0x1E614435u, "headlights"}, {0x1EAD7C99u, "headlight tint"}, {0xDBA01671u, "bulbs"},
                                {0xFFAA811Fu, "lamps"},      {0x2964C66Au, "light set"},      {0xD418625Eu, "chassis"}};
  std::vector<uint32_t> slots;
  for (const Slot& s : kSlots)
    slots.push_back(s.hash);
  const std::vector<int> closed = vparts::slotsClosed(v, slots);
  std::string out;
  for (size_t i = 0; i < slots.size(); ++i)
  {
    uint32_t part = 0;
    const bool read = vparts::slotItem(v, slots[i], &part);
    out += core::fmt("%s %s %08X %s", i ? "," : "", kSlots[i].name, kSlots[i].hash,
                     !read ? "unread" : part ? core::fmt("holds %08X", part).c_str() : "empty");
    if (i < closed.size() && closed[i] != 0)
      out += closed[i] > 0 ? " CLOSED" : " (open or closed: unread)";
  }
  return out;
}

void watchHeadlights(double now)
{
  Head& h = g_head;
  Vehicle v = game::myVehicle();
  if (!game::exists(v) || !game::has(kSeatPed) || vh::invoke<Entity>(kSeatPed, v, int32_t(-1)) != game::me() ||
      !fleet::madeHere(v))
    v = Vehicle{};
  if (v != h.car)
  {
    h = Head{};
    h.car = v;
    if (!game::exists(v))
      return;
    std::string text;
    h.key = elights::headlights(v, &text);
    core::log("headlights: you drive %s: %s", game::ref(v).c_str(), text.c_str());
    h.lines = 1;
    if (h.key >= 0 && !((h.key >> 13) & 1))
    {
      // No low beams among the car's light flags: its parts' lights are registered again (elights.cpp has why).
      elights::registerLights(v, &text);
      h.key = elights::headlights(v);
      core::log("headlights: %s; slots:%s", text.c_str(), lightSlots(v).c_str());
      h.lines = 2;
    }
    return;
  }
  if (!game::exists(v) || !game::has(kJustPressed) || !game::has(kPressed))
    return;
  if (ui::menuUp() || input::typing() || input::contextHeld())
  {
    // An LPDFR menu, or LT held for its commands: the button is LPDFR's then, not the game's.
    h.downAt = h.upAt = -1;
    return;
  }
  const bool down = yes(vh::invoke<uint64_t>(kPressed, int32_t(0), kHeadlight));
  if (yes(vh::invoke<uint64_t>(kJustPressed, int32_t(0), kHeadlight)) && h.downAt < 0)
  {
    h.downAt = now;
    h.upAt = -1;
    h.before = elights::headlights(v);
  }
  else if (h.downAt >= 0 && !down)
  {
    h.held = now - h.downAt;
    h.downAt = -1;
    if (h.held <= kTapLongest)
      h.upAt = now;
    else if (h.lines < kHeadLines && ++h.lines)
      core::log("headlights: the button was held %.2f s (not a tap: the game ducks)", h.held);
  }
  if (h.upAt >= 0 && now - h.upAt >= kTapAnswer)
  {
    h.upAt = -1;
    std::string text;
    if (h.before >= 0 && !((h.before >> 13) & 1) && elights::registerLights(v, &text) == 1)
    {
      h.before |= 1 << 13;
      if (h.lines < kHeadLines && ++h.lines)
        core::log("headlights: %s", text.c_str());
    }
    int after = elights::headlights(v, &text);
    if (after < 0 || h.before < 0)
      return; // not readable here: said once, when you got in
    const bool same = after == h.before;
    std::string did;
    if (same && g_set.headlightFix)
    {
      const bool lit = ((after >> 3) | (after >> 7)) & 1;
      int unlocked = 0;
      if (elights::setHeadlights(v, !lit, &unlocked))
      {
        did = core::fmt("; LPDFR switched them %s (headlight_fix%s), now: ", lit ? "off" : "on",
                        unlocked ? core::fmt(", %d lock(s) taken off", unlocked).c_str() : "");
        after = elights::headlights(v, &text);
      }
      else
        did = "; headlight_fix can't switch them here: ";
    }
    if (h.lines < kHeadLines && ++h.lines)
      core::log("headlights: button tapped (%.2f s): %s%s%s", h.held,
                same ? "the game changed nothing" : "the game changed them, now: ", did.c_str(),
                same && did.empty() ? (std::string(": ") + text).c_str() : text.c_str());
    h.key = after;
    h.nextLook = now + 1.0;
    return;
  }
  // By themselves (the automatic switch at dusk, the vehicle menu, a script): looked at four times a second, and
  // not while a tap is being answered.
  if (now < h.nextLook || h.downAt >= 0 || h.upAt >= 0)
    return;
  h.nextLook = now + 0.25;
  const int key = elights::headlights(v);
  if (key == h.key)
    return;
  h.key = key;
  if (h.lines < kHeadLines && ++h.lines)
  {
    std::string text;
    elights::headlights(v, &text);
    core::log("headlights: changed: %s", text.c_str());
  }
}
} // namespace

bool active()
{
  if (!g_loaded)
    loadSettings();
  return g_set.enabled && staged() && ready();
}

void tick(double now)
{
  if (!g_loaded)
    loadSettings();
  watchHeadlights(now);
  if (!g_set.enabled || !ready())
    return;
  ++g_ticks;
  const Vehicle v = drivenEmergencyVehicle();
  if (g_inCar && v != g_car)
    getOut();
  if (game::exists(v) && !g_set.stickBlip)
    holdStick();
  if (game::exists(v) && !g_inCar)
  {
    getIn(v);
    return;
  }
  if (!g_inCar)
    return;
  const Vehicle& h = g_car;
  const bool on = lightsOn(h);

  if (offKeyPressed())
  {
    if (on || g_stage != 0)
    {
      setLights(h, false);
      if (staged())
        mute(h, true);
      g_restoring = 0;
      g_sirenAt = -1;
      setStage(0, "off key");
    }
    return;
  }
  if (!staged())
  {
    const int s = on ? 2 : 0;
    if (s != g_stage)
      setStage(s, "siren button");
    return;
  }
  if (g_restoring > 0)
  {
    if (on)
      g_restoring = 0;
    else if (--g_restoring == 0)
    {
      mute(h, true);
      g_sirenAt = -1;
      setStage(0, "the lights didn't come back on");
    }
    return;
  }
  if (g_stage == 0)
  {
    if (on)
    {
      mute(h, true);
      setStage(1, "tap 1");
    }
  }
  else if (g_stage == 1)
  {
    if (!on)
    {
      // 2nd tap: the game switched the lights off. Sound first, then the lights back on with it; with
      // quick off the sound waits for a possible 3rd tap.
      if (g_set.quickOff > 0)
        g_sirenAt = now + g_set.quickOff;
      else
        mute(h, false);
      setLights(h, true);
      g_restoring = lightsOn(h) ? 0 : kRestoreTicks;
      setStage(2, "tap 2");
    }
    else if (g_ticks % kAudioCheckTicks == 0 && soundOn(h))
    {
      mute(h, true);
      core::log("lightbar: lights only had its siren sound back, muted again");
    }
  }
  else if (!on)
  {
    // 3rd tap (or anything else that switched them off). A tap before the siren sounded is a quick double
    // tap: off, never a siren.
    const bool quick = g_sirenAt >= 0;
    g_sirenAt = -1;
    mute(h, true);
    setStage(0, quick ? "quick double tap, no siren" : "tap 3");
  }
  else if (g_sirenAt >= 0 && now >= g_sirenAt)
  {
    g_sirenAt = -1;
    mute(h, false);
  }
}

void reload()
{
  g_loaded = false;
}

// LPDFR stops: the car you drive gets its siren back. (With lights only on it stays muted: the siren would start by
// itself.)
void clear()
{
  if (g_inCar && staged() && g_stage != 1 && game::exists(g_car))
  {
    giveSirenBack(g_car);
    core::log("lightbar: stopped: the car has its siren back");
  }
  g_car = {};
  g_inCar = false;
  g_stage = g_restoring = 0;
  g_sirenAt = -1;
  g_known.clear();
  g_head = Head{};
}

bool policeCar(const Vehicle& v)
{
  return game::exists(v) && isEmergency(v);
}

Vehicle car()
{
  return game::exists(g_car) ? g_car : Vehicle{};
}

int stage()
{
  return game::exists(g_car) ? g_stage : 0;
}

// ---- For plugins (api.cpp) ----
int driven(Vehicle* car)
{
  const bool ok = g_inCar && g_set.enabled && game::exists(g_car);
  if (car)
    *car = ok ? g_car : Vehicle{};
  // The 2nd tap counts once it isn't a quick double tap any more, as the siren sounds only then.
  return !ok ? -1 : g_stage == 2 && g_sirenAt >= 0 ? 1 : g_stage;
}

bool set(int stage)
{
  if (stage < 0 || stage > 2 || driven(nullptr) < 0 || !ready())
    return false;
  g_sirenAt = -1;
  setLights(g_car, stage > 0);
  mute(g_car, staged() && stage < 2);
  g_restoring = stage == 0 || lightsOn(g_car) ? 0 : kRestoreTicks;
  if (stage != g_stage)
    setStage(stage, "a plugin");
  g_offByPlugin = stage == 0;
  return true;
}

bool offByPlugin()
{
  return g_offByPlugin;
}

void takeSiren(bool taken)
{
  if (taken == g_sirenTaken)
    return;
  g_sirenTaken = taken;
  core::log(taken ? "lightbar: a plugin sounds the siren, the game's own stays silent"
                  : "lightbar: the siren is the game's own again");
  if (!g_inCar || !game::exists(g_car))
    return;
  if (taken)
    mute(g_car, true);
  else if (g_stage == 2 || !g_set.lightsOnly)
    giveSirenBack(g_car);
}
} // namespace lightbar
