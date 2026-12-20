#pragma once

// The way cleared for a unit coming to you (clearway.cpp): the game's own traffic in its way, and round where it is
// going, is taken out of the world, so the unit's driver has a road to find a way along. Only cars the game put on
// the road with nobody of anyone's aboard, and only where you aren't looking (a car standing in the very place a
// unit pulls up behind your car is the one exception).

#include "game.h"

namespace clearway
{
extern bool enabled; // lpdfr.ini backup_clear_traffic (Settings > World)
void saveSettings();
// Asked every tick while a unit is driving in: it is at FROM and going to GOAL.
// behind: the car it pulls up behind (the strip of road behind that car is kept clear), or an empty handle.
// scene: GOAL is a scene (what drives round it goes too); FALSE for a chase.
void route(Vector3 from, Vector3 goal, const Vehicle& behind, bool scene);
void tick(double now);
// What was done since this was last asked, for the arriving unit's line in the log: how many cars were taken out,
// and how many in the way were left alone and why.
std::string summary();
} // namespace clearway
