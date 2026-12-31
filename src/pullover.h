#pragma once

// Pulling over in game (pullover.cpp): asks the game what pullride.h wants to know and gives the driver its orders.

#include "game.h"
#include "pullride.h"

#include <string>
#include <vector>

namespace pullover
{
using pullride::Do;

struct Job
{
  pullride::Ride ride;
  Do told = Do::Nothing;
  double toldAt = 0, planAt = 0, crowdAt = 0, stepAt = 0;
  std::vector<Entity> near_; // cars and people about, and the room they take up
  std::vector<roomrules::Box> cars;
  std::vector<pathdrive::Body> bodies;
  int frames = 0;            // it took to find the place
  double away = 0;           // s the last step came late: the game was paused
};

// lpdfr.ini smart_pull_over (1): FALSE is the old way, the game's side of the road.
bool on();
pullrules::Size sizeOf(const Vehicle& v);

// SAFER: better than where they stand now. ASK: only look (Do::Ready once it knows), go() when they've been told.
void begin(Job& j, const Ped& driver, const Vehicle& car, bool safer, bool ask, float first, float limit, double now);
void go(Job& j, double now);
bool busy(const Job& j);
// Every frame while busy. Parked: they stand; NoPlace: there's none.
Do step(Job& j, const Ped& driver, const Vehicle& car, double now);

// How a car stands on its road, and what's wrong with it in words ("" nothing much).
pullrules::Stand stand(const Vehicle& car);
std::string describe(const pullrules::Stand& s);

// Standing cars and people within METRES of a place, but for these (and whoever sits in a car).
void crowd(std::vector<Entity>* out, Vector3 around, float metres, const Entity& notThis);
void boxes(const std::vector<Entity>& of, std::vector<roomrules::Box>* cars, std::vector<pathdrive::Body>* bodies);
// Metres from a to the first solid thing (map, object) on the way to b; -1: none.
float solid(Vector3 a, Vector3 b, const Entity& except);
} // namespace pullover
