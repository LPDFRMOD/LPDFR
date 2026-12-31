// Your own police dog: a Belgian Malinois or a German shepherd that's with you all shift.
//
//   On foot it walks at your left side (your right with a prisoner on your arm) and sits down when you stand still.
//   In the car it rides in the back seat: it jumps in and out by the door, and shares the seat with a prisoner. On a traffic
//   stop it waits in the car until you call it out.
//   On your word it goes round a stopped car or up to a person with its nose (it sits down where it smells something), runs
//   after a suspect and brings them to the ground, stays where it is, or gets petted.
//
// It's never made or taken away in your view. Nothing can hurt it. Unlocked in career mode by arrests.
// lpdfr.ini: k9_partner = 1 (every shift), k9_name, k9_breed (0 Malinois, 1 German shepherd).
#include "anim.h"
#include "arrestscene.h"
#include "dogrules.h"
#include "dogs.h"
#include "escort.h"
#include "fleet.h"
#include "police.h"
#include "radio.h"
#include "repair.h"
#include "shiftscreen.h"

#include <algorithm>
#include <cmath>

namespace k9partner
{
bool enabled = false;

namespace
{
using careerrules::Kit;
using dogrules::Pose;
constexpr uint64_t kAttach = 0x54F86920946442C7ull;   // ATTACH_ENTITY_TO_ENTITY
constexpr uint64_t kDoors = 0x187C68171888220Cull;    // GET_NUMBER_OF_VEHICLE_DOORS
constexpr uint64_t kDoorOpen = 0x5B98DBEDAAF31C6Dull; // SET_VEHICLE_DOOR_OPEN
constexpr uint64_t kDoorShut = 0xE02F15F695C3DB46ull; // SET_VEHICLE_DOOR_SHUT
constexpr uint64_t kIsMale = 0x8B7745B99260A055ull;   // IS_PED_MALE
constexpr float kPersonHigh = 1.f; // a person's own point is this far over the ground

const char* const kNames[] = {"Rex", "Kilo", "Ranger", "Bruno", "Ares", "Nova", "Athena", "Zeus", "Shadow", "Bolt"};
const std::vector<std::string> kModels[] = {{"crm_dog_malinoisbelgian_m_00", "crm_dog_malinoisbelgian_f_00"},
                                            {"crm_dog_shepherdgerman_m_00", "crm_dog_shepherdgerman_f_00"}};
std::string g_name = "Rex";
int g_breed = 0;

enum class Where
{
  Foot,
  HopIn,
  Car,
  HopOut
};
enum class Job
{
  None, // at your side, or along for the ride
  Stay,
  Sniff,     // round a car
  SniffThem, // up to a person
  Alert,
  Chase,
  Guard, // over someone it brought down
  Pet
};

Ped g_dog;
int g_blip = 0;
Where g_where = Where::Foot;
Job g_job = Job::None;
double g_jobAt = 0, g_next = 0, g_last = 0;
bool g_leaving = false, g_wasOn = false, g_toldWaits = false, g_toldHow = false;
double g_bringAt = 0, g_outSince = 0, g_stillAt = 0, g_paced = 0;
float g_pace = 0.f;
float g_high = 0.45f; // its own point over the ground (measured while it stands)
bool g_measured = false;
double g_measureAt = 0;
bool g_wasDriving = false;

// The car: which one, its seat there, and where the dog is in it.
Vehicle g_car;
int g_seat = 2;
float g_side = 1.f, g_t = 0.f, g_rate = 1.f;
Pose g_from, g_outside, g_at, g_put;
bool g_fixed = false, g_shut = true, g_called = false; // called: out of the car on your word
double g_slide = 0, g_seated = 0, g_lookAt = 0, g_shutAt = 0;
Vehicle g_door;
int g_doorIndex = 3;
float g_fixY = 0.f, g_fixZ = 0.f, g_sumY = 0.f, g_sumZ = 0.f, g_sumHead = 0.f;
int g_looks = 0;

// On its way to a place beside a car.
Pose g_walk;
Vehicle g_walkCar;
double g_walkMoved = 0;
bool g_otherWay = false;

Ped g_target; // chased, guarded, sniffed
Vehicle g_sniffed;
int g_place = 0, g_left = 0, g_noses = 0, g_stash = 0;
bool g_hit = false;
double g_noseAt = 0, g_placeAt = 0, g_barkAt = 0;

int g_petting = 0; // 0 it comes to you, 1 it sits down in front of you, 2 the clip for two
double g_petAt = 0;
Pose g_petFrom;

std::vector<Ped> g_gone; // sent home: taken away once out of sight

void setJob(Job j, double now)
{
  g_job = j;
  g_jobAt = now;
  g_next = 0;
}

float d2(const Entity& a, const Entity& b)
{
  return game::dist2d(game::pos(a), game::pos(b));
}

// ---- Fixed to a car (or to you) ----
void fix(const Entity& to, const Pose& p, bool person)
{
  ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_dog, to, TRUE); // (this frame)
  g_at = p;
  if (g_fixed && game::attached(g_dog) && std::fabs(p.x - g_put.x) + std::fabs(p.y - g_put.y) + std::fabs(p.z - g_put.z) < 0.004f &&
      std::fabs(dogrules::turn(p.yaw - g_put.yaw)) < 0.4f)
    return;
  g_put = p;
  g_fixed = true;
  // (-1: to a person themselves, not to a bone of theirs; 0: to the car's own middle.)
  ENTITY::ATTACH_ENTITY_TO_ENTITY(g_dog, to, person ? -1 : 0, game::vec(p.x, p.y, p.z), game::vec(0.f, 0.f, game::degreesToRot(p.yaw)),
                                  FALSE, FALSE, FALSE, FALSE, 2);
}

void loose()
{
  if (g_fixed && game::exists(g_dog))
    game::detach(g_dog);
  g_fixed = false;
}

// A place in the world as seen from E.
Pose seenFrom(const Entity& e, const Vector3& at, float heading)
{
  const Vector3 o = game::offset(e, 0.f, 0.f, 0.f), x = game::offset(e, 1.f, 0.f, 0.f), y = game::offset(e, 0.f, 1.f, 0.f),
                z = game::offset(e, 0.f, 0.f, 1.f);
  const float dx = at.x - o.x, dy = at.y - o.y, dz = at.z - o.z;
  auto along = [&](const Vector3& a) { return dx * (a.x - o.x) + dy * (a.y - o.y) + dz * (a.z - o.z); };
  return {along(x), along(y), along(z), dogrules::turn(heading - game::heading(e))};
}

struct Box
{
  float left = -1.f, right = 1.f, rear = -2.4f, front = 2.4f, low = -0.5f;
};
Box boxOf(const Vehicle& v)
{
  Box b;
  Vector3 mn, mx;
  if (game::modelBox(v, &mn, &mx))
    b.left = mn.x, b.right = mx.x, b.rear = mn.y, b.front = mx.y, b.low = mn.z;
  return b;
}

const char* seatBone(int seat)
{
  return seat == 2 ? "seat_pside_r" : seat == 1 ? "seat_dside_r" : "seat_pside_f";
}

dogrules::Seats seatsOf(const Vehicle& v)
{
  dogrules::Seats s;
  Vector3 at;
  s.rear = anim::bone(v, "seat_pside_r", &at) && game::passengerSeats(v) != 1;
  s.rightFree = game::seatFree(v, 2);
  s.leftFree = game::seatFree(v, 1);
  s.frontFree = game::seatFree(v, 0) && !partner::present();
  return s;
}

// One it can ride in, and where: -1 not in that one.
int seatIn(const Vehicle& v, int seat)
{
  if (!game::exists(v) || game::dead(v) || (game::has(kDoors) && VEHICLE::GET_NUMBER_OF_VEHICLE_DOORS(v) < 2))
    return -1;
  return dogrules::seatFor(seatsOf(v), seat);
}

// The top of the seat, where someone sitting there has their hips.
bool hips(const Vehicle& v, int seat, Pose* out)
{
  Vector3 at;
  if (seat == 3)
  {
    Pose l, r;
    if (!hips(v, 1, &l) || !hips(v, 2, &r))
      return false;
    *out = {0.5f * (l.x + r.x), 0.5f * (l.y + r.y) + 0.35f, 0.5f * (l.z + r.z) - 0.05f, 0.f};
    return true;
  }
  if (!anim::bone(v, seatBone(seat), &at))
    return false;
  *out = seenFrom(v, at, game::heading(v));
  return true;
}
constexpr float kCushion = -0.1f; // the seat is that much under the hips
constexpr float kPawsY = 0.12f;   // and the dog's feet belong this far ahead of them

Pose seatPose()
{
  Pose p;
  if (!hips(g_car, g_seat, &p))
    p = {g_side * 0.45f, g_seat == 0 ? 0.f : -0.9f, 0.1f, 0.f};
  return {p.x, p.y + 0.2f + g_fixY, p.z + kCushion + g_high + g_fixZ, 0.f};
}

// ---- The doors ----
void openDoor(const Vehicle& v, int seat, float side)
{
  g_door = v;
  g_doorIndex = (seat == 0 ? 0 : 2) + (side > 0.f ? 1 : 0);
  g_shut = false;
  g_shutAt = 0;
  if (game::has(kDoorOpen))
    VEHICLE::SET_VEHICLE_DOOR_OPEN(v, g_doorIndex, FALSE, FALSE);
}
void shutDoor()
{
  if (g_shut)
    return;
  g_shut = true;
  g_shutAt = 0;
  if (game::exists(g_door) && game::has(kDoorShut))
    VEHICLE::SET_VEHICLE_DOOR_SHUT(g_door, g_doorIndex, FALSE);
}

// Where it stands outside a door, and whether it can: no wall there, no car, no drop.
Pose outsideOf(const Vehicle& v, int seat, float side)
{
  const Box b = boxOf(v);
  Pose h{0.f, seat == 0 ? 0.f : -0.9f, 0.f, 0.f};
  hips(v, seat, &h);
  Pose p{side > 0.f ? b.right + 0.7f : b.left - 0.7f, h.y - 0.2f, 0.f, 90.f * side};
  const Vector3 at = game::offset(v, p.x, p.y, 0.3f);
  const Vector3 ground = fleet::onGround(at);
  p.z = seenFrom(v, ground, 0.f).z + g_high;
  return p;
}
bool roomAt(const Vehicle& v, int seat, float side)
{
  const Box b = boxOf(v);
  const Pose p = outsideOf(v, seat, side);
  if (std::fabs(p.z - g_high - b.low) > 0.9f)
    return false;
  if (game::solidBetween(game::offset(v, side > 0.f ? b.right + 0.03f : b.left - 0.03f, p.y, 0.3f),
                         game::offset(v, p.x + 0.3f * side, p.y, 0.3f), 1 | 16, v))
    return false;
  const Vector3 at = game::offset(v, p.x, p.y, 0.f);
  for (const Vehicle& o : game::nearbyVehicles(15.f, 16))
  {
    if (o == v)
      continue;
    const Box c = boxOf(o);
    const Pose q = seenFrom(o, at, 0.f);
    if (q.x > c.left - 0.2f && q.x < c.right + 0.2f && q.y > c.rear - 0.2f && q.y < c.front + 0.2f && std::fabs(q.z) < 2.f)
      return false;
  }
  return true;
}

// ---- Into the car ----
void nowIn(double now, const char* how)
{
  g_where = Where::Car;
  g_seated = now;
  g_lookAt = now + 1.2;
  g_looks = 0;
  g_sumY = g_sumZ = g_sumHead = 0.f;
  g_called = false;
  g_slide = 0;
  dogs::play(g_dog, dogs::Move::CarSit, 0.f, 1.f, 0.3f);
  core::log("k9 partner: in the car (%s), seat %d of %s", how, g_seat, game::ref(g_car).c_str());
}

// Straight onto its seat: only where you can't see it.
void putIn(const Vehicle& v, int seat, double now)
{
  dogs::letGo(g_dog);
  game::clearTasks(g_dog, true);
  shutDoor(); // (opened for it, and it didn't get that far)
  g_car = v, g_seat = seat, g_side = seat == 1 ? -1.f : 1.f;
  g_fixed = false;
  fix(g_car, seatPose(), false);
  nowIn(now, "out of your sight");
}

void hopIn(double now)
{
  dogs::letGo(g_dog);
  game::clearTasks(g_dog, false);
  g_from = seenFrom(g_car, game::pos(g_dog), game::heading(g_dog));
  g_outside = outsideOf(g_car, g_seat, g_side);
  g_t = dogrules::kInFrom;
  g_rate = 1.f;
  g_fixed = false;
  g_where = Where::HopIn;
  if (g_shut)
    openDoor(g_car, g_seat, g_side);
  dogs::play(g_dog, dogs::Move::CarIn, g_t, g_rate, 0.2f);
  core::log("k9 partner: jumps into the car by its %s, %.1f m from the door", g_side > 0.f ? "right" : "left",
            std::hypot(g_from.x - g_outside.x, g_from.y - g_outside.y));
  (void)now;
}

void hopOut(double now, bool quick)
{
  const float own = g_seat == 1 ? -1.f : g_seat == 2 ? 1.f : g_side;
  g_side = roomAt(g_car, g_seat, own) || !roomAt(g_car, g_seat, -own) || g_seat == 0 ? own : -own;
  g_from = g_at;
  g_outside = outsideOf(g_car, g_seat, g_side);
  g_t = dogrules::kOutFrom;
  g_rate = quick ? 1.7f : 1.25f;
  g_where = Where::HopOut;
  openDoor(g_car, g_seat, g_side);
  dogs::play(g_dog, dogs::Move::CarOut, g_t, g_rate, 0.25f);
  core::log("k9 partner: jumps out of the car by its %s%s", g_side > 0.f ? "right" : "left", quick ? ", quickly" : "");
  (void)now;
}

void backOnFoot(const char* why)
{
  loose();
  dogs::letGo(g_dog);
  g_where = Where::Foot;
  g_next = 0;
  g_stillAt = core::now();
  if (why)
    core::log("k9 partner: %s", why);
}

// Its feet belong on the seat: how far they are off it is measured a few times once it sits there, and put right.
void settle(double now)
{
  if (g_looks >= 5 || now < g_lookAt)
    return;
  g_lookAt = now + 0.2;
  Vector3 a, b, c, d, head;
  Pose seat;
  if (!hips(g_car, g_seat, &seat) || !anim::bone(g_dog, "skel_l_finger01", &a) || !anim::bone(g_dog, "skel_r_finger01", &b) ||
      !anim::bone(g_dog, "skel_l_toe1", &c) || !anim::bone(g_dog, "skel_r_toe1", &d))
  {
    if (++g_looks == 5)
      core::log("k9 partner: can't measure how it sits");
    return;
  }
  const Pose p[4] = {seenFrom(g_car, a, 0.f), seenFrom(g_car, b, 0.f), seenFrom(g_car, c, 0.f), seenFrom(g_car, d, 0.f)};
  float low = 1e9f, mid = 0.f;
  for (const Pose& q : p)
    low = std::min(low, q.z), mid += 0.25f * q.y;
  g_sumZ += seat.z + kCushion + 0.02f - low;
  g_sumY += seat.y + kPawsY - mid;
  if (anim::bone(g_dog, "skel_head", &head))
    g_sumHead += seenFrom(g_car, head, 0.f).z - seat.z;
  if (++g_looks < 5)
    return;
  const float up = std::max(-0.6f, std::min(0.6f, g_sumZ / 5.f)), on = std::max(-0.6f, std::min(0.6f, g_sumY / 5.f));
  core::log("k9 partner: sitting, its feet were %.2f m over the seat and %.2f m behind their place, its head %.2f m over the hips of "
            "someone there; its own point %.2f m over the ground: put right",
            -g_sumZ / 5.f, g_sumY / 5.f, g_sumHead / 5.f, g_high);
  g_from = g_at;
  g_fixZ += up, g_fixY += on;
  g_slide = now;
}

// Everything that has it fixed to a car.
void inCar(const Ped& me, double now, float dt)
{
  if (!game::exists(g_car) || game::dead(g_car))
    return backOnFoot("the car it was in is gone");
  if (g_where == Where::HopIn)
  {
    g_t += dt * g_rate;
    fix(g_car, dogrules::hopIn(g_from, g_outside, seatPose(), g_side, g_t), false);
    if (g_t > dogrules::kInLands + 0.35f)
      shutDoor();
    if (g_t >= dogrules::kInSits + 0.6f)
      nowIn(now, "by itself");
    return;
  }
  if (g_where == Where::HopOut)
  {
    g_t += dt * g_rate;
    fix(g_car, dogrules::hopOut(g_from, g_outside, g_side, g_t), false);
    if (g_t >= dogrules::kOutOver)
    {
      backOnFoot(nullptr);
      g_shutAt = now + 0.6;
    }
    return;
  }

  // Riding.
  const Vehicle mine = game::myVehicle();
  Pose at = seatPose();
  if (g_slide > 0)
  {
    const float k = float((now - g_slide) / 0.6);
    if (k >= 1.f)
      g_slide = 0;
    else
      at = dogrules::mix(g_from, at, dogrules::ease(k));
  }
  fix(g_car, at, false);
  settle(now);
  if (now >= g_next)
  {
    g_next = now + 0.5;
    if (now - g_seated > 1.0 && !dogs::playing(g_dog, dogs::Move::CarSit))
      dogs::play(g_dog, dogs::Move::CarSit);
    const int seat = dogrules::seatFor(seatsOf(g_car), g_seat);
    if (seat >= 0 && seat != g_seat)
    {
      core::log("k9 partner: makes room in the car: seat %d, was %d", seat, g_seat);
      g_from = g_at, g_seat = seat, g_slide = now;
    }
  }

  const bool out = !game::exists(mine);
  if (!out && g_outSince > 0 && mine == g_car && g_job == Job::Stay)
    setJob(Job::None, now); // (you're back in: it waited in there for that)
  if (!out)
    g_outSince = 0;
  else if (g_outSince == 0)
    g_outSince = now;
  const bool job = g_job == Job::Chase || g_job == Job::Sniff || g_job == Job::SniffThem || g_job == Job::Pet;
  if (g_job == Job::Stay && !(mine == g_car) && game::distTo(g_dog) > 150.f && !game::inSight(g_dog))
  {
    // (As on foot: told to stay, it sat in the car you left for the rest of the shift.)
    core::notify("%s comes after you.", g_name.c_str());
    setJob(Job::None, now);
  }
  bool leave = g_leaving || job;
  if (!leave && out && g_job != Job::Stay && now - g_outSince > 0.7)
  {
    // On a traffic stop it waits in the car, off the road, until you want it.
    const Ped driver = contacts::stoppedDriverNear(35.f);
    leave = g_called || !(driver.valid() && game::inVehicle(driver));
    if (!leave && !g_toldWaits)
    {
      g_toldWaits = true;
      core::notify("%s waits in the car on a traffic stop. The police menu lets it out.", g_name.c_str());
    }
  }
  if (!leave && !out && !(mine == g_car) && g_job != Job::Stay)
    leave = true; // another car: out of this one, into that one
  if (!leave || game::speed(g_car) > 1.f)
    return;
  if (game::distTo(g_dog) > 80.f && !game::inSight(g_dog) && !g_leaving)
    return backOnFoot("left far behind in the car: it catches up on foot"); // (heel puts it somewhere near you)
  hopOut(now, g_job == Job::Chase);
}

// ---- On foot ----
// Walks to a place beside a car, by one of two ways when the other doesn't get it going. TRUE once it's there.
bool walkTo(const Vehicle& v, const Pose& p, float pace, float within, double now)
{
  const Vector3 at = game::offset(v, p.x, p.y, 0.f);
  const float off = game::dist2d(game::pos(g_dog), at);
  if (off < within)
    return true;
  if (!(g_walkCar == v) || std::hypot(p.x - g_walk.x, p.y - g_walk.y) > 0.3f)
  {
    g_walkCar = v, g_walk = p;
    g_walkMoved = now;
    g_next = 0;
  }
  if (game::speed(g_dog) > 0.4f)
    g_walkMoved = now;
  else if (now - g_walkMoved > 2.0)
  {
    g_otherWay = !g_otherWay;
    g_walkMoved = now;
    g_next = 0;
    core::log("k9 partner: isn't getting to its place by the car, %.1f m off: told %s", off,
              g_otherWay ? "to keep to a place beside it" : "to go to the point");
  }
  if (now < g_next)
    return false;
  g_next = now + 4.0;
  if (g_otherWay || !game::moveTo(g_dog, fleet::onGround(game::vec(at.x, at.y, at.z + 0.3f)), pace))
    game::follow(g_dog, v, game::vec(p.x, p.y, 0.f), pace);
  return false;
}

// At your side.
void heel(const Ped& me, double now)
{
  const float d = game::distTo(g_dog), yours = game::speed(me);
  if (d > 80.f && !game::inSight(g_dog))
  {
    Vector3 spot;
    if (now >= g_next && fleet::hiddenSpot(&spot))
    {
      dogs::letGo(g_dog);
      game::teleport(g_dog, spot);
      core::log("k9 partner: %.0f m behind: catches up from out of your sight, %.0f m off", d, game::distTo(g_dog));
      g_next = 0;
    }
    else if (now >= g_next)
      g_next = now + 1.0;
    return;
  }
  if (yours > 0.35f)
    g_stillAt = now;
  if (dogs::sitting(g_dog))
  {
    if (d < 4.5f && (yours <= 0.35f || d < 1.8f))
      return dogs::sit(g_dog, now);
    dogs::rise(g_dog, now);
    g_next = 0;
    return;
  }
  if (!dogs::rise(g_dog, now))
    return;
  if (now - g_stillAt > 3.0 && d < 4.f && game::speed(g_dog) < 0.3f)
    return dogs::sit(g_dog, now);
  const float pace = dogrules::pace(d, yours);
  if (now < g_next && (pace == g_pace || now - g_paced < 0.6))
    return;
  g_next = now + 4.0;
  g_pace = pace, g_paced = now;
  if (d > 2.2f || yours > 0.35f)
    game::follow(g_dog, me, game::vec(escort::busy(me) ? 1.1f : -1.1f, -0.3f, 0.f), pace);
}

// You're in a car: it gets in with you. FALSE: it can't ride in that one.
bool board(const Vehicle& mine, double now)
{
  const int seat = seatIn(mine, 2);
  if (seat < 0)
    return false;
  const float d = d2(g_dog, mine), fast = game::speed(mine);
  if (((fast > 6.f && d > 8.f) || d > 40.f) && (!game::inSight(g_dog) || d > 60.f))
  {
    putIn(mine, seat, now);
    return true;
  }
  if (dogs::sitting(g_dog) || !dogs::rise(g_dog, now))
  {
    dogs::rise(g_dog, now);
    return true;
  }
  if (fast > 3.f)
  {
    // You're off already: after you as fast as it can.
    if (now >= g_next)
    {
      g_next = now + 1.0;
      game::goTo(g_dog, mine, 1.5f, 3.f);
      game::sprint(g_dog);
    }
    return true;
  }
  // By the door on its own side; by the other one when there's something in the way of that.
  float side = seat == 1 ? -1.f : 1.f;
  int to = seat;
  if (g_walkCar == mine && now - g_jobAt < 1.0)
    side = g_side, to = g_seat; // (looked at a moment ago)
  else
  {
    if (seat != 0 && !roomAt(mine, seat, side) && roomAt(mine, seat, -side))
    {
      side = -side;
      const dogrules::Seats s = seatsOf(mine);
      if (side < 0.f ? s.leftFree : s.rightFree)
        to = side < 0.f ? 1 : 2;
    }
    g_jobAt = now;
  }
  g_car = mine, g_seat = to, g_side = side;
  const Pose out = outsideOf(mine, to, side);
  const Pose here = seenFrom(mine, game::pos(g_dog), 0.f);
  const float off = std::hypot(here.x - out.x, here.y - out.y);
  if (off < 2.5f && g_shut)
    openDoor(mine, to, side);
  if (walkTo(mine, out, d > 8.f ? 3.f : d > 4.f ? 2.f : 1.f, 0.9f, now))
    hopIn(now);
  return true;
}

// ---- Its nose ----
Ped personHere()
{
  const Ped t = contacts::interactionTarget();
  if (t.valid() && game::exists(t) && !game::dead(t) && !game::inVehicle(t) && (contacts::isStopped(t) || contacts::inCustody(t)) &&
      game::distTo(t) < 12.f)
    return t;
  Ped best;
  float least = 12.f;
  for (const Ped& p : contacts::withYou())
    if (game::exists(p) && !game::dead(p) && !game::inVehicle(p) && game::distTo(p) < least)
      least = game::distTo(p), best = p;
  return best;
}

void result(bool hit, bool person, double now)
{
  if (hit)
  {
    ui::toast(core::fmt("%s: positive alert", g_name.c_str()),
              {person ? "It sat down: it smells drugs on them." : "It sat down by the car: it smells drugs or contraband inside.",
               person ? "Probable cause: pat them down." : "Probable cause: search the vehicle."},
              9.0);
    game::turnToFace(g_dog, person ? Entity(g_target) : Entity(g_sniffed));
    setJob(Job::Alert, now);
  }
  else
  {
    ui::toast(core::fmt("%s: no alert", g_name.c_str()),
              {person ? "It took a good sniff and showed no interest." : "It worked the whole car and showed no interest."}, 7.0);
    setJob(Job::None, now);
  }
}

void sniffCar(double now)
{
  if (!game::exists(g_sniffed) || game::speed(g_sniffed) > 2.f)
  {
    core::notify("The car is gone: %s comes back to you.", g_name.c_str());
    return setJob(Job::None, now);
  }
  const Box b = boxOf(g_sniffed);
  if (g_left < 0)
  {
    const Pose here = seenFrom(g_sniffed, game::pos(g_dog), 0.f);
    g_place = dogrules::closest(here.x, here.y, b.left, b.right, b.rear, b.front);
    g_left = dogrules::kRound;
    g_noses = 0;
    g_noseAt = 0;
    g_placeAt = now;
  }
  if (g_left == 0)
  {
    core::log("k9 partner: went round %s in %.0f s: nothing", game::ref(g_sniffed).c_str(), now - g_jobAt);
    return result(false, false, now);
  }
  const dogrules::Place p = dogrules::place(g_place, b.left, b.right, b.rear, b.front);
  if (g_noseAt > 0)
  {
    if (now - g_noseAt < 1.3)
      return;
    g_noseAt = 0;
    dogs::stop(g_dog);
    if (g_hit && g_noses++ == g_stash)
    {
      core::log("k9 partner: went round %s in %.0f s: alert at place %d", game::ref(g_sniffed).c_str(), now - g_jobAt, g_place);
      return result(true, false, now);
    }
    if (!g_hit)
      ++g_noses;
  }
  else
  {
    const bool there = walkTo(g_sniffed, {p.x, p.y, 0.f, 0.f}, game::distTo(g_dog) > 15.f ? 2.f : 1.4f, 0.75f, now);
    const bool stuck = !there && now - g_placeAt > (g_left == dogrules::kRound ? 12.0 : 5.0);
    if (!there && !stuck)
      return;
    if (p.nose && (there || (g_hit && g_noses == g_stash))) // (something in the way there: its nose goes down where it is)
    {
      game::clearTasks(g_dog, false);
      dogs::play(g_dog, dogs::Move::Sniff, float(core::randInt(0, 60)) / 10.f, 1.f, 0.25f);
      g_noseAt = now;
      return;
    }
    if (p.nose)
      ++g_noses;
  }
  ++g_place;
  --g_left;
  g_placeAt = now;
}

void sniffThem(double now)
{
  if (!game::exists(g_target) || game::dead(g_target) || game::inVehicle(g_target) || now - g_jobAt > 25.0)
    return setJob(Job::None, now);
  if (g_noseAt > 0)
  {
    if (now - g_noseAt < 2.8)
      return;
    dogs::stop(g_dog);
    const bool hit = persona::of(g_target).contraband;
    core::log("k9 partner: sniffed %s: %s", game::ref(g_target).c_str(), hit ? "alert" : "nothing");
    return result(hit, true, now);
  }
  if (d2(g_dog, g_target) < 1.3f)
  {
    game::clearTasks(g_dog, false);
    dogs::play(g_dog, dogs::Move::Sniff, 0.f, 1.f, 0.25f);
    g_noseAt = now;
  }
  else if (now >= g_next)
  {
    g_next = now + 2.0;
    game::goTo(g_dog, g_target, 0.9f, d2(g_dog, g_target) > 8.f ? 2.f : 1.f);
  }
}

// ---- After someone ----
bool in(const std::vector<Ped>& all, const Ped& p)
{
  return std::find(all.begin(), all.end(), p) != all.end();
}

// Whoever it could be sent after: a runner first, then someone fighting you. (Looked for a few times a second.)
Ped quarry(double now, bool afresh = false)
{
  static Ped s_who;
  static double s_at = 0;
  if (!afresh && now - s_at < 0.3 && now >= s_at)
    return game::exists(s_who) && !game::dead(s_who) ? s_who : Ped{};
  s_at = now;
  s_who = Ped{};
  float least = 130.f;
  for (const Ped& p : pursuit::runnersOnFoot())
    if (game::exists(p) && !game::dead(p) && !game::inVehicle(p) && !contacts::isStopped(p) && !contacts::inCustody(p) &&
        game::distTo(p) < least)
      least = game::distTo(p), s_who = p;
  if (s_who.valid())
    return s_who;
  least = 45.f;
  for (const std::vector<Ped>& some : {scene::brawlers(), scene::attackers(), callouts::hostiles(), pursuit::fighters()})
    for (const Ped& p : some)
      if (game::exists(p) && !game::dead(p) && !game::inVehicle(p) && game::isHuman(p) && !game::isCop(p) && !contacts::inCustody(p) &&
          !arrestscene::fallen(p) && game::distTo(p) < least)
        least = game::distTo(p), s_who = p;
  return s_who;
}

void chase(double now)
{
  const Ped t = g_target;
  const bool still = game::exists(t) && !game::dead(t) && !game::inVehicle(t) && !contacts::inCustody(t) &&
                     (pursuit::involves(t) || in(scene::brawlers(), t) || in(scene::attackers(), t) || in(callouts::hostiles(), t)) &&
                     !(contacts::isStopped(t) && !scene::brawling(t));
  if (!still)
  {
    core::log("k9 partner: called off after %.0f s: %s", now - g_jobAt,
              !game::exists(t) || game::dead(t) ? "they're gone" : game::inVehicle(t) ? "they're in a vehicle" : "they've given up");
    return setJob(Job::None, now);
  }
  if (now - g_jobAt > 75.0 || game::distTo(t) > 260.f)
  {
    core::notify("%s lost them.", g_name.c_str());
    return setJob(Job::None, now);
  }
  const float d = d2(g_dog, t);
  if (d < 15.f)
    arrestscene::standBy();
  if (d < 3.5f)
    ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_dog, t, TRUE);
  if (d < 2.3f && std::fabs(game::pos(g_dog).z - game::pos(t).z) < 1.5f && dogs::bringDown(g_dog, t))
  {
    g_barkAt = now + 1.8;
    return setJob(Job::Guard, now);
  }
  if (now >= g_next)
  {
    g_next = now + 0.7;
    game::goTo(g_dog, t, 0.4f, 3.f);
    game::sprint(g_dog);
  }
}

