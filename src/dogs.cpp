// A police dog's moves (dogs.h).
#include "dogs.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "anim.h"
#include "arrestscene.h"
#include "police.h"

namespace dogs
{
namespace
{
#define DOGS_DICT "gameplay@creatures@land@mammal@dog@x-large@"
#define DOGS_CAR "ambient@scenarios@creatures@land@mammal@dog@x-large@jump_into_car@"
struct Clip
{
  const char *dict, *name;
  float full;
  uint32_t flags;
};
// (In the order of Move.)
constexpr Clip kClips[] = {
    {DOGS_DICT "generic@sit@normal@idle@transition@normal_to_sit", "idle_transition", 2.867f, anim::kHoldEnd},
    {DOGS_DICT "generic@sit@normal@idle", "idle", 4.867f, anim::kLoop},
    {DOGS_DICT "generic@normal@idle@transition@sit_to_normal", "idle_transition", 2.133f, 0},
    {DOGS_DICT "generic@sniff@idle", "idle", 9.333f, anim::kLoop},
    {DOGS_DICT "melee@charge", "att_run_charge_high_01", 2.533f, 0},
    {DOGS_CAR "stand_enter", "enter", 6.467f, anim::kHoldEnd},
    {DOGS_CAR "stand_exit", "exit", 3.667f, anim::kHoldEnd},
    {DOGS_CAR "base", "base", 8.2f, anim::kLoop}};
static_assert(sizeof(kClips) / sizeof(kClips[0]) == size_t(Move::Count), "one clip for each move");
constexpr float kLeapsAt = 1.15f; // the last stride before it is in the air
constexpr uint64_t kBark = 0xC94D0C0D7C403E07ull; // TASK_BARK

enum class Seat
{
  Up,
  Going,
  Down,
  Rising
};
struct Body
{
  Ped dog;
  Seat seat = Seat::Up;
  double since = 0;
  int again = 0;
};
std::vector<Body> g_bodies;
double g_wanted = -1e9;
bool g_asked = false;

anim::Clip clip(Move m)
{
  static anim::Clip k[size_t(Move::Count)] = {};
  if (!k[0].dict)
    for (size_t i = 0; i < size_t(Move::Count); ++i)
      k[i] = {core::joaat(kClips[i].dict), core::joaat(kClips[i].name)};
  return k[size_t(m)];
}

Body& body(const Ped& dog)
{
  for (Body& b : g_bodies)
    if (b.dog == dog)
      return b;
  Body b;
  b.dog = dog;
  g_bodies.push_back(b);
  return g_bodies.back();
}
} // namespace

bool ready()
{
  g_wanted = core::now();
  g_asked = true;
  bool all = true;
  for (size_t i = 0; i < size_t(Move::Count); ++i)
    all &= anim::ready(clip(Move(i)).dict);
  return all;
}

void play(const Ped& dog, Move m, float from, float rate, float in)
{
  const Clip& c = kClips[size_t(m)];
  anim::How how;
  how.from = std::max(0.f, std::min(0.98f, from / c.full));
  how.rate = rate;
  how.in = in;
  how.out = 0.3f;
  how.flags = c.flags;
  anim::play(dog, clip(m), how);
}

bool playing(const Ped& dog, Move m)
{
  return anim::playing(dog, clip(m));
}

void stop(const Ped& dog)
{
  if (game::exists(dog))
    for (size_t i = 0; i < size_t(Move::Count); ++i)
      anim::stop(dog, clip(Move(i)));
}

void sit(const Ped& dog, double now)
{
  if (!game::exists(dog) || !ready())
    return;
  Body& b = body(dog);
  if (b.seat == Seat::Up || b.seat == Seat::Rising)
  {
    game::clearTasks(dog, false);
    game::standStill(dog, -1);
    play(dog, Move::ToSit, 0.f, 1.2f, 0.3f);
    b.seat = Seat::Going, b.since = now;
  }
  else if (b.seat == Seat::Going && now - b.since > double(kClips[0].full) / 1.2 - 0.3)
  {
    play(dog, Move::Sit);
    b.seat = Seat::Down, b.since = now;
  }
  else if (b.seat == Seat::Down && now - b.since > 1.0 && !playing(dog, Move::Sit))
  {
    if (++b.again <= 5) // (the game now and then skips a clip it's asked for)
      core::log("dog %s: the sitting clip had stopped: begun again", game::ref(dog).c_str());
    play(dog, Move::Sit);
    b.since = now;
  }
}

bool sitting(const Ped& dog)
{
  return std::any_of(g_bodies.begin(), g_bodies.end(),
                     [&](const Body& b) { return b.dog == dog && (b.seat == Seat::Going || b.seat == Seat::Down); });
}

bool rise(const Ped& dog, double now)
{
  Body& b = body(dog);
  constexpr float kFrom = 0.3f, kRate = 1.5f;
  if (b.seat == Seat::Going || b.seat == Seat::Down)
  {
    // (The sitting clip loops: stopped, or it's there again when the next one ends.)
    anim::stop(dog, clip(Move::Sit));
    anim::stop(dog, clip(Move::ToSit));
    play(dog, Move::Up, kFrom, kRate, 0.2f);
    b.seat = Seat::Rising, b.since = now;
    return false;
  }
  if (b.seat == Seat::Rising && now - b.since < double((kClips[size_t(Move::Up)].full - kFrom) / kRate) - 0.35)
    return false;
  if (b.seat == Seat::Rising)
  {
    b.seat = Seat::Up;
    anim::stop(dog, clip(Move::Up));
  }
  return true;
}

void letGo(const Ped& dog)
{
  stop(dog);
  body(dog).seat = Seat::Up;
}

void bark(const Ped& dog, const Entity& at)
{
  if (game::exists(dog) && game::exists(at) && game::has(kBark))
    TASK::TASK_BARK(dog, at, FALSE);
}

bool bringDown(const Ped& dog, const Ped& who)
{
  if (!game::exists(dog) || !game::exists(who) || game::dead(who) || game::inVehicle(who))
    return false;
  const Vector3 d = game::pos(dog), w = game::pos(who);
  const float off = game::dist2d(d, w), theirs = game::speed(who), its = game::speed(dog);
  if (!pursuit::broughtDown(dog, who))
  {
    if (pursuit::involves(who))
      return false; // (over already)
    // Someone going for you or an officer, on no pursuit: stopped where they fall, as when your partner grabs them.
    game::clearTasks(who, true);
    contacts::stop(who, false, true);
    contacts::disarm(who);
    contacts::hold(who, 20.0);
    persona::conduct(who).fought = true;
    scene::calmed(who);
  }
  const bool fell = arrestscene::fall(who, dog);
  if (!fell)
    game::handsUp(who, game::me(), -1);
  letGo(dog);
  if (ready())
  {
    game::setHeading(dog, std::atan2(-(w.x - d.x), w.y - d.y) * 57.29578f);
    play(dog, Move::Leap, kLeapsAt, 1.f, 0.12f);
  }
  core::log("dog %s: leaps at %s from %.1f m off (they ran %.1f m/s, the dog %.1f): %s", game::ref(dog).c_str(), game::ref(who).c_str(),
            off, theirs, its, fell ? "down they go" : "no clip for it, hands up");
  return true;
}

void tick(double now)
{
  g_bodies.erase(std::remove_if(g_bodies.begin(), g_bodies.end(), [](const Body& b) { return !game::exists(b.dog); }), g_bodies.end());
  if (g_asked && now - g_wanted > 30.0 && g_bodies.empty())
  {
    g_asked = false;
    for (size_t i = 0; i < size_t(Move::Count); ++i)
      anim::drop(clip(Move(i)).dict);
  }
}

void clear()
{
  g_bodies.clear();
}
} // namespace dogs
