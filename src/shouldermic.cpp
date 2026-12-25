// Your shoulder microphone: when you talk on the radio, your left hand goes up to it, holds the button while you speak
// and comes down again. For what you say from the menus and with the radio's prompts (radio::call), and while you hold
// push to talk for dispatch (with someone in front of you: once what you say sounds like it's for dispatch, voice.cpp).
//
// The clips are the game's own for its police (ambient@iteminteraction@policeradio), played on the left arm alone: you
// keep walking, looking around and holding what's in your right hand. Aiming, shooting, fighting, drawing or holstering,
// climbing and the like need the arm, and come first.
//
// lpdfr.ini: radio_animation = 2 on foot and in vehicles, 1 on foot only, 0 never.

#include "micarm.h"
#include "police.h"
#include "radio.h"

#include <cstring>

namespace shouldermic
{
namespace
{
constexpr uint64_t kPlayScriptedAnim = 0xB818030E885E113Aull; // PLAY_ENTITY_SCRIPTED_ANIM
constexpr uint64_t kIsPlayingAnim = 0x593B6EB7211B62A3ull;    // IS_ENTITY_PLAYING_ANIM
constexpr uint64_t kStopAnim = 0x2BF15FF56800C95Eull;         // STOP_ANIM_TASK
constexpr uint64_t kAnimTime = 0x61D7758C9D8ADFC7ull;         // GET_ENTITY_ANIM_CURRENT_TIME
constexpr uint64_t kRequestDict = 0xCDE06B4B579D5D52ull;      // REQUEST_ANIM_DICT
constexpr uint64_t kDictLoaded = 0xFF64BF35D8009017ull;       // HAS_ANIM_DICT_LOADED
constexpr uint64_t kRemoveDict = 0xAC5CC2B9B89CEBAFull;       // REMOVE_ANIM_DICT
constexpr uint64_t kFreeAiming = 0xB41E31626C906982ull;       // IS_PLAYER_FREE_AIMING(player)
constexpr uint64_t kAimCam = 0x46F61F889670BA90ull;           // IS_AIM_CAM_ACTIVE()
constexpr uint64_t kOnBike = 0x94C74948338D2A83ull;           // IS_PED_ON_ANY_BIKE
constexpr uint64_t kBoneIndex = 0x3893EDB145357016ull;        // GET_ENTITY_BONE_INDEX_BY_NAME
constexpr uint64_t kBonePos = 0xCB97E35A7D305AF1ull;          // GET_WORLD_POSITION_OF_ENTITY_BONE

// What the arm can't be doing at the same time.
struct Busy
{
  uint64_t native;
  const char* what;
};
constexpr Busy kBusy[] = {
    {0xA7E3A4AAB81B1688ull, "knocked down"},  {0x0D0FF113D58B1E2Aull, "getting up"},
    {0x32F80E5ECB9E97D7ull, "shooting"},      {0x739BA6AEDB4EFF39ull, "reloading"},
    {0xED6A4B3D621CD89Cull, "swimming"},      {0xB74019DCAC1734B0ull, "climbing"},
    {0x4972AD4AA69BCBDBull, "on a ladder"},   {0x0A8CF4A1EE838F2Eull, "vaulting"},
    {0x0E3B205C046D5EFDull, "falling"},       {0xFF5F4068312543A6ull, "jumping"},
    {0xA8DDB87144F9D4D4ull, "getting into a vehicle"},
};

constexpr uint32_t kDict = 0x5ECA36C2u;    // ambient@iteminteraction@policeradio@lh@male
constexpr uint32_t kRaise = 0xDA8F5F53u;   // intro: 2.2 s, the hand is up after 0.45 s
constexpr uint32_t kHold = 0x63F2F1D1u;    // base_buttonheld: 5.2 s, goes round
constexpr uint32_t kLower = 0x5D40B28Du;   // outro: 1.7 s, the hand is down after 0.6 s
constexpr uint32_t kLeftArm = 0xB785E4BBu; // leftarmonly_filter: collarbone to fingertips
constexpr uint32_t kUpperSecondary = 16 | 32, kLoop = 1;
constexpr double kWaitForHand = 0.7; // you start talking after this at the latest

int g_mode = 2; // 0 never, 1 on foot, 2 in vehicles too
bool g_loaded = false, g_missing = false;
bool g_measured[2] = {}; // on foot, in a vehicle
int g_cutShort = 0;
double g_requestUntil = 0;
bool g_ready = false; // the clips are in memory
micarm::State g_arm;
uint32_t g_clip = 0;
double g_askedAt = -1e9, g_askedFrom = 0; // a line of yours waits for the hand
double g_gestureUntil = -1e9;
std::string g_why; // why the arm isn't free, as last logged

bool yes(uint64_t r)
{
  return (r & 0xFF) != 0;
}

bool available()
{
  static int ok = -1;
  if (ok < 0)
  {
    ok = 1;
    for (uint64_t h : {kPlayScriptedAnim, kIsPlayingAnim, kStopAnim, kAnimTime, kRequestDict, kDictLoaded})
      if (!game::has(h))
        ok = 0;
    if (!ok)
      core::log("radio mic: a game function is missing; no hand to the microphone");
  }
  return ok == 1;
}

void loadSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  g_mode = ini.geti("radio_animation", 2);
  g_loaded = true;
  g_missing = false;
}

// In memory while you're on duty, so the hand goes up the moment you talk.
bool streamed(double now)
{
  if (g_missing)
    return false;
  if (g_ready && yes(vh::invoke<uint64_t>(kDictLoaded, kDict)))
    return true;
  if (g_requestUntil == 0)
    g_requestUntil = now + 15.0;
  vh::invoke<void>(kRequestDict, kDict);
  g_ready = yes(vh::invoke<uint64_t>(kDictLoaded, kDict));
  if (g_ready)
    g_requestUntil = 0;
  else if (now > g_requestUntil)
  {
    g_missing = true;
    core::log("radio mic: the game's police radio animations would not load; no hand to the microphone");
  }
  return g_ready;
}

void release()
{
  if (g_ready && game::has(kRemoveDict))
    vh::invoke<void>(kRemoveDict, kDict);
  g_ready = false;
  g_requestUntil = 0;
}

bool playing(const Ped& p)
{
  return g_clip && yes(vh::invoke<uint64_t>(kIsPlayingAnim, p, int32_t(kDict), int32_t(g_clip), int32_t(3)));
}

void stop(const Ped& p)
{
  if (playing(p))
    vh::invoke<void>(kStopAnim, p, int32_t(kDict), int32_t(g_clip), -4.0f);
  g_clip = 0;
}

void play(const Ped& p, uint32_t clip, float in, float out, int ms, uint32_t flags, float from = 0.f)
{
  // PLAY_ENTITY_SCRIPTED_ANIM takes one parameter block (0x90 bytes in build 1.0.2.1, see holster.cpp).
  alignas(16) uint8_t params[0x90] = {};
  auto put32 = [&](int at, uint32_t v) { std::memcpy(params + at, &v, 4); };
  auto putF = [&](int at, float v) { std::memcpy(params + at, &v, 4); };
  put32(0x08, kDict);
  put32(0x0C, clip);
  putF(0x10, from);          // how far in it starts (0..1)
  putF(0x14, 1.f);           // playback rate
  putF(0x18, 1.f);           // weight
  put32(0x1C, kLeftArm);     // bone filter
  putF(0x20, in);            // blend in (seconds)
  putF(0x24, out);           // blend out (seconds)
  put32(0x28, uint32_t(ms)); // duration (-1: all of it)
  put32(0x38, kUpperSecondary | flags);
  put32(0x40, 1);
  putF(0x50, -1.f);
  vh::invoke<void>(kPlayScriptedAnim, p, reinterpret_cast<Any>(params));
  g_clip = clip;
}

// Why the arm can't go to the microphone now ("" when it can).
const char* busy(const Ped& p)
{
  if (game::dead(p))
    return "you're down";
  if (game::inVehicle(p) && g_mode < 2)
    return "you're in a vehicle";
  if (game::has(kOnBike) && yes(vh::invoke<uint64_t>(kOnBike, p)))
    return "you're on a motorcycle";
  if (holster::busy())
    return "your gun is being drawn or put away";
  if (scene::fistfight())
    return "you're in a fight";
  for (const Busy& b : kBusy)
    if (game::has(b.native) && yes(vh::invoke<uint64_t>(b.native, p)))
      return b.what;
  if (game::armed(p) && ((game::has(kFreeAiming) && yes(vh::invoke<uint64_t>(kFreeAiming, game::playerId()))) ||
                         (game::has(kAimCam) && yes(vh::invoke<uint64_t>(kAimCam)))))
    return "you're aiming";
  return "";
}

// Once a shift on foot and once in a vehicle: how far the hand is from the shoulder (about 16 cm in the game's clip), to
// see in the log that it worked (at the wheel the game may keep the hand on it).
void measure(const Ped& p)
{
  bool& done = g_measured[game::inVehicle(p) ? 1 : 0];
  if (done || !game::has(kBoneIndex) || !game::has(kBonePos))
    return;
  done = true;
  constexpr uint32_t kHand = 0xA49BBD43u, kShoulder = 0x3363E579u; // skel_l_hand, skel_l_upperarm
  const int hand = vh::invoke<int>(kBoneIndex, p, kHand), shoulder = vh::invoke<int>(kBoneIndex, p, kShoulder);
  if (hand < 0 || shoulder < 0)
    return;
  const float d = game::dist(vh::invoke<Vector3>(kBonePos, p, int32_t(hand)), vh::invoke<Vector3>(kBonePos, p, int32_t(shoulder)));
  core::log("radio mic: hand at the microphone%s, %.0f cm from the shoulder (about 16 is right)",
            game::inVehicle(p) ? " in a vehicle" : "", d * 100.f);
}
} // namespace