// Over whoever it brought down, barking, until they're in somebody's hands.
void guard(double now)
{
  const Ped t = g_target;
  const double in = now - g_jobAt;
  if (in < 1.5)
  {
    if (game::exists(t))
      ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(g_dog, t, TRUE);
    return; // (still in the leap)
  }
  if (!game::exists(t) || game::dead(t) || contacts::inCustody(t) || arrestscene::busy(t) || !contacts::isStopped(t) || in > 180.0)
    return setJob(Job::None, now);
  const float d = d2(g_dog, t);
  if (d > 2.6f)
  {
    if (now >= g_next)
      g_next = now + 2.0, game::goTo(g_dog, t, 1.4f, d > 6.f ? 3.f : 1.5f);
  }
  else if (now >= g_barkAt)
  {
    g_barkAt = now + 3.0 + core::randFloat(0.f, 2.f);
    dogs::bark(g_dog, t);
  }
}

// ---- Petting it ----
uint32_t petDict(const Ped& me)
{
  const bool male = !game::has(kIsMale) || PED::IS_PED_MALE(me) != FALSE;
  return core::joaat(male ? "gameplay@creatures@land@mammal@dog@x-large@interaction@male@pat"
                          : "gameplay@creatures@land@mammal@dog@x-large@interaction@female@pat");
}

