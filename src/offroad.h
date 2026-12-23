#pragma once

// Units coming to you off the road, and leaving again: the way in is looked for on the ground itself (wayin.h) and
// they are steered along it. Used by backup, EMS, the K9, the transport car, the tow truck and the coroner.

#include "game.h"
#include "wayin.h"

#include <vector>

namespace offroad
{
struct Where
{
  Vector3 at{};          // you, a patient, the car to be towed
  float ring = 9.f;      // about this far from it
  bool tow = false;      // PAST metres from the car at AT, tail to it
  float past = 12.f;
  bool behind = false;   // in line behind your car: at PLACE, facing PLACEH; else near AT
  Vector3 place{};
  float placeH = 0.f;
  bool truck = false;    // turns wide
  bool must = false;     // it has to get there: with no way in at all it's put near the place, out of your view
};
enum class Does
{
  Not,     // drive it as ever (on or by a road; or there is no way in: `noWay`)
  Road,    // by the road, to where the way in leaves it (BY)
  Driving, // it is steered (or stands a moment, looking for its way): nothing else to ask of the driver
  There
};
struct Ride
{
  wayin::Ride way;
  std::vector<Vehicle> cars;
  std::vector<Ped> people;
  double lookAt = 0, toldAt = 0, planAt = 0, offAt = 0;
  bool off = false, noWay = false, said = false;
  // No way through from where it stands: put further along the way in where you can't see it (twice at the most), and
  // when that can't be done for a while it's given up for this place (`noWay` from then on).
  double failedAt = 0, nextPut = 0;
  int put = 0;
  bool over = false;
  Vector3 overFor{};
  Does last = Does::Not;
  Vector3 by{}, offFor{};
  wayin::Do told = wayin::Do::Nothing;
};

// TRUE when the nearest road is more than FAR metres from there.
bool away(Vector3 at, float far_);
// Called every tick while the unit is on its way. TOP: how fast off the road (m/s).
Does drive(Ride& r, const char* who, const Ped& driver, const Vehicle& car, const Where& where, float top, double now, Vector3* by);
// Sends a unit off: back to the road first when it stands off it, then on with the traffic (game::driveWander with
// SPEED and STYLE). TRUE while it is being steered out (asked again it just goes on).
bool seeOff(const char* who, const Ped& driver, const Vehicle& car, float speed, int style);
bool leaving(const Vehicle& car);
// Calls off a send-off: the unit is wanted again.
void cancel(const Vehicle& car);
// First thing every frame.
void tick(double now);
void clear();
} // namespace offroad
