#include "drivetest.h"
#include "fleet.h"
#include "police.h"

namespace drivetest
{
namespace
{
constexpr double kDriven = 14.0;   // seconds of driving that are counted for each car
constexpr double kPatience = 60.0; // the most one car gets for it, building included
constexpr float kPace = 14.f;      // m/s

struct Way
{
  fleet::Dress how;
  const char* name; // in the log
  const char* said; // on screen
};
const Way kWays[] = {{fleet::Dress::None, "as the game made it", "as the game made it"},
                     {fleet::Dress::Preset, "ready-made look (whole_car_presets = 1)", "with the ready-made look"},
                     {fleet::Dress::Parts, "part by part (whole_car_presets = 0)", "dressed part by part"}};
constexpr int kCars = int(std::size(kWays));

struct Result
{
  bool drove = false;
  int gone = 0;
  double secs = 0;
  float top = 0.f, metres = 0.f;
};

bool g_on = false, g_making = false;
int g_gen = 0, g_at = 0; // which car
double g_since = 0, g_last = 0, g_nextTask = 0;
Vehicle g_car;
Ped g_driver;
Vector3 g_spot{}, g_was{};
float g_heading = 0.f;
Result g_results[kCars];

void drop()
{
  if (game::exists(g_driver))
  {
    game::unclaim(g_driver);
    game::removePed(g_driver);
  }
  if (game::exists(g_car) && g_car == game::myVehicle())
    game::release(g_car); // you took it: it's a car of the world's now
  else if (game::exists(g_car))
    game::removeVehicle(g_car);
  g_driver = Ped{};
  g_car = Vehicle{};
}

// On the builder: making a car and a driver waits a few frames.
void make(int gen)
{
  const std::string code = duty::departmentCode(), key = duty::departmentKey();
  std::vector<fleet::Model> models = fleet::forDepartment(key, code, duty::department().find("Sheriff") != std::string::npos);
  if (models.size() > 1)
    models.resize(1); // the same model each time
  const Way& way = kWays[g_at];
  Vehicle car = fleet::spawnVehicle(models, g_spot, g_heading, key, code, way.how);
  Ped driver;
  if (game::exists(car))
  {
    game::keep(car);
    fleet::holdUntilBuilt(car);
    driver = fleet::spawnPed(duty::streetOfficers(code, false), game::vec(g_spot.x, g_spot.y, g_spot.z + 1.f), g_heading);
  }
  if (gen == g_gen)
    g_making = false;
  if (gen != g_gen || !game::exists(driver))
  {
    game::removePed(driver);
    game::removeVehicle(car);
    return;
  }
  game::keep(driver);
  game::claim(driver);
  game::ignoreWorld(driver, true);
  game::seatIn(driver, car, -1);
  g_car = car, g_driver = driver;
  fleet::countOnly(car);
}

void begin(int which, double now)
{
  g_at = which;
  g_since = now;
  g_last = g_nextTask = 0;
  g_making = true;
  core::notify("Drive test: car %d of %d, %s.", which + 1, kCars, kWays[which].said);
  const int gen = g_gen;
  fleet::inBackground([gen] {
    if (gen == g_gen)
      make(gen);
  });
}

std::string answer(const Result& r)
{
  return !r.drove ? std::string("didn't drive") : r.gone == 1 ? std::string("1 time") : core::fmt("%d times", r.gone);
}

void finish()
{
  g_on = false;
  ++g_gen;
  core::notify("Lost all their speed: as the game made it %s, ready-made look %s, part by part %s.", answer(g_results[0]).c_str(),
               answer(g_results[1]).c_str(), answer(g_results[2]).c_str());
  core::log("drive test: done: %s / %s / %s", answer(g_results[0]).c_str(), answer(g_results[1]).c_str(),
            answer(g_results[2]).c_str());
}
} // namespace

bool on()
{
  return g_on;
}

void toggle()
{
  if (g_on)
  {
    clear();
    core::log("drive test: stopped");
    return core::notify("Drive test stopped.");
  }
  if (pursuit::active() || callouts::active() || contacts::stoppedCount() > 0)
    return core::notify("Finish what you're doing first, then start the drive test.");
  if (!fleet::roadNear(game::pos(game::me()), 70.f, &g_spot, &g_heading))
    return core::notify("No road close enough for the drive test. Try again beside one.");
  clear();
  for (Result& r : g_results)
    r = Result{};
  g_on = true;
  core::log("drive test: three cars from %.0f m away, %.0f s of driving each", game::dist2d(g_spot, game::pos(game::me())), kDriven);
  begin(0, core::now());
}

void tick(double now)
{
  if (!g_on)
    return;
  Result& r = g_results[g_at];
  const bool late = now - g_since > kPatience;
  if (game::exists(g_car) && !fleet::held(g_car) && !fleet::building(g_car))
  {
    const Vector3 at = game::pos(g_car);
    if (now >= g_nextTask) // (once: a new task makes the driver brake)
    {
      g_nextTask = now + 1e6;
      g_was = at;
      if (kWays[g_at].how != fleet::Dress::None)
        fleet::lightsOnly(g_car);
      // Round what's in the way, and no waiting at the lights: only the car's own stops are wanted.
      game::driveWander(g_driver, g_car, kPace, (game::drive::kNormal & ~0x80) | 0x3C);
    }
    const float speed = game::speed(g_car);
    // Driving: on the move, or stopped for less than a second (a car that loses its speed stands for a moment).
    static double s_moved = 0;
    if (speed > 2.f)
      s_moved = now;
    if (g_last > 0 && now - s_moved < 1.0 && now - g_last < 0.25)
      r.secs += now - g_last;
    g_last = now;
    r.top = std::max(r.top, speed);
    r.metres += std::min(5.f, game::dist2d(at, g_was));
    g_was = at;
  }
  const bool lost = !g_making && (!game::exists(g_car) || !game::exists(g_driver) || game::dead(g_driver));
  if (r.secs < kDriven && !late && !lost)
    return;
  r.drove = r.secs > 4.0;
  r.gone = game::exists(g_car) ? fleet::timesGone(g_car) : 0;
  core::log("drive test: %s: lost all its speed %d time(s) in %.0f s of driving, %.0f m, top %.0f km/h%s", kWays[g_at].name, r.gone,
            r.secs, r.metres, r.top * 3.6f, lost ? " (the car or its driver is gone)" : late ? " (out of time)" : "");
  ++g_gen; // (a car still being made for this one isn't wanted any more)
  drop();
  if (g_at + 1 < kCars)
    begin(g_at + 1, now);
  else
    finish();
}

void clear()
{
  ++g_gen;
  g_on = g_making = false;
  drop();
}
} // namespace drivetest