// You want something else of it halfway: it's no longer fixed to you, and your own clip ends too. (Told to stay, come or
// sniff, it stayed fixed in front of you, wherever you went.)
void stopPetting()
{
  if (g_job != Job::Pet)
    return;
  const Ped me = game::me();
  const uint32_t dict = petDict(me);
  if (g_petting == 2)
  {
    anim::stop(me, {dict, core::joaat("pat_01")});
    anim::stop(g_dog, {dict, core::joaat("pat_01_animal")});
  }
  if (g_petting > 0)
    loose();
  anim::drop(dict);
  g_petting = 0;
}

void petting(const Ped& me, double now)
{
  const uint32_t dict = petDict(me);
  const anim::Clip yours{dict, core::joaat("pat_01")}, its{dict, core::joaat("pat_01_animal")};
  // In front of you, looking at you: read off the clip, your hand is on its head there.
  const Pose place{0.08f, 0.95f, g_high - kPersonHigh, 180.f};
  const auto over = [&](const char* why) {
    core::log("k9 partner: petting over after %.0f s: %s", now - g_jobAt, why);
    anim::stop(me, yours);
    anim::stop(g_dog, its);
    if (g_petting > 0)
      loose();
    if (g_petting == 2 && now - g_petAt > 4.0)
      dogs::play(g_dog, dogs::Move::Sit); // (it ends sitting: it stays like that at your side)
    else
      dogs::letGo(g_dog);
    anim::drop(dict);
    g_petting = 0;
    setJob(Job::None, now);
  };
  if (game::inVehicle(me) || game::ragdoll(me) || (g_petting > 0 && g_petting < 2 && game::speed(me) > 0.8f) || quarry(now).valid())
    return over("you've something else to do");
  const bool loaded = anim::ready(dict);
  if (g_petting == 0)
  {
    if (now - g_jobAt > 10.0)
      return over("it didn't get to you");
    if (dogs::sitting(g_dog) && game::distTo(g_dog) < 2.2f && loaded && game::speed(me) < 0.3f)
      dogs::letGo(g_dog);
    if (game::distTo(g_dog) < 2.2f && loaded && game::speed(me) < 0.3f)
    {
      if (game::armed(me))
        holster::emptyHands(me);
      game::clearTasks(g_dog, false);
      g_petFrom = seenFrom(me, game::pos(g_dog), game::heading(g_dog));
      g_petting = 1, g_petAt = now;
      g_fixed = false;
    }
    else if (dogs::sitting(g_dog))
      dogs::rise(g_dog, now);
    else if (now >= g_next)
      g_next = now + 2.0, game::goTo(g_dog, me, 1.1f, game::distTo(g_dog) > 6.f ? 2.f : 1.f);
    return;
  }
  // Round to the front of you, not through you.
  const float k = dogrules::ease(float((now - g_petAt) / 0.9));
  if (g_petting == 1)
  {
    const float a0 = std::atan2(g_petFrom.x, g_petFrom.y), a1 = std::atan2(place.x, place.y);
    const float r0 = std::max(0.7f, std::hypot(g_petFrom.x, g_petFrom.y)), r1 = std::hypot(place.x, place.y);
    const float a = a0 + (a1 - a0) * k, r = r0 + (r1 - r0) * k;
    fix(me, {r * std::sin(a), r * std::cos(a), g_petFrom.z + (place.z - g_petFrom.z) * k,
             dogrules::turn(g_petFrom.yaw + dogrules::turn(place.yaw - g_petFrom.yaw) * k)},
        true);
    if (now - g_petAt > 0.6)
      dogs::sit(g_dog, now);
    if (now - g_petAt < 3.2)
      return;
    dogs::stop(g_dog);
    anim::How how;
    how.in = 0.35f, how.out = 0.4f;
    anim::play(me, yours, how);
    how.flags = anim::kHoldEnd;
    anim::play(g_dog, its, how);
    g_petting = 2, g_petAt = now;
    core::log("k9 partner: you pet it");
    return;
  }
  fix(me, place, true);
  if (now - g_petAt > 5.1)
    return over("done");
  if (now - g_petAt > 0.8 && !anim::playing(me, yours))
    return over("the clip stopped");
}

