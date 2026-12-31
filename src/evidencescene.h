#pragma once

// Evidence lying about (evidencescene.cpp, scenerules.h): what a scene leaves behind, uncovered with your flashlight and
// picked up. Career mode, on duty, lpdfr.ini evidence = 1 (evidence::on()); otherwise there's nothing of it.

#include "evidencerules.h"
#include "game.h"

#include <string>
#include <vector>

namespace evidencescene
{
// ---- What happens in the world ----
// Somebody dropped what was in their hand: LIES is the thing on the ground, if the game said.
void dropped(const Ped& who, uint32_t weapon, evidencerules::Kind kind, const Entity& lies);

// ---- The flashlight ----
bool lightOn();     // one of yours is shining: the handheld one, or the one on your gun
bool canLight();    // you have one and could take it out now (or put it away: it's in your hand)
void takeLight();   // out, or away again
bool lightInHand(); // the handheld one
void light(bool out); // said over the radio: out (and on) or away, whatever it is now; you're told when it can't be

// ---- A scene ----
int left();         // things still lying near you that you haven't found or picked up
std::string hint(); // for the status bar: "Evidence near you: use your flashlight" ("" nothing)
bool canBag();      // you're standing at something you've found
void bag();         // the thing in front of you, as with the button (you're told when there's none)

// ---- "Look over the scene" (cases.cpp) ----
int closeBy();     // things you'd find without a light, by looking round where you stand
void lookAround(); // with no call's scene there: down on a knee, and what lies close by is found
int lookedOver();  // you've looked round: how many turned up (-1: the call's own isn't lying anywhere, so it's yours now)
bool offersLook(); // "Look over the scene" may have the Context button: you have no light, or it hasn't helped

void tick(double now); // every frame
void clear();
void reload();
} // namespace evidencescene

// What a call's story left where it happened (cases.cpp has it, evidencescene.cpp puts it there).
namespace cases
{
struct Lying
{
  int clue = -1;
  std::string text;
  Ped who; // whose doing it is, as the story has it (none: nobody's)
};
struct Place
{
  int serial = 0; // which case: another one has another number
  Vector3 at{};
  Ped suspect;
  std::string charge;       // what the call is about, as a charge ("" no crime)
  std::vector<Lying> clues; // not found yet
};
bool place(Place* out);                  // FALSE: no case open, or its people are on the move
void foundAtScene(int serial, int clue); // you've got it: it's in your notes, as always
} // namespace cases
