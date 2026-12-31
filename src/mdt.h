#pragma once

// The MDT on your patrol car's laptop (mdt.cpp); its own pages, names and plates, are in mdtpages.cpp.

#include <functional>
#include <string>
#include <vector>

#include "ui.h"

namespace mdt
{
struct Tab
{
  std::string name;
  std::function<void()> open;  // pushes the tab's page (the menu's pages were just dropped)
  std::function<int()> count;  // the number beside its name (none: 0 or no function)
};
void setTabs(std::vector<Tab> tabs);

// The bar along the top.
struct Header
{
  std::string unit, department, callsign, shift, state;
  uint32_t color = 0x2FBF71FF; // the state's
};
void setHeader(const Header& h);

void open();
void openAt(const std::string& tab); // on this tab
void close();
bool up();     // open, or its camera is on its way there or back (not while it's out of the way of your gun)
bool usable();
std::string whyNot(); // what's in the way of it, as a sentence ("": nothing) // parked at the wheel of a police car, and closed
int key();     // its key (0: none)
std::string padName(); // its buttons on a pad, "LT + B" ("" none)

void tick(double now); // before ui::tick, which draws it
void after();          // after ui::tick
void redraw();         // the last picture again, while the main script waits
void clear();
void reload();

// ---- Its own pages ----
void openPeople();
void openPlates();
} // namespace mdt
