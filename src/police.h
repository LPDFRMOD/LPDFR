#pragma once

#include "game.h"
#include "ui.h"

namespace persona
{
struct Record
{
  std::string first, last;
  int age = 0, day = 1, month = 1, year = 1990;
  std::string license;
  std::string warrant;
  std::vector<std::string> pockets;
  bool contraband = false;
  bool armed = false;
};
Record of(const Ped& p);
std::string name(const Ped& p);
}

namespace duty
{
void load();
void save();
bool on();
void set(bool on);
void tick(double now);
void shutdown();
void clockIn();
void blipTest();
void clockOut();
bool atStation();
// Close enough to the nearest station to book suspects (booking_range in vcpdfr.ini, default 80 m).
bool canBook();
std::string stationName();
std::string stationDistance();
std::string shiftTime();

struct Stats
{
  int arrests = 0, citations = 0, callouts = 0, shifts = 0, stops = 0;
};
Stats& career();
Stats& shift();
void countArrest();
void countCitation();
void countCallout();
void countStop();

extern bool autoCallouts;
extern int calloutMinutes;
}

namespace contacts
{
enum class Role
{
  Stopped,
  Custody,
  Suspect
};
bool known(const Ped& p);
bool inCustody(const Ped& p);
bool isSuspect(const Ped& p);
void addSuspect(const Ped& p);
void dropSuspect(const Ped& p);
void stop(const Ped& p);
void release(const Ped& p, bool cited);
void arrest(const Ped& p);
int custodyCount();
std::vector<Ped> custody();
void bookAll();
Ped interactionTarget();
void openFor(const Ped& p);
void tick(double now);
void clearAll();
}

namespace callouts
{
void tick(double now);
bool pending();
bool active();
void request();
void accept();
void decline();
void finish(const char* how);
void released(const Ped& p);
void clear();
std::vector<Ped> hostiles();
void addRows(ui::Items& items);
std::string hudLine(uint32_t* color);
}

namespace uniform
{
void bind(volatile uint64_t* slots);
bool wearing();
bool put(int index);
void takeOff();
void tick(double now);
ui::Page picker(std::function<void()> done);
}

namespace motorpool
{
void load();
void tick(double now);
void shutdown();
void useCurrentVehicle();
void forgetModels();
int modelCount();
}

namespace armory
{
// Gives the duty loadout through the game's inventory; returns how many weapons were given.
int equip(const Ped& p);
}

namespace backup
{
void request();
void dismiss();
int count();
void tick(double now);
void clear();
}
