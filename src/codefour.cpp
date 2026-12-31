// Four fingers up to Air One: code 4 (codefour.h, fourrules.h).
//
// Once it's over and a police helicopter is still up there, you throw up four fingers, by yourself, at the first moment
// you stand still with empty hands (fourrules.h). It never holds you: a step, or anything else you do, ends it. The crew see
// it in their light, wink back with it, answer on the radio and go home, and the units still on the way turn round. With
// the game's own clips, two of them at once: a greeting to somebody far off, with the whole body, and over it the thumb
// alone (the game has a filter for just that) out of a clip that crumples up paper, so that it lies across the palm: four
// fingers, not a wave.
//
// One clip goes in your main task and the other in the second one, which the game lays on top. If the arm doesn't come up
// that way it's played again the way every other clip of LPDFR is, without the thumb. When it can't be shown at all the
// crew understand you anyway.
//
// lpdfr.ini: air_one_code4 = 1 (0: only by radio).
#include "codefour.h"

#include "airlight.h"
#include "anim.h"
#include "arrestscene.h"
#include "cuffing.h"
#include "escort.h"
#include "fourrules.h"
#include "ui.h"
#include "police.h"
#include "radio.h"

#include <cmath>
#include <cstring>

namespace codefour
{
namespace
{
using namespace fourrules;

constexpr uint64_t kTurnTo = 0x6780E0C26C46C5C8ull;     // TASK_ACHIEVE_HEADING
constexpr uint64_t kLook = 0xCBD44B3A990614BBull;       // _INVERSE_KINEMATICS_REQUEST_LOOK_AT(ped, block)
constexpr uint64_t kLookAway = 0x4E646976F07FB0E2ull;   // TASK_CLEAR_LOOK_AT
constexpr uint64_t kControlNormal = 0xACD84A9C13C36472ull; // GET_CONTROL_NORMAL
const uint32_t kRightThumb = core::joaat("rightthumb_and_helpers_filter");
const anim::Clip kArm{core::joaat("gameplay@gestures@amb@male@street@shover@standing"),
                      core::joaat("shov_neutr_greet_fronthigh_r_001")};
const anim::Clip kThumb{core::joaat("ambient@iteminteraction@generic@rh@discard@crumple@slow"), core::joaat("discard")};

enum class Stage
{
  None,
  Turn, // the gun away, facing them, looking up
  Up,   // the arm
  Bye   // it's down again: the crew say their words and go
};

struct Sign
{
  Stage stage = Stage::None;
  Vehicle heli;
  double since = 0, stageAt = 0, seenAt = 0, lostAt = 0, thumbAt = 0;
  int thumbs = 0;
  bool asked = false; // you said code four (else you do it by yourself)
  bool turning = false, armed = false, looked = false, plain = false, measured = false, unseen = false, answered = false,
       thumbOff = false;
  std::string line;
};
Sign g;
Offer g_offer;
bool g_loaded = false, g_enabled = true, g_plain = false, g_asked = false, g_have = false, g_said = false;

void load()
{
  if (g_loaded)
    return;
  g_loaded = true;
  core::Ini ini;
  ini.load(core::iniPath());
  g_enabled = ini.geti("air_one_code4", 1) != 0;
}

bool clips()
{
  if (!anim::available())
    return false;
  g_have = true;
  return anim::ready(kArm.dict) & anim::ready(kThumb.dict);
}

void letGo()
{
  if (!g_have)
    return;
  g_have = false;
  anim::drop(kArm.dict);
  anim::drop(kThumb.dict);
}

float facing(const Entity& to)
{
  const Vector3 a = game::pos(game::me()), b = game::pos(to);
  return cuffing::turn(std::atan2(-(b.x - a.x), b.y - a.y) * 57.29578f);
}

// Your head goes up to them: the block the game's own scripts fill in for it.
void lookUp(const Entity& at, int ms)
{
  if (!game::has(kLook))
    return;
  alignas(16) uint8_t block[0x90] = {};
  auto put = [&](int where, int32_t v) { std::memcpy(block + where, &v, 4); };
  const Vector3 me = game::pos(game::me()), up = game::pos(at);
  const float lower = -under(game::dist2d(me, up), up.z - me.z); // (a point under it)
  std::memcpy(block + 0x08, &lower, 4);
  std::memcpy(block + 0x10, &at.a, 8);
  std::memcpy(block + 0x18, &at.b, 8);
  put(0x20, -1);
  put(0x24, 32);
  put(0x2C, ms);
  put(0x30, 4); // before anything else they look at
  put(0x34, 1);
  put(0x38, 1);
  put(0x44, 3);
  put(0x48, 2);
  put(0x4C, 2);
  put(0x50, 3);
  put(0x5C, 3); // the neck and the head, as far as the game lets people turn them; the back stays the clip's (0)
  put(0x60, 2);
  put(0x64, 3);
  put(0x68, 3);
  vh::invoke<void>(kLook, game::me(), reinterpret_cast<Any>(block));
}

void playArm(bool plain)
{
  anim::How how;
  how.from = kArmFrom / kArmFull;
  how.rate = kArmRate;
  how.in = 0.35f;
  how.out = 0.5f;
  how.under = !plain;
  how.ms = int(seconds(kArmFrom, kArmTo) * 1000.f); // (it ends by itself, softly)
  anim::play(game::me(), kArm, how);
}

void playThumb()
{
  anim::How how;
  how.from = kThumbAt / kThumbFull;
  how.rate = kThumbRate;
  how.in = 0.45f; // (it folds while the arm goes up)
  how.out = 0.4f;
  how.filter = kRightThumb;
  how.flags = anim::kWhileWalking;
  how.ms = int(seconds(kArmFrom, kArmDown) * 1000.f) + 400;
  anim::play(game::me(), kThumb, how);
}

// You push the stick, or a button for something else: you want to get on.
bool busyHands()
{
  if (!game::has(kControlNormal))
    return false;
  static const uint32_t kThese[] = {core::joaat("INPUT_MOVE_LR"), core::joaat("INPUT_MOVE_UD"), core::joaat("INPUT_AIM"),
                                    core::joaat("INPUT_ATTACK"), core::joaat("INPUT_ENTER"), core::joaat("INPUT_JUMP"),
                                    core::joaat("INPUT_MELEE_ATTACK")};
  for (uint32_t c : kThese)
  {
    const float x = vh::invoke<float>(kControlNormal, int32_t(0), c);
    if (std::isfinite(x) && std::fabs(x) > 0.3f)
      return true;
  }
  return false;
}

void stopClips()
{
  const Ped self = game::me();
  if (!game::exists(self))
    return;
  anim::stop(self, kThumb);
  anim::stop(self, kArm);
}

void stopAll()
{
  const Ped self = game::me();
  if (!game::exists(self))
    return;
  stopClips();
  if (g.looked && game::has(kLookAway))
    vh::invoke<void>(kLookAway, self);
  g.looked = false;
}

const char* logOnly(const char* text) // (no text for the screen: tools/gen_lang.py leaves these out)
{
  return text;
}

void brokenOff(const char* why)
{
  core::log("code four: broken off: %s", why);
  stopAll();
  g = Sign();
}

const char* pilotSays()
{
  static const char* const kLines[] = {
      "Air one, we see four fingers. Copy, code four.",
      "Four fingers, code four. Good work down there. Air one is clear.",
      "Air one copies your code four. Stay safe down there.",
      "We see you, officer. Code four. Air one is heading home.",
      "Code four, we've got it. Have a quiet night down there."};
  static int s_last = -1;
  int i = core::randInt(0, 4);
  if (i == s_last)
    i = (i + 1) % 5;
  s_last = i;
  return kLines[i];
}

// How it looks, once it should be right. FALSE: the arm isn't up.
bool measure()
{
  const Ped self = game::me();
  Vector3 hand, head, thumb, ring;
  if (!anim::bone(self, "skel_r_hand", &hand) || !anim::bone(self, "skel_head", &head))
    return true; // (the game didn't say)
  const float over = hand.z - head.z;
  const bool t = anim::bone(self, "skel_r_finger02", &thumb) && anim::bone(self, "skel_r_finger31", &ring);
  const float gap = t ? game::dist(thumb, ring) : 0.f;
  core::log("code four: the hand is %.0f cm over the head (about 20 is right), the thumb %.1f cm from the ring finger (4 is folded, 9 is "
            "not): %s%s",
            over * 100.f, gap * 100.f, over < kHandOver ? "the arm isn't up" : t && gap > kFolded ? "an open hand" : "four fingers",
            g.plain ? ", played the plain way" : "");
  return over >= kHandOver;
}

void up(double now)
{
  g.stage = Stage::Up;
  g.stageAt = now;
  g.lostAt = 0;
  g.measured = false;
  g.thumbs = 0;
  playArm(g.plain);
  if (!g.plain)
  {
    playThumb();
    g.thumbAt = now;
    g.thumbs = 1;
  }
}

void seen(double now)
{
  g.seenAt = now;
  g.line = pilotSays();
  airlight::seen();
}

void run(const Ped& self, bool airUp, const Vehicle& heli, double now)
{
  if (g.stage != Stage::Bye)
  {
    const char* why = "";
    if (!airUp || heli != g.heli)
      why = logOnly("the helicopter is gone");
    else if (!game::exists(self) || game::dead(self))
      why = logOnly("you're down");
    else if (game::inVehicle(self))
      why = logOnly("you're in a vehicle");
    else if (game::ragdoll(self))
      why = logOnly("you were knocked over");
    else if (g.seenAt <= 0 && backup::trouble())
      why = logOnly("it isn't over");
    if (*why && g.seenAt > 0 && airUp && heli == g.heli) // they've seen it: they go all the same
    {
      core::log("code four: cut short after they saw it: %s", why);
      stopAll();
      g.stage = Stage::Bye;
      g.stageAt = now;
      return;
    }
    if (*why)
      return brokenOff(why);
  }
  const double t = now - g.stageAt;
  // You get on with it: your arm is yours again at once. They go when they saw it, or when you'd said it anyway.
  if (g.stage != Stage::Bye && now - g.since > 0.3 && busyHands())
  {
    core::log("code four: you move on, %.1f s into it%s", now - g.since, g.seenAt > 0 ? ", they saw it" : g.asked ? ", they heard it" : "");
    stopAll();
    if (g.seenAt <= 0 && !g.asked)
    {
      g = Sign(); // (it may come once more)
      return;
    }
    if (g.seenAt <= 0)
      seen(now);
    g.stage = Stage::Bye;
    g.stageAt = now;
  }
  switch (g.stage)
  {
  case Stage::Turn:
  {
    const bool there = std::fabs(cuffing::turn(facing(g.heli) - game::heading(self))) < 25.f;
    const bool have = clips();
    if (t < (g.armed ? 0.6 : 0.25) || (g.turning && !there && t < 1.2) || (!have && t < 1.6))
      return;
    if (!have)
    {
      core::log("code four: the clips aren't in memory: understood without them");
      stopAll();
      seen(now);
      g.stage = Stage::Bye;
      g.stageAt = now;
      return;
    }
    return up(now);
  }
  case Stage::Up:
  {
    const bool playing = anim::playing(self, kArm);
    if (playing)
      g.lostAt = 0;
    else if (g.lostAt <= 0)
      g.lostAt = now;
    const double raised = seconds(kArmFrom, kArmUp), over = seconds(kArmFrom, kArmTo);
    // The arm isn't there: once more the plain way.
    const bool gone = !playing && now - g.lostAt > 0.4 && t < raised + 0.5;
    if (!g.unseen && (gone || (!g.measured && t > raised + 0.25)))
    {
      g.measured = !gone;
      if (gone || !measure())
      {
        core::log("code four: %s%s", gone ? "the game didn't play the arm" : "the arm didn't show", g.plain ? "" : ": once more, the plain way");
        if (!g.plain)
        {
          stopClips();
          g_plain = g.plain = true; // (and so from now on)
          return up(now);
        }
        g.unseen = true; // (they understand anyway)
      }
    }
    // A clip asked for is sometimes skipped by the game.
    if (g.thumbs > 0 && g.thumbs < 3 && t < raised && now - g.thumbAt > 0.3 && !anim::playing(self, kThumb))
    {
      playThumb();
      g.thumbAt = now;
      ++g.thumbs;
    }
    if (g.seenAt <= 0 && t > raised + kRead)
      seen(now);
    if (!g.thumbOff && t > seconds(kArmFrom, kArmDown) + 0.1)
    {
      g.thumbOff = true;
      anim::stop(self, kThumb);
    }
    if (t < over)
      break;
    g.stage = Stage::Bye; // (your eyes stay on them till they go)
    g.stageAt = now;
    break;
  }
  case Stage::Bye:
  case Stage::None:
    break;
  }
  if (g.seenAt <= 0)
    return;
  if (!g.answered && now - g.seenAt > kAnswer)
  {
    g.answered = true;
    radio::unit("Air one", g.line);
  }
  if (g.stage != Stage::Bye || now - g.seenAt < kLeaves)
    return;
  const int others = backup::codeFour();
  core::log("code four: Air One leaves, %d more on the way called off, %.1f s after the button", others, now - g.since);
  stopAll();
  g_offer.done();
  g = Sign();
}
} // namespace

bool enabled()
{
  load();
  return g_enabled;
}

bool on()
{
  return g.stage != Stage::None;
}

bool waits()
{
  return on() || (g_enabled && g_offer.waits(core::now()));
}

std::string hudLine()
{
  return on() ? "Signaling Air One: code 4" : "";
}

bool busy(const Ped& who)
{
  return (g.stage == Stage::Turn || g.stage == Stage::Up) && who == game::me();
}

bool can(std::string* why)
{
  load();
  const Ped self = game::me();
  Vehicle heli;
  std::string no;
  if (!g_enabled || !duty::on() || !backup::airUnit(&heli))
    no = "Air One isn't with you.";
  else if (on())
    no = "Your arm is up already.";
  else if (backup::trouble())
    no = "Not yet: it isn't over.";
  else if (game::inVehicle(self))
    no = "Get out first: the crew have to see your hand.";
  else if (game::distTo(heli) > kSees)
    no = "Air One is too far off to see your hand.";
  else if (game::dead(self) || game::ragdoll(self) || arrestscene::busy(self) || escort::busy(self) || holster::busy())
    no = "You need your hands free for that.";
  else if (game::speed(self) > 1.f || busyHands())
    no = "Stand still for a moment, so they can see it.";
  if (why)
    *why = no;
  return no.empty();
}

namespace
{
bool begin(bool asked)
{
  std::string why;
  if (!can(&why))
  {
    core::log("code four: not now: %s", why.c_str());
    return false;
  }
  const Ped self = game::me();
  const double now = core::now();
  g = Sign();
  backup::airUnit(&g.heli);
  g.since = g.stageAt = now;
  g.stage = Stage::Turn;
  g.asked = asked;
  g.plain = g_plain;
  g.armed = game::armed(self);
  if (g.armed) // (the hand that goes up is empty)
    holster::emptyHands(self);
  const Vector3 a = game::pos(self), b = game::pos(g.heli);
  const float off = cuffing::turn(facing(g.heli) - game::heading(self));
  if (game::dist2d(a, b) > 8.f && std::fabs(off) > 25.f && game::has(kTurnTo))
  {
    g.turning = true;
    TASK::TASK_ACHIEVE_HEADING(self, game::headingToGame(facing(g.heli)), 1200);
  }
  lookUp(g.heli, 8000);
  g.looked = true;
  airlight::hail(self, 1.3 + seconds(kArmFrom, kArmUp) + kRead + kWinks + 1.6);
  core::log("code four: four fingers up to Air One (%s), %.0f m off and %.0f m up, %.0f degrees to turn",
            asked ? "you said code four" : "by yourself", game::dist2d(a, b), b.z - a.z, std::fabs(off));
  return true;
}
} // namespace

bool sign()
{
  return begin(true);
}

bool hover(Vector3* off)
{
  Vehicle heli;
  if ((!on() && !g_asked) || !backup::airUnit(&heli))
    return false;
  // Up in front of you, where you look: then you needn't be turned round for it. (It isn't led about by every turn of yours:
  // only when you've looked elsewhere for a while.)
  static Vehicle s_for;
  static Spot s_at{};
  static double s_last = -1e9, s_off = 0;
  static float s_way = 0.f;
  const double now = core::now();
  const float way = game::heading(game::me());
  if (std::fabs(cuffing::turn(way - s_way)) < 70.f || on())
    s_off = now;
  if (s_for != heli || now - s_last > 2.0 || now - s_off > 3.0)
  {
    s_at = hangs(0.f, 0.f, way);
    s_for = heli;
    s_way = way;
    s_off = now;
  }
  s_last = now;
  *off = game::vec(s_at.x, s_at.y, s_at.z);
  return true;
}

void tick(double now)
{
  load();
  const Ped self = game::me();
  Vehicle heli;
  const bool up = g_enabled && duty::on() && backup::airUnit(&heli);
  if (on())
  {
    g_asked = false;
    return run(self, up, heli, now);
  }
  if (up)
    clips(); // (in memory by the time you want them)
  else
    letGo();
  Now n;
  n.up = up;
  if (up)
  {
    std::string title, where;
    float d = 0.f;
    bool code3 = false;
    n.away = game::distTo(heli);
    n.trouble = backup::trouble();
    n.call = callouts::status(&title, &d, &where, &code3) >= 2;
    n.still = game::speed(self) < 0.5f && !busyHands();
    n.side = cuffing::turn(facing(heli) - game::heading(self));
    // Not with a gun out, in the middle of a word, with a menu open, or while someone waits for you in front of you.
    n.free = can() && !input::screenTaken() && !game::armed(self) && !ui::isOpen() && !ui::menuUp() && !radio::asking() && !radio::youTalking() &&
             !voice::transmitting() && contacts::stoppedCount() == 0;
  }
  const bool now4 = g_offer.step(n, now);
  g_asked = up && g_offer.waits(now);
  if (!g_asked)
    g_said = false;
  else if (!g_said)
  {
    g_said = true;
    core::log("code four: it's over and Air One is still up, %.0f m off: you'll show them when you stand still", n.away);
  }
  if (now4 && begin(false))
    g_offer.began();
}

void clear()
{
  if (on())
    stopAll();
  g = Sign();
  g_offer = Offer{};
  g_asked = g_said = false;
  letGo();
}

void reload()
{
  g_loaded = false;
  g_plain = false;
}
} // namespace codefour
