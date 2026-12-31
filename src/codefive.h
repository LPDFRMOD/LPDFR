// Code 5 stops (codefive.cpp, codefiverules.h): a car you've stopped that came back stolen, whose owner or driver is wanted,
// or that ran from you. Your backup takes cover with their guns on it and orders everyone out, one at a time.
#pragma once

#include "core.h"
#include "game.h"

#include <string>

namespace codefive
{
bool on();                   // a stop is one now
bool on(const Vehicle& car); // that car's
bool working();              // officers have their guns on it: they give the orders
bool coming();               // units on their way go lights and siren, and get out fast
bool gunsOn(const Ped& p);   // an officer's gun is on them (or on the car they sit in)
std::string hudLine();       // how it's going, for the status bar

// You say so. DRIVER: at the wheel of a car you've stopped.
bool can(const Ped& driver);
void declare(const Ped& driver);
void callOff(const Ped& driver);

// Every tick for each officer on foot who could help (backup.cpp; your partner, who only covers: ORDERS FALSE). OWN: their
// car. TRUE: they're part of it, and have been told what to do.
bool officer(const Ped& p, const Vehicle& own, bool orders, double now);
bool has(const Ped& p);       // one of them
void handsFree(const Ped& p); // somebody else needs that officer: gun away

void tick(double now);
void clear();
void reload();
} // namespace codefive
