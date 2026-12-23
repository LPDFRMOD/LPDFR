#pragma once

// Units driving in to your parked car along the road you drove there yourself (approach.cpp; the driving is worked out
// in pathdrive.h).

#include "game.h"
#include "pathdrive.h"

#include <string>
#include <vector>

namespace approach
{
// One unit's drive.
struct Ride
{
  bool on = false;         // it is on your road and driven along it
  pathdrive::State state;
  pathdrive::Order order;
  std::vector<Vehicle> cars; // what is near it (looked at twice a second)
  std::vector<Ped> people;
  double lookAt = 0, planAt = 0, toldAt = 0;
  double slowSince = 0, offUntil = 0, behindSince = 0;
  // For the log: when and how far out it began, how often it stopped on the way and for what.
  double since = 0;
  float from = 0.f;
  int stops = 0;
  const char* notWhy = ""; // why it isn't on your road, as last said
  double notSaid = -100;
  bool moving = false;
  std::string why;
};

// Keeps the road your car drives.
void tick(double now);
void clear();
// The place GAP m behind your parked car on that road; BEFORE (may be null): the point 20 m short of it.
bool place(const Vehicle& anchor, float gap, Vector3* at, float* heading, Vector3* before);
// A point BACK m back along that road, facing the way you drove it.
bool behind(const Vehicle& anchor, float back, Vector3* at, float* heading);
// That road, oldest point first (empty: none), and the car that drove it.
const std::vector<pathdrive::Point>& road(Vehicle* car);
// Drives the unit there, called every tick. PASS: overtakes traffic (Code 3). FALSE: it isn't on that road (or can't
// drive it): it has to be driven another way.
bool drive(Ride& r, const char* who, const Ped& driver, const Vehicle& car, const Vehicle& anchor, float gap, float top,
           bool pass, double now);
// It stands behind another of LPDFR's cars, short of its place: it won't get any nearer.
bool queued(const Ride& r, double now);
// "149 m of your road in 14 s without a stop".
std::string summary(const Ride& r, double now);
} // namespace approach