// ---- Coming and going ----
void forget()
{
  game::blipRemove(g_blip);
  g_dog = Ped{};
  g_where = Where::Foot;
  g_fixed = false;
  g_leaving = false;
  g_petting = 0;
  g_job = Job::None;
  g_target = Ped{};
}

void takeAway(Ped& p)
{
  game::unclaim(p);
  game::removePed(p);
}

void bringIt(bool shift)
{
  const Ped me = game::me();
  Vector3 at = game::offset(me, -1.6f, -12.f, 0.f);
  fleet::hiddenSpot(&at);
  forget();
  g_dog = fleet::spawnPed(kModels[std::max(0, std::min(1, g_breed))], at, game::heading(me));
  if (!game::exists(g_dog))
  {
    g_dog = Ped{};
    core::log("k9 partner: the game wouldn't make the dog");
    if (!shift)
      core::notify("Your K9 partner can't make it right now. Try again in a moment.");
    return;
  }
  game::keep(g_dog);
  game::claim(g_dog);
  game::ignoreWorld(g_dog, true);
  game::setInvincible(g_dog, true);
  dogs::ready();
  g_blip = game::blipAdd(game::pos(g_dog), "blip_style_friendly", "blip_npc_target");
  game::blipColour(g_blip, {"color_blue"});
  game::blipScale(g_blip, 0.6f);
  g_measured = false;
  g_fixY = g_fixZ = 0.f; // (how it sits is measured in the first car)
  g_stillAt = core::now();
  core::log("k9 partner: %s joins you, %.0f m off", g_name.c_str(), game::distTo(g_dog));
  if (g_toldHow)
    return core::notify("%s is with you.", g_name.c_str());
  g_toldHow = true;
  ui::toast(core::fmt("%s is with you", g_name.c_str()),
            {"It rides in the back and walks at your side.",
             "In the police menu, under its name: sniff a car or a person, go after a suspect, stay, come."},
            10.0);
}