bool ready(double now)
{
  if (now - g_askedAt > 0.5)
    g_askedFrom = now;
  g_askedAt = now;
  return !g_ready || !g_why.empty() || now < g_arm.notBefore || micarm::there(g_arm, now) ||
         now - g_askedFrom > kWaitForHand;
}

void gesture(double seconds)
{
  g_gestureUntil = std::max(g_gestureUntil, core::now() + seconds);
}

void tick(double now)
{
  if (!g_loaded)
    loadSettings();
  const Ped p = game::me();
  if (g_mode <= 0 || !duty::on() || !available() || !game::exists(p))
  {
    if (game::exists(p))
      stop(p);
    g_arm = {};
    g_measured[0] = g_measured[1] = false;
    g_cutShort = 0;
    release();
    return;
  }
  if (!streamed(now))
    return;

  const bool ptt = voice::onRadio();
  const bool wanted = ptt || radio::youTalking() || now - g_askedAt < 0.3 || now < g_gestureUntil;
  if (!wanted && g_arm.arm == micarm::Arm::Down)
  {
    g_why.clear();
    return;
  }
  const char* why = busy(p);
  if (g_why != why)
  {
    g_why = why;
    if (*why)
      core::log("radio mic: %s: %s", g_arm.arm == micarm::Arm::Down ? "hand stays down" : "hand let go", why);
  }
  const bool on = playing(p);
  const float phase = on ? vh::invoke<float>(kAnimTime, p, int32_t(kDict), int32_t(g_clip)) : 0.f;
  const bool back = g_arm.arm == micarm::Arm::Lowering;
  switch (micarm::step(g_arm, wanted, !*why, on, phase, now))
  {
  case micarm::Do::Raise:
    core::log("radio mic: hand up (%s)", ptt ? "push to talk" : "you're on the radio");
    play(p, kRaise, 0.2f, 0.25f, -1, 0);
    break;
  case micarm::Do::Hold:
    play(p, kHold, back ? 0.35f : 0.25f, 0.25f, -1, kLoop);
    break;
  case micarm::Do::Again:
    play(p, kRaise, 0.25f, 0.25f, -1, 0, micarm::kAgainFrom);
    break;
  case micarm::Do::Lower:
    play(p, kLower, 0.15f, 0.3f, 900, 0); // (the rest of the clip only stands there: your arm is yours again)
    break;
  case micarm::Do::Stop:
    stop(p);
    break;
  case micarm::Do::Failed:
    core::log("radio mic: the game didn't play the animation: not tried again for %.1f s", g_arm.notBefore - now);
    g_clip = 0;
    break;
  case micarm::Do::Nothing:
    if (g_arm.cutShort > g_cutShort)
    {
      if (g_cutShort == 0)
        core::log("radio mic: the game ended the clip early; the other one took over");
      g_cutShort = g_arm.cutShort;
    }
    if (g_arm.arm == micarm::Arm::AtMic && now - g_arm.since > 0.5)
      measure(p);
    break;
  }
}

void clear()
{
  const Ped p = game::me();
  if (game::exists(p))
    stop(p);
  g_arm = {};
  g_gestureUntil = g_askedAt = -1e9;
  release();
}

void reload()
{
  g_loaded = false;
}
} // namespace shouldermic
