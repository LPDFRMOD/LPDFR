#pragma once

// The evidence you have in career mode (evidence.cpp, evidencerules.h): a folder for everybody you deal with, what's in it,
// what the lab makes of it, and how strong the case is. The less there is, the likelier a judge throws it out (court.cpp).

#include "evidencerules.h"
#include "game.h"

#include <string>
#include <vector>

namespace evidence
{
using evidencerules::Kind;
using evidencerules::Level;
using evidencerules::State;

struct Item
{
  int id = 0;
  Kind kind = Kind::Item;
  std::string what;  // "9mm pistol", "Blood on the ground"
  std::string where; // "Little Havana", "in their pocket"
  std::string says;  // what it's worth, once that's known: "Their DNA is on it", "Says they were rammed twice"
  double at = 0;     // core::now() when you got it
  unsigned proves = 0; // chargelist's facts it speaks for
  int folder = 0;      // whose case it's in (0: nobody's yet)
  State state = State::Kept;
  double labDone = 0;
  Ped from;           // whose it really is: who fired it, whose blood it is. Not shown before the lab says so
  std::string fromName; // ... and their name, for when they're gone
  std::string backs;    // the very charge it's about, when it's about one ("Burglary"; "": see proves)
  bool guess = false;   // you put it in this folder yourself: worth less until the lab says it's theirs
};
enum class Fate
{
  Open,
  Booked,
  Dead,
  Away // got away from you
};
struct Folder
{
  int id = 0;
  Ped who;
  std::string name;  // as you know them: "Marco Delgado", "Unknown male"
  std::string title; // what it's about: the call, "Traffic stop"
  bool swabbed = false;
  bool closed = false; // with the court
  double at = 0;
  Fate fate = Fate::Open; // (the title says so too: "Burglary (got away)")
  bool heard = false;     // the judge has decided: nothing more goes in
};

// In career mode, on duty, lpdfr.ini evidence = 1.
bool on();

// ---- Folders ----
int folderOf(const Ped& p, bool make = true); // 0: none
const Folder* folder(int id);
std::vector<Folder> folders(); // the ones still open first, newest first
std::vector<Item> items(int folder); // 0: what's nobody's yet
int count(int folder);

// ---- It comes in ----
// ABOUT: who it counts against (none: nobody's yet, for the lab or you to work out). Its id, 0 when it isn't taken.
int add(Kind kind, const std::string& what, const std::string& where, unsigned proves, const Ped& about = Ped{},
        const Ped& from = Ped{}, const std::string& says = "");
void foundOn(const Ped& p, const std::vector<std::string>& things, const std::string& where); // a pat down, their car
// A witness, the caller, the other one (PART: how much their word counts for, 1 all of it).
void statement(const Ped& about, const std::string& who, const std::string& says, float part = 1.f);
// What the story of a call left at the scene: says TEXT about them now, and more once the lab has had it.
void clue(const Ped& about, Kind kind, const std::string& what, const std::string& where, const std::string& text);
void confessed(const Ped& p, const std::string& says, const std::string& charge = ""); // "": to what the call was about
void blew(const Ped& p); // over the limit on the breathalyzer
void look(const Ped& p); // what you know about them by now is gone through again, at once
// Yours to say whose it is (0: nobody's again). Not when the lab has said so, or once the judge has decided.
bool attach(int item, int folder);

// ---- Their DNA ----
bool canSwab(const Ped& p);
void takeSample(const Ped& p); // you do it now: up to them, the swab, and swab() below (contacts.cpp)
int swab(const Ped& p);  // the sample is taken: the lab has it, and compares it with so many things
bool worthSwabbing(const Ped& p, std::string* why = nullptr); // ... and there's something to compare it with

// ---- What it's worth ----
int strength(int folder); // 0 to 100, for the charges they have now
Level level(int folder);
std::string levelText(int folder); // "Fair"; "Nothing yet" without a charge
struct Weighed
{
  std::string charge;
  int strength = 0;             // 0 to 100
  std::vector<std::string> by;  // what backs it up, in a few words each
  std::vector<std::string> missing; // what would help
  bool nothing = false;             // not a thing behind it
  std::string held, lost;           // what a judge says when it stands, and when it's thrown out
};
std::vector<Weighed> weighed(int folder);
Weighed weighedAs(const Ped& p, const std::string& charge); // a charge they don't have (yet)

// ---- Booked ----
bool used();                 // career mode, and not switched off in lpdfr.ini
bool yourWork(int folder);   // there's something in it you went and got: found, asked for, or matched by the lab
int handIn(const Ped& p); // their folder goes to court with them: its id (0: none)
void decided(int folder); // the judge has
std::string labLine();    // "DNA back in 0:40" ("" nothing in the lab)

void tick(double now);
void clear();
void reload();
} // namespace evidence