void goneTick()
{
  for (size_t i = 0; i < g_gone.size();)
  {
    Ped p = g_gone[i];
    if (game::exists(p) && game::inSight(p) && game::distTo(p) < 200.f)
    {
      ++i;
      continue;
    }
    if (game::exists(p))
      takeAway(p);
    g_gone.erase(g_gone.begin() + long(i));
  }
}

void walkOff()
{
  dogs::letGo(g_dog);
  if (g_shutAt == 0)
    shutDoor(); // (sent home as it was about to get in)
  if (!game::inSight(g_dog))
    takeAway(g_dog);
  else
  {
    game::clearTasks(g_dog, false);
    game::wander(g_dog);
    g_gone.push_back(g_dog);
  }
  core::log("k9 partner: goes home");
  forget();
}
} // namespace

bool present()
{
  return game::exists(g_dog) && !game::dead(g_dog) && !g_leaving;
}

Ped ped()
{
  return present() ? g_dog : Ped{};
}

std::string name()
{
  return g_name;
}

void bring()
{
  if (!duty::on())
    return core::notify("Go on duty first.");
  if (present())
    return core::notify("%s is already with you.", g_name.c_str());
  if (career::refused(Kit::K9Partner))
    return;
  if (g_leaving && game::exists(g_dog) && !game::dead(g_dog))
  {
    // Sent home a moment ago and still in the car: it stays. (A second dog was made, and nobody saw to this one again.)
    g_leaving = false;
    g_blip = game::blipAdd(game::pos(g_dog), "blip_style_friendly", "blip_npc_target");
    game::blipColour(g_blip, {"color_blue"});
    game::blipScale(g_blip, 0.6f);
    core::log("k9 partner: stays after all");
    return core::notify("%s is with you.", g_name.c_str());
  }
  bringIt(false);
}

