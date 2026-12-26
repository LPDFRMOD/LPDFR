// The game's own animation clips, on a person or on a thing (anim.cpp). A dictionary has to be in memory first: ask for
// it with ready() until that says so, and let it go again with drop().
#pragma once

#include "core.h"
#include "game.h"

namespace anim
{
struct Clip
{
  uint32_t dict, name;
};

struct How
{
  float from = 0.f;       // how far in it starts (0..1)
  float rate = 1.f;       // its speed
  float in = 0.25f;       // seconds to blend in
  float out = 0.25f;      // and out
  uint32_t filter = 0;    // the bones it moves (0: all of them)
  uint32_t flags = 0;
};

constexpr uint32_t kLoop = 1, kHoldEnd = 2, kWhileWalking = 16 | 32; // (the upper body only, with a filter)

bool available();
bool ready(uint32_t dict);
void drop(uint32_t dict);
void play(const Entity& e, Clip c, const How& how);
bool playing(const Entity& e, Clip c);
void stop(const Entity& e, Clip c);
// Where a bone is in the world (its name in small letters). FALSE: the game didn't say.
bool bone(const Entity& e, const char* name, Vector3* at);
} // namespace anim
