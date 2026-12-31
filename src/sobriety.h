// The field sobriety test (the eyes, walk and turn, one-leg stand) and the breathalyzer held up to someone's mouth, with
// the game's own clips (sobriety.cpp). You do them: nobody else.
#pragma once

#include "core.h"
#include "game.h"
#include "sobrietyrules.h"

namespace sobriety
{
enum class State
{
  None,
  Busy,
  Done,
  Failed // broken off before there was a result (why() says how)
};

// WHO, on foot, has agreed to it: they walk to where there's room (CAR: the one you stopped them in, if any), and it goes
// through all three. FALSE: it can't be played here (the log says why): do it without.
bool start(const Ped& who, const Vehicle& car);
// The breathalyzer, where they stand.
bool breath(const Ped& who);
// Just held out to them: through a car's window, with their hands cuffed, or when breath() can't be played.
bool holdOut(const Ped& who);
// A swab of the inside of their cheek, for the lab (evidence.cpp): somebody in your custody, on their feet or in a car.
bool swab(const Ped& who);

State state(const Ped& who); // (Done and Failed are remembered for a few seconds)
std::string why(const Ped& who);
// What they got wrong, as it was seen (after start() is Done), or as it would be without playing it.
sobrietyrules::Clues clues(const Ped& who);
bool refuses(const Ped& who);
bool busy(const Ped& who);   // them, or you while your hands are full with it
std::string hudLine();       // what's going on, for the status bar ("": nothing)
void cancel(const Ped& who, const std::string& why);

// Someone drunk on their feet looks it (called now and then for whoever you're dealing with; ON false: steady again).
void sway(const Ped& who, bool on);

void tick(double now);
void clear();
void reload();
} // namespace sobriety