void sendHome()
{
  g_bringAt = 1e18; // (not back by itself before the next shift)
  if (!game::exists(g_dog))
    return forget();
  game::blipRemove(g_blip);
  if (g_job == Job::Pet)
    stopPetting(), dogs::letGo(g_dog);
  setJob(Job::None, core::now());
  if (g_where == Where::Foot)
    return walkOff();
  if (!game::inSight(g_dog) && g_where == Where::Car)
  {
    loose();
    takeAway(g_dog);
    return forget();
  }
  g_leaving = true; // out of the car first
}

void sendAfter()
{
  const double now = core::now();
  if (!present())
    return core::notify("Your K9 partner isn't with you.");
  const Ped t = quarry(now, true);
  if (!t.valid())
    return core::notify("Nobody for %s to go after.", g_name.c_str());
  g_target = t;
  g_called = true;
  stopPetting();
  dogs::letGo(g_dog);
  setJob(Job::Chase, now);
  core::notify("%s is after %s!", g_name.c_str(), persona::name(t).c_str());
  core::log("k9 partner: sent after %s, %.0f m from it", game::ref(t).c_str(), d2(g_dog, t));
}

void sniff()
{
  const double now = core::now();
  if (!present())
    return core::notify("Your K9 partner isn't with you.");
  const Vehicle v = k9::carHere();
  const Ped p = game::exists(v) ? Ped{} : personHere();
  if (!game::exists(v) && !p.valid())
    return core::notify("%s sniffs people you stopped and their cars: stand by one.", g_name.c_str());
  stopPetting();
  dogs::letGo(g_dog);
  g_called = true;
  g_noseAt = 0;
  if (p.valid())
  {
    g_target = p;
    setJob(Job::SniffThem, now);
    return core::notify("%s goes up to %s.", g_name.c_str(), persona::name(p).c_str());
  }
  g_sniffed = v;
  g_left = -1;
  Ped owner = contacts::ownerOf(v);
  if (!owner.valid())
    owner = game::driverOf(v);
  g_hit = persona::vehicle(v, owner).contraband || (owner.valid() && persona::of(owner).contraband);
  g_stash = dogrules::stash(core::joaat(game::ref(v).c_str()));
  setJob(Job::Sniff, now);
  core::notify("%s goes round the car.", g_name.c_str());
}

