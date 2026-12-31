#pragma once

// "Copy my car" (mimic.cpp): the driver you've stopped does what your patrol car does, until you say it's enough.

#include "game.h"

#include <string>

namespace mimic
{
bool on(); // lpdfr.ini copy_my_car (1)
void reload(); // it is read again when next asked for
// You're at the wheel of a police car, near enough. WHY: what's missing.
bool can(const Vehicle& theirs, std::string* why);
// They're in front of you, facing about your way: they pull out in front of you and line up before they copy.
bool linesUp(const Vehicle& theirs);
void start(const Ped& driver, const Vehicle& car, double now);
bool active();
bool lining(); // still pulling out
Ped who();
// Every frame. FALSE: it's over (WHY: for the player, "" when nothing needs saying).
bool step(double now, std::string* why);
void stop(const char* why); // ("" for the log only)
std::string hudLine();
} // namespace mimic
