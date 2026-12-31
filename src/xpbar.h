#pragma once

// The XP bar (xpbar.cpp): in career mode it comes up at the top of the screen when you've earned something, fills up by that
// much and goes again. career.cpp tells it where you stand; how it fills and what it says is xprules.h's.

#include "xprules.h"

namespace xpbar
{
extern bool enabled; // lpdfr.ini xp_bar
bool on();
void reload();
void saveSettings();

// ---- For career.cpp ----
void start(const xprules::Standing& s); // a shift begins: from here
void tell(const xprules::Standing& s, const xprules::Gain& g); // you stand here now, and what for: a few times a second
// It has got to this rank, or there's no bar: the promotion's card can come.
bool reached(int rank);
void clear(); // the shift is over

// ---- Each frame ----
enum class Time
{
  Unseen, // nobody can see the screen: it stands still
  Busy,   // something else has your eyes, or its place: it goes, and what's left to show waits
  Stop,   // on a traffic stop: not for that alone
  Free
};
void draw(double now, Time time);
} // namespace xpbar