void stay()
{
  if (!present())
    return core::notify("Your K9 partner isn't with you.");
  stopPetting();
  setJob(Job::Stay, core::now());
  core::notify("%s stays there.", g_name.c_str());
}

void heel()
{
  if (!present())
    return core::notify("Your K9 partner isn't with you.");
  g_called = true;
  stopPetting();
  dogs::rise(g_dog, core::now());
  setJob(Job::None, core::now());
  core::notify("%s comes to you.", g_name.c_str());
}

void pet()
{
  if (!present() || game::inVehicle(game::me()))
    return;
  g_petting = 0;
  g_called = true;
  setJob(Job::Pet, core::now());
}

void addRows(ui::Items& items)
{
  if (!present())
    return;
  const double now = core::now();
  const std::string& n = g_name;
  items.push_back(ui::section(core::fmt("%s, your K9 partner", n.c_str())));
  if (const Ped t = quarry(now); t.valid() && g_job != Job::Chase)
  {
    items.push_back(ui::colored(ui::action(core::fmt("Send %s after %s", n.c_str(), persona::name(t).c_str()),
                                           "It runs them down and keeps them on the ground until you cuff them.",
                                           [] {
                                             ui::close();
                                             sendAfter();
                                           }),
                                ui::kRed));
    items.back().now = ui::worth::kSendDog;
  }
  if (g_job != Job::Sniff && g_job != Job::SniffThem)
  {
    const bool car = game::exists(k9::carHere());
    const Ped p = car ? Ped{} : personHere();
    if (car || p.valid())
    {
      items.push_back(ui::colored(ui::action(car ? core::fmt("%s: sniff the car", n.c_str())
                                                 : core::fmt("%s: sniff %s", n.c_str(), persona::name(p).c_str()),
                                             "It sits down when it smells drugs or contraband: probable cause for a search.",
                                             [] {
                                               ui::close();
                                               sniff();
                                             }),
                                  ui::kAmber));
      items.back().now = ui::worth::kDogSniff;
    }
  }
  if (g_where == Where::Car && !game::inVehicle(game::me()))
    items.push_back(ui::action(core::fmt("Let %s out of the car", n.c_str()), "It comes to your side.", [] { heel(); }));
  else if (g_job == Job::None)
    items.push_back(ui::action(core::fmt("%s: stay here", n.c_str()), "It waits where it is until you call it.", [] { stay(); }));
  else
    items.push_back(ui::action(core::fmt("%s: come here", n.c_str()), "It drops what it's doing and comes to you.", [] { heel(); }));
  if (!game::inVehicle(game::me()) && g_job != Job::Pet && !quarry(now).valid())
    items.push_back(ui::action(core::fmt("Pet %s", n.c_str()), "Good dog. Stand still for it.", [] {
      ui::close();
      pet();
    }));
}

void settingsRows(ui::Items& items)
{
  if (!career::unlocked(Kit::K9Partner))
    return career::lockedRows(items, {Kit::K9Partner});
  items.push_back(ui::toggle("K9 partner", &enabled,
                             "Your own police dog comes along every shift: it rides with you, sniffs cars and people you stopped and "
                             "brings runners down.",
                             [] {
                               saveSettings();
                               if (enabled && duty::on() && !present())
                                 bring();
                               else if (!enabled && present())
                                 sendHome();
                             }));
  // (Left and right only move these two numbers: what they were moved to is taken over here.)
  static int s_name = -1, s_breed = -1;
  static std::string s_shown;
  static std::vector<std::string> s_names;
  if (s_names.empty())
    s_names.assign(std::begin(kNames), std::end(kNames));
  if (std::find(s_names.begin(), s_names.end(), g_name) == s_names.end())
    s_names.push_back(g_name); // (one of your own, from lpdfr.ini)
  if (s_name >= 0 && s_name < int(s_names.size()) && s_shown == g_name && s_names[size_t(s_name)] != g_name)
  {
    g_name = s_names[size_t(s_name)];
    saveSettings();
  }
  s_name = int(std::find(s_names.begin(), s_names.end(), g_name) - s_names.begin());
  s_shown = g_name;
  if (s_breed >= 0 && s_breed != g_breed)
    saveSettings();
  s_breed = g_breed;
  items.push_back(ui::choice("Its name", s_names, &s_name, "For a name of your own, set k9_name in lpdfr.ini."));
  items.push_back(ui::choice("Its breed", {"Belgian Malinois", "German shepherd"}, &g_breed, "From the next time it joins you."));
}

