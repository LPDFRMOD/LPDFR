#pragma once

// The way cleared for a unit coming to you (clearway.cpp): the game's own traffic in its way, and round where it is
// going, is taken out of the world, so the unit's driver has a road to find a way along. Only cars the game put on
// the road with nobody of anyone's aboard, and only where you aren't looking (a car standing in the very place a
// unit pulls up behind your car is the one exception).
// The tow truck's way is cleared too, and the place it is to stand in: there a parked car that is nobody's goes as
// well.

#include "game.h"

namespace clearway
{
extern bool enabled; // lpdfr.ini backup_clear_traffic (Settings > Lights, traffic and stations)
void saveSettings();
// Who asks: what is done is counted apart for each, so each one's line in the log says what was done for it.
enum Who
{
  kUnits, // backup, the ambulance
  kTow,   // the tow truck
  kWhoCount
};
// Asked every tick while a unit is driving in: it is at FROM and going to GOAL.
// behind: the car it pulls up behind (the strip of road behind that car is kept clear), or an empty handle.
// scene: GOAL is a scene (what drives round it goes too); FALSE for a chase.
void route(Vector3 from, Vector3 goal, const Vehicle& behind, bool scene);
// The same for another kind of unit (the tow truck), counted as WHO's.
// held: also while you hold traffic stopped (the queue you hold is what such a unit sits behind); never in your view.
void routeFor(Who who, Vector3 from, Vector3 goal, bool scene, bool held);
// The place a unit is about to stand in (the tow truck's, past the car it loads), asked every tick like a route: a
// box at AT lying along HEADING (degrees), HALFLENGTH by HALFWIDTH. What stands in it goes, and here a parked car
// with nobody in it too (the one place a car without a driver is taken; never yours, LPDFR's, a mission's or another
// mod's, a police car or a wreck). In your view only traffic standing still, once the unit is NEAR; a parked car in
// your view only with PARKEDINVIEW.
void spot(Who who, Vector3 at, float heading, float halfLength, float halfWidth, bool unitNear, bool parkedInView,
          bool held);
void tick(double now);
// What was done since this was last asked, for the arriving unit's line in the log: how many cars were taken out,
// and how many in the way were left alone and why.
std::string summary(Who who = kUnits);
} // namespace clearway
