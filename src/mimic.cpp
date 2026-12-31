// "Copy my car": see mimicrules.h for what the other car does. Every frame it is given your car's own speed, slide and
// turn, so it moves as yours does, in the same moment. Its driver is told to do the same (gas straight ahead, brakes when
// you brake), which gives the engine, the brake lights and rolling wheels; the front wheels are turned as yours are.
// First it pulls out in front of you and lines up with your car, driven the same way along a curve of its own.
#include "mimic.h"

#include "fleet.h"
#include "input.h"
#include "main.h"
#include "mimicrules.h"
#include "police.h"
#include "pullover.h"

namespace mimic
{
namespace
{
constexpr uint64_t kForward = 0x60ED09180606D50Bull;  // SET_VEHICLE_FORWARD_SPEED(vehicle, m/s, BOOL)
constexpr uint64_t kVelocity = 0x91692E90E3664484ull; // SET_ENTITY_VELOCITY(entity, vec3)
constexpr uint64_t kAngular = 0x6C024422F1CAC1EAull;  // SET_ENTITY_ANGULAR_VELOCITY(entity, vec3)
constexpr uint64_t kSteer = 0x1611B03C7B2551EEull;    // SET_VEHICLE_STEER_BIAS(vehicle, -1 right .. 1 left): held for a frame
constexpr uint64_t kInput = 0x2FB102F52A8CC950ull;    // the pedals of a car: (vehicle, which, out float)
constexpr uint32_t kGas = 0xEA0151DCu, kBrake = 0x0E83633Cu, kHand = 0x281E61A5u;
constexpr uint64_t kInBurnout = 0x03F9F3B7C0AFD657ull, kBurnout = 0x59D3075D3CDA5945ull, kHandbrake = 0x3B1668EF6E41AE51ull;
constexpr uint64_t kFullBeam = 0x9408EC238C9C66B2ull, kLightSwitch = 0x4F5D183C846CFE99ull; // (0 automatic, 1 off, 2 on)

int g_on = -1;
enum Told
{
  kNothing,
  kStand,
  kGo,
  kSlow,
  kBack
};
struct Axes
{
  Vector3 f{}, r{}, u{}; // forward, right, up
};
struct Now
{
  Ped driver;
  Vehicle car, mine;
  mimicrules::State state;
  mimicrules::Spin spin;
  mimicrules::Line line;
  bool lining = false; // pulling out, before it copies
  pullrules::Size size;
  std::vector<Entity> near_;
  std::vector<mimicrules::Other> cars;
  std::vector<mimicrules::Pose> people;
  Vector3 mineAt{}, carAt{}, from{};
  float mineFaces = 0.f;
  Axes was;
  double began = 0, stepAt = 0, toldAt = 0, crowdAt = 0, boxesAt = 0, solidAt = 0, saidAt = -100, heldSince = 0, lookAt = 0;
  float solidFree = 99.f, gone = 0.f, top = 0.f, asked = 0.f;
  Told told = kNothing;
  bool handbrake = false, burnout = false, beams = false, switched = false;
  int lights = -1; // yours when it began, then what theirs were set to
  int held = 0;
  bool heldSaid = false;
  // How good a copy it was, for the log.
  double offSum = 0, time = 0;
  float offMost = 0.f, turnMost = 0.f;
};
Now g;
bool g_active = false;

mimicrules::Pose poseOf(const Vehicle& v)
{
  const Vector3 p = game::pos(v);
  return {p.x, p.y, game::heading(v)};
}

Vector3 minus(const Vector3& a, const Vector3& b)
{
  return game::vec(a.x - b.x, a.y - b.y, a.z - b.z);
}

float dot(const Vector3& a, const Vector3& b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vector3 sum(const Vector3& a, float k, const Vector3& b, float l, const Vector3& c, float m)
{
  return game::vec(a.x * k + b.x * l + c.x * m, a.y * k + b.y * l + c.y * m, a.z * k + b.z * l + c.z * m);
}

Axes axesOf(const Vehicle& v)
{
  const Vector3 o = game::offset(v, 0.f, 0.f, 0.f);
  return {minus(game::offset(v, 0.f, 1.f, 0.f), o), minus(game::offset(v, 1.f, 0.f, 0.f), o), minus(game::offset(v, 0.f, 0.f, 1.f), o)};
}

// How fast it turned from one frame to the next (radians a second, about each axis of the world).
Vector3 spinOf(const Axes& a, const Axes& b, float dt)
{
  auto cross = [](const Vector3& p, const Vector3& q) {
    return game::vec(p.y * q.z - p.z * q.y, p.z * q.x - p.x * q.z, p.x * q.y - p.y * q.x);
  };
  const Vector3 f = cross(a.f, b.f), r = cross(a.r, b.r), u = cross(a.u, b.u);
  const float k = 0.5f / dt;
  return game::vec((f.x + r.x + u.x) * k, (f.y + r.y + u.y) * k, (f.z + r.z + u.z) * k);
}

float pedal(const Vehicle& v, uint32_t which)
{
  alignas(16) float out[4] = {};
  if (!game::has(kInput) || !(vh::invoke<uint64_t>(kInput, v, uint64_t(which), reinterpret_cast<Any>(out)) & 0xFF))
    return 0.f;
  return std::isfinite(out[0]) ? out[0] : 0.f;
}

bool yes(uint64_t native, const Vehicle& v)
{
  return game::has(native) && (vh::invoke<uint64_t>(native, v) & 0xFF) != 0;
}

// Your hands on the wheel, -1 (right) .. 1 (left).
float wheelOf()
{
  VhPad p{};
  if (!getPadState(&p))
    return 0.f;
  const float x = float(p.thumbLX) / 32767.f, a = std::fabs(x);
  return a < 0.15f ? 0.f : (x > 0.f ? -1.f : 1.f) * std::min(1.f, (a - 0.15f) / 0.8f);
}

// Metres to a wall, a post or a tree before its bumper (BACK: behind it), up to REACH.
float solidAhead(bool back, float reach)
{
  float least = 99.f;
  const float s = back ? -1.f : 1.f;
  for (float side : {-g.size.wide * 0.9f, 0.f, g.size.wide * 0.9f})
    for (float up : {0.35f, 0.9f})
    {
      const Vector3 a = game::offset(g.car, side, s * (g.size.half - 0.5f), up - 0.2f), b = game::offset(g.car, side, s * (g.size.half + reach), up);
      const float d = pullover::solid(a, b, g.car);
      if (d >= 0.f)
        least = std::min(least, std::max(0.f, d - 0.5f - mimicrules::kCarGap));
    }
  return least;
}

// What stands round it: looked for three times a second, where it is ten times a second. Your car counts while it pulls out.
void lookRound(double now, const mimicrules::Pose& you, const mimicrules::Pose& they, const Vector3& at)
{
  if (now - g.crowdAt > 0.3)
  {
    g.crowdAt = now;
    pullover::crowd(&g.near_, at, 40.f, g.car);
    // Your own car makes the same moves: the room between you stays as it is (unless you face each other).
    if (!g.lining && std::fabs(mimicrules::wrap(you.heading - they.heading)) < 40.f)
      g.near_.erase(std::remove(g.near_.begin(), g.near_.end(), Entity(g.mine)), g.near_.end());
  }
  if (now - g.boxesAt < 0.1)
    return;
  g.boxesAt = now;
  std::vector<pathdrive::Body> bodies;
  pullover::boxes(g.near_, nullptr, &bodies);
  g.cars.clear(), g.people.clear();
  for (const pathdrive::Body& b : bodies)
  {
    if (std::fabs(b.z - at.z) > 2.5f)
      continue;
    if (b.person)
    {
      g.people.push_back({b.x, b.y, 0.f});
      continue;
    }
    mimicrules::Other o;
    o.box.x = b.x, o.box.y = b.y, o.box.heading = pullrules::headingOf(b.fx, b.fy), o.box.half = b.half, o.box.wide = 1.0f;
    o.vx = b.fx * b.speed, o.vy = b.fy * b.speed;
    g.cars.push_back(o);
  }
}

// What else you do in there: the handbrake, spinning wheels, the headlights and the high beams.
void extras(double now)
{
  if (now - g.lookAt < 0.08)
    return;
  g.lookAt = now;
  const bool hand = pedal(g.mine, kHand) > 0.5f, burn = yes(kInBurnout, g.mine);
  if (hand != g.handbrake && game::has(kHandbrake))
    g.handbrake = hand, VEHICLE::SET_VEHICLE_HANDBRAKE(g.car, hand ? TRUE : FALSE);
  if (burn != g.burnout && game::has(kBurnout))
    g.burnout = burn, VEHICLE::SET_VEHICLE_BURNOUT(g.car, burn ? TRUE : FALSE);
  const int key = elights::headlights(g.mine);
  if (key < 0)
    return;
  const bool high = (key >> 7) & 1, lit = high || ((key >> 3) & 1);
  if (g.lights < 0)
    g.lights = lit ? 1 : 0;
  if (int(lit) != g.lights && game::has(kLightSwitch))
    g.lights = lit ? 1 : 0, g.switched = true, vh::invoke<void>(kLightSwitch, g.car, int32_t(lit ? 2 : 1), int32_t(0), int32_t(0));
  if (high != g.beams && game::has(kFullBeam))
    g.beams = high, VEHICLE::SET_VEHICLE_FULLBEAM(g.car, high ? TRUE : FALSE);
}

// Its speed, its slide and its turn for this frame. It keeps what the road does to it: up and down, and its lean.
void push(const mimicrules::Moves& go, const Axes& now, const Vector3& moved, const Vector3& spun)
{
  auto calm = [](float v, float most) { return std::fabs(v) < 1.f ? v * 0.7f : std::max(-most, std::min(most, v)); };
  if (game::has(kForward))
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(g.car, go.ahead, FALSE); // (the wheels roll with it)
  if (game::has(kVelocity))
    ENTITY::SET_ENTITY_VELOCITY(g.car, sum(now.f, go.ahead, now.r, go.side, now.u, calm(dot(moved, now.u), 12.f)));
  g.asked = go.turn * 0.01745329f;
  // One wheel over a kerb at speed and it would go over: past 17 degrees to a side it is brought back.
  float lean = calm(dot(spun, now.f), 1.5f);
  if (std::fabs(now.r.z) > 0.3f)
    lean = mimicrules::limit(lean * 0.5f + (now.r.z > 0.f ? now.r.z - 0.3f : now.r.z + 0.3f) * 6.f, 2.5f);
  if (game::has(kAngular))
    ENTITY::SET_ENTITY_ANGULAR_VELOCITY(g.car, sum(now.u, g.asked * g.spin.mul, now.f, lean, now.r, calm(dot(spun, now.r), 1.5f)));
}

// It is in line with you now, or can't get there: it copies you from here on.
void lined(bool there, const mimicrules::Pose& you, const mimicrules::Pose& they, double now)
{
  g.lining = false;
  g.crowdAt = g.boxesAt = 0;
  game::indicators(g.car, false, false);
  float ahead, right;
  mimicrules::seenFrom(you, they, &ahead, &right);
  core::log("copy my car: %s after %.1f s: %.1f m in front of you, %.0f cm beside your line, %.1f degrees off", there ? "lined up" : "can't line up",
            now - g.began, ahead, std::fabs(right) * 100.f, mimicrules::wrap(they.heading - you.heading));
  g.offSum = g.time = 0, g.offMost = g.turnMost = 0.f;
  core::notify(there ? "They're lined up with you: drive and they drive, turn and they turn."
                     : "They can't get in front of you, something is in the way. They copy you from where they stand.");
}

void letWheels()
{
  if (!game::exists(g.car))
    return;
  if (game::has(kForward) && game::speed(g.car) < 2.f)
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(g.car, 0.f, FALSE);
  if (game::has(kSteer))
    VEHICLE::SET_VEHICLE_STEER_BIAS(g.car, 0.f);
  if (g.lining)
    game::indicators(g.car, false, false);
  if (g.handbrake)
    VEHICLE::SET_VEHICLE_HANDBRAKE(g.car, FALSE);
  if (g.burnout)
    VEHICLE::SET_VEHICLE_BURNOUT(g.car, FALSE);
  if (g.beams)
    VEHICLE::SET_VEHICLE_FULLBEAM(g.car, FALSE);
  if (g.switched)
    vh::invoke<void>(kLightSwitch, g.car, int32_t(0), int32_t(0), int32_t(0));
}

// The driver does what you do: gas straight ahead, brakes, or nothing at all (backing up).
void tell(Told what, const mimicrules::Pose& they, const mimicrules::Moves& go, float z, double now)
{
  const double since = now - g.toldAt;
  if (what == g.told ? since < (what == kGo ? 0.3 : what == kStand ? 0.6 : 0.25) : since < 0.12 && what != kStand)
    return;
  if (what == kBack && g.told == kBack)
    return;
  g.toldAt = now, g.told = what;
  if (what == kStand || what == kSlow)
    game::brake(g.driver, g.car, what == kStand ? 900 : 400);
  else if (what == kBack)
    game::clearTasks(g.driver, false), game::noteDrive(g.car);
  else
  {
    // Along the arc it is on, so that the driver's own steering helps.
    const float ahead = 6.f + go.ahead * 1.2f, turn = mimicrules::limit(go.turn / std::max(1.f, go.ahead) * ahead * 0.5f, 50.f);
    float fx, fy;
    roomrules::axes(they.heading + turn, &fx, &fy);
    fleet::driveStraight(g.driver, g.car, game::vec(they.x + fx * ahead, they.y + fy * ahead, z), std::max(2.f, go.ahead * 1.1f));
  }
}
} // namespace

bool on()
{
  if (g_on < 0)
  {
    core::Ini ini;
    ini.load(core::iniPath());
    g_on = ini.geti("copy_my_car", 1) != 0 ? 1 : 0;
  }
  return g_on != 0;
}

void reload()
{
  g_on = -1;
}

bool can(const Vehicle& theirs, std::string* why)
{
  auto no = [&](const char* text) {
    if (why)
      *why = text;
    return false;
  };
  if (!on())
    return no("Copy my car is switched off in lpdfr.ini.");
  const Vehicle mine = game::myVehicle();
  if (!game::exists(mine) || !(game::driverOf(mine) == game::me()) || !lightbar::policeCar(mine))
    return no("Get behind the wheel of your police car first: they copy what it does.");
  if (!game::exists(theirs) || mine == theirs || game::distTo(theirs) > 40.f)
    return no("Pull up closer behind them first.");
  return true;
}

void start(const Ped& driver, const Vehicle& car, double now)
{
  g = Now{};
  g.driver = driver, g.car = car, g.mine = game::myVehicle();
  g.size = pullover::sizeOf(car);
  g.began = now, g.stepAt = now;
  g.mineAt = game::pos(g.mine), g.carAt = g.from = game::pos(car);
  g.mineFaces = game::heading(g.mine);
  g.was = axesOf(car);
  const float both = g.size.half + pullover::sizeOf(g.mine).half;
  g.state.room = both + 3.f, g.line.past = both + 0.8f;
  g.lining = linesUp(car);
  g_active = true;
  game::unhalt(driver, car);
  game::ignoreWorld(driver, true);
  core::log("copy my car: %s begins, %.0f m from you (you face %.0f, they %.0f); speed %d, turn %d, wheels %d", game::ref(driver).c_str(),
            game::distTo(car), game::heading(g.mine), game::heading(car), int(game::has(kVelocity)), int(game::has(kAngular)), int(game::has(kSteer)));
  if (!g.lining)
    return;
  mimicrules::wayOver(g.line, poseOf(g.mine), poseOf(car));
  if (std::fabs(g.line.right) > 0.6f)
    game::indicators(car, g.line.right > 0.f, g.line.right < 0.f);
  core::log("copy my car: they pull out first: %.1f m %s your line, %.1f m straight on, %.1f m to come over", std::fabs(g.line.right),
            g.line.right > 0.f ? "right of" : "left of", g.line.first, g.line.over);
}

bool linesUp(const Vehicle& car)
{
  const Vehicle mine = game::myVehicle();
  return game::exists(mine) && game::exists(car) && mimicrules::canLine(poseOf(mine), poseOf(car));
}

bool active()
{
  return g_active;
}

bool lining()
{
  return g_active && g.lining;
}

Ped who()
{
  return g_active ? g.driver : Ped{};
}

void stop(const char* why)
{
  if (!g_active)
    return;
  letWheels();
  g_active = false;
  if (game::exists(g.car))
    core::log("copy my car: over after %.0f s (%s): they drove %.0f m, stand %.0f m from where it began, top %.1f m/s, held up %d time(s); "
              "%.0f cm from a perfect copy on average, %.0f cm and %.0f degrees at most, began again %d time(s), turning x%.1f%s",
              core::now() - g.began, *why ? why : "you said so", g.gone, game::dist2d(game::pos(g.car), g.from), g.top, g.held,
              g.time > 0 ? 100.0 * g.offSum / g.time : 0.0, g.offMost * 100.f, g.turnMost, g.state.again, g.spin.mul, g.spin.sure ? "" : " (not sure)");
}

bool step(double now, std::string* why)
{
  if (!g_active)
    return false;
  auto over = [&](const char* log, const char* text) {
    stop(log);
    if (why)
      *why = text;
    return false;
  };
  if (!game::exists(g.car) || !(game::driverOf(g.car) == g.driver))
    return over("the driver isn't at the wheel", "");
  if (!game::exists(g.mine) || !(game::driverOf(g.mine) == game::me()))
    return over("you left the wheel", "You got out: they stay where they are.");
  if (game::dist2d(game::pos(g.mine), game::pos(g.car)) > 70.f)
    return over("too far apart", "You're too far away: they stay where they are.");
  if (game::engineHealth(g.car) < 0.15f)
    return over("their car won't drive", "Their car won't drive any further.");

  const float dt = float(now - g.stepAt);
  if (dt < 0.002f)
    return true;
  g.stepAt = now;
  const mimicrules::Pose you = poseOf(g.mine), they = poseOf(g.car);
  const Vector3 mineAt = game::pos(g.mine), at = game::pos(g.car), went = minus(mineAt, g.mineAt), theyWent = minus(at, g.carAt);
  const Axes is = axesOf(g.car), was = g.was;
  const float faced = g.mineFaces, drove = std::sqrt(dot(went, went)), speed = game::speed(g.mine);
  g.mineAt = mineAt, g.carAt = at, g.mineFaces = you.heading, g.was = is;
  if (is.u.z < 0.3f)
    return over("on its side", "Their car won't drive any further.");
  // The game stood still for a moment, or you were put somewhere else: it copies on from here.
  if (dt > 0.3f || drove > 3.f + speed * dt * 3.f)
  {
    g.state.begun = false;
    return true;
  }
  // The game's own step (its clock runs a little ahead of ours one frame and behind the next).
  const float s = speed > 1.f ? std::max(dt * 0.5f, std::min(dt * 2.f, drove / speed)) : dt;
  float fx, fy;
  roomrules::axes(you.heading, &fx, &fy);
  mimicrules::Moves yours, theirs;
  if (drove > 0.003f)
    yours.ahead = (went.x * fx + went.y * fy) / drove * speed, yours.side = (went.x * fy - went.y * fx) / drove * speed;
  yours.turn = mimicrules::limit(mimicrules::wrap(you.heading - faced) / s, 200.f);
  theirs.ahead = dot(theyWent, is.f) / s, theirs.side = dot(theyWent, is.r) / s;
  const Vector3 spun = spinOf(was, is, s), moved = game::vec(theyWent.x / s, theyWent.y / s, theyWent.z / s);
  theirs.turn = dot(spun, is.u) * 57.29578f;
  if (g.spin.learn(g.asked, dot(spun, is.u), s))
    core::log("copy my car: the turn %s (x%.1f)", g.spin.sure ? "takes" : "doesn't take: tried another way", g.spin.mul);

  const float a = std::fabs(yours.ahead), reach = mimicrules::lookOut(a);
  const bool back = yours.ahead < 0.f && !g.lining;
  float way = 99.f;
  bool man = false;
  const char* what = "";
  if (g.lining)
  {
    lookRound(now, you, they, at);
    if (!g.line.on)
      mimicrules::wayOver(g.line, you, they);
    const float rest = std::min(40.f, g.line.length() - g.line.at);
    way = mimicrules::freeAlong(they, g.size.half, g.size.wide, std::max(2.5f, g.line.speed), false, g.cars, g.people, rest,
                                [](float m) { return g.line.pose(g.line.at + m); }, &man);
    way = way < rest ? way : 99.f;
    what = man ? "somebody" : "a car";
  }
  else if (a > 0.1f)
  {
    lookRound(now, you, they, at);
    if (now - g.solidAt > 0.12)
      g.solidAt = now, g.solidFree = solidAhead(back, reach);
    else
      g.solidFree -= std::fabs(theirs.ahead) * s;
    const float open = mimicrules::freeWay(they, g.size.half, g.size.wide, yours, g.cars, g.people, reach, &man);
    way = open < reach ? open : 99.f;
    what = man ? "somebody" : "a car";
    if (g.solidFree < way)
      way = std::max(0.f, g.solidFree), what = "a wall or a post";
  }
  else
    g.solidAt = 0;
  mimicrules::Order o;
  if (g.lining)
  {
    const mimicrules::Over over_ = mimicrules::lineUp(g.line, g.state, you, yours, they, theirs, way, s, &o);
    if (over_ == mimicrules::Over::There || over_ == mimicrules::Over::Stuck)
      lined(over_ == mimicrules::Over::There, you, they, now);
  }
  if (!g.lining)
    o = mimicrules::step(g.state, you, yours, they, theirs, way, s);

  const float meters = std::sqrt(dot(theyWent, theyWent));
  g.gone += meters < 5.f ? meters : 0.f;
  g.top = std::max(g.top, game::speed(g.car));
  if (!o.held && !o.stands && !g.lining)
    g.offSum += double(o.off) * dt, g.time += dt, g.offMost = std::max(g.offMost, o.off), g.turnMost = std::max(g.turnMost, std::fabs(o.turnOff));
  if (!o.held)
    g.heldSince = 0, g.heldSaid = false;
  else if (g.heldSince == 0)
    g.heldSince = now;
  else if (!g.heldSaid && now - g.heldSince > 0.8 && a > 0.5f && !g.lining)
  {
    g.heldSaid = true;
    ++g.held;
    core::log("copy my car: held up by %s %s it (%.1f m free)", way < 90.f ? what : "something that doesn't give", back ? "behind" : "in front of", way);
    if (now - g.saidAt > 12.0)
      g.saidAt = now, core::notify("They can't go on: %s.", back ? "something behind it" : "something in front of it");
  }

  extras(now);
  if (game::has(kSteer))
  {
    // Your hands on the wheel while you stand or crawl; the arc you drive when you're faster.
    const float hands = wheelOf(), arc = mimicrules::wheels(yours), k = std::min(1.f, a / 3.f);
    VEHICLE::SET_VEHICLE_STEER_BIAS(g.car, g.lining ? mimicrules::wheels(o.go) : mimicrules::limit(hands == 0.f ? arc * std::min(1.f, a) : hands * (1.f - k) + arc * k, 1.f));
  }
  if (o.stands)
  {
    g.asked = 0.f;
    if (g.told != kStand && game::has(kForward))
      VEHICLE::SET_VEHICLE_FORWARD_SPEED(g.car, 0.f, FALSE);
    tell(kStand, they, o.go, at.z, now);
    return true;
  }
  tell(o.go.ahead < 0.f ? kBack : (g.lining ? o.slows : pedal(g.mine, kBrake) > 0.12f) ? kSlow : kGo, they, o.go, at.z, now);
  push(o.go, is, moved, spun);
  return true;
}

std::string hudLine()
{
  if (!g_active)
    return {};
  if (g.lining)
    return "They pull out in front of you: wait until they're lined up";
  return core::fmt("They copy your car. Press %s when they stand right", input::prompt(input::Action::Traffic).c_str());
}
} // namespace mimic