void tick(double now)
{
  const float dt = float(std::max(0.0, std::min(0.1, now - g_last)));
  g_last = now;
  dogs::tick(now);
  goneTick();
  if (g_shutAt > 0 && now >= g_shutAt)
    shutDoor();
  const bool on = duty::on();
  if (!on && g_wasOn && game::exists(g_dog) && !g_leaving)
    sendHome();
  if (on && !g_wasOn)
    g_bringAt = now + 2.0, g_toldWaits = false;
  g_wasOn = on;

  const Ped me = game::me();
  if (!game::exists(me))
    return;
  if (on && enabled && !game::exists(g_dog) && now >= g_bringAt && !game::dead(me))
  {
    const bool open = career::unlocked(Kit::K9Partner);
    const bool busy = shiftscreen::up() || repair::up();
    g_bringAt = now + (busy ? 1.0 : open ? 60.0 : 10.0);
    if (open && !busy)
      bringIt(true);
  }
  if (!g_dog.valid())
    return;
  if (!game::exists(g_dog) || game::dead(g_dog))
  {
    core::log("k9 partner: the dog is %s: another comes in a while", game::exists(g_dog) ? "dead" : "gone");
    if (game::exists(g_dog))
      game::unclaim(g_dog), game::release(g_dog);
    forget();
    g_bringAt = now + 20.0;
    return;
  }
  dogs::ready(); // (kept in memory while it's with you)
  if (g_blip)
    game::blipMove(g_blip, game::pos(g_dog));

  if (g_where != Where::Foot)
    return inCar(me, now, dt);
  if (g_leaving)
    return walkOff();

  // How high its own point is, for its seat in the car.
  if (now >= g_measureAt && game::speed(g_dog) < 0.2f && !game::attached(g_dog) && !dogs::sitting(g_dog))
  {
    g_measureAt = now + 2.0;
    const Vector3 p = game::pos(g_dog);
    const float h = p.z - fleet::onGround(p).z;
    if (h > 0.05f && h < 1.3f)
    {
      if (!g_measured)
        core::log("k9 partner: its own point is %.2f m over the ground", h);
      g_high = g_measured ? g_high + 0.5f * (h - g_high) : h;
      g_measured = true;
    }
  }
  if (game::dead(me))
    return;

  // Someone swings at you: it goes for them without being told.
  if (g_job == Job::None || g_job == Job::Stay)
    for (const Ped& p : scene::brawlers())
      if (game::exists(p) && !game::dead(p) && !game::inVehicle(p) && !arrestscene::fallen(p) && !contacts::isStopped(p) &&
          d2(g_dog, p) < 15.f && game::distTo(p) < 15.f)
      {
        g_target = p;
        dogs::letGo(g_dog);
        setJob(Job::Chase, now);
        core::log("k9 partner: goes for %s, who went for you", game::ref(p).c_str());
        break;
      }

  const Vehicle mine = game::myVehicle();
  const bool driving = game::exists(mine) && game::speed(mine) > 1.5f;
  if (game::exists(mine) != g_wasDriving)
    g_wasDriving = !g_wasDriving, g_next = 0; // (in or out of a car just now: told anew at once)
  // The door opened for it is shut again when you drive off or get out before it's in. (It stayed open, and the next car's
  // wasn't opened for it.)
  if (!g_shut && g_shutAt == 0 && !(game::exists(mine) && mine == g_door && game::speed(mine) <= 3.f))
    shutDoor();
  switch (g_job)
  {
  case Job::Chase: return chase(now);
  case Job::Guard: return guard(now);
  case Job::Sniff:
    if (!driving)
      return sniffCar(now);
    break; // (you're driving: it comes along)
  case Job::SniffThem:
    if (!driving)
      return sniffThem(now);
    break;
  case Job::Alert:
    if (now - g_jobAt > 14.0 || game::distTo(g_dog) > 30.f || driving)
      return setJob(Job::None, now);
    if (now - g_jobAt > 0.9)
      dogs::sit(g_dog, now);
    return;
  case Job::Stay:
    if (game::distTo(g_dog) > 150.f && !game::inSight(g_dog))
    {
      core::notify("%s comes after you.", g_name.c_str());
      return setJob(Job::None, now);
    }
    if (now - g_jobAt > 0.3)
      dogs::sit(g_dog, now);
    return;
  case Job::Pet: return petting(me, now);
  default: break;
  }
  if (g_job != Job::None)
    setJob(Job::None, now);

  // A runner, and it's near: one button sends it. (Close enough to tackle them yourself, that comes first.)
  if (const Ped t = quarry(now); t.valid() && pursuit::involves(t) && !game::exists(mine) && game::distTo(t) > 4.f &&
                                 game::distTo(t) < 80.f && game::distTo(g_dog) < 40.f)
  {
    arrestscene::standBy();
    if (prompt::offer(core::fmt("Send %s after them", g_name.c_str()), [] { sendAfter(); }))
      return;
  }

  if (game::exists(mine) && board(mine, now))
    return;
  if (game::exists(mine) && game::speed(mine) > 2.f && game::distTo(g_dog) > 80.f)
    return; // (nothing it can ride in: it finds you when you get out)
  heel(me, now);
}

void saveSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  ini.seti("k9_partner", enabled ? 1 : 0);
  ini.set("k9_name", g_name);
  ini.seti("k9_breed", g_breed);
  ini.save(core::iniPath());
}

void load()
{
  core::Ini ini;
  ini.load(core::iniPath());
  enabled = ini.geti("k9_partner", 0) != 0;
  g_name = ini.get("k9_name", "Rex");
  if (g_name.empty() || g_name.size() > 20)
    g_name = "Rex";
  g_breed = std::max(0, std::min(1, ini.geti("k9_breed", 0)));
}

void clear()
{
  shutDoor();
  if (game::exists(g_dog))
  {
    loose();
    dogs::letGo(g_dog);
    if (g_where == Where::Foot)
      g_gone.push_back(g_dog);
    else
      takeAway(g_dog); // (let go inside a car it would be thrown out of it)
  }
  for (Ped& p : g_gone)
    if (game::exists(p))
    {
      if (game::inSight(p))
      {
        // In your view it's only let go: it doesn't vanish.
        game::setInvincible(p, false);
        game::unclaim(p);
        game::ignoreWorld(p, false);
        game::release(p);
      }
      else
        takeAway(p);
    }
  g_gone.clear();
  forget();
  g_wasOn = false;
  dogs::clear();
}
} // namespace k9partner
