#pragma once

// What a body camera has of your shift (footage.cpp): a plugin wears it and says when it records, LPDFR knows what happened in
// front of it. In career mode, with discipline on, that's evidence: it goes with every complaint about force, Internal Affairs
// plays it back before anything else, and you can look at it yourself. Without such a plugin nothing in here does anything.

#include "footagerules.h"
#include "game.h"

#include <string>
#include <vector>

namespace footage
{
struct Camera
{
  bool there = false, recording = false;
  double buffered = 0; // seconds it keeps from before it starts
  bool officers = false, officersRecording = false; // the officers with you wear one too
};
void camera(const Camera& c); // what the plugin says (api.cpp)
bool recording();             // yours, right now
bool officersRecording();     // and theirs

// Something happens in front of it. (Several times in a row is once.)
void saw(footagerules::Seen what, const Ped& who = Ped{});
// Force you'll have to answer for, on them, just now: the complaint's id. FORCE: they were hurt, or worse.
void mark(long long id, const Ped& victim, bool force);
// What there is of it on tape goes with the complaint. More may turn up later: it can be asked again.
void attach(iarules::Allegation* a);

// The pictures. A complaint keeps them as "-3=still-1.png,0=still-2.png": seconds from the moment itself, and the file.
struct Picture
{
  int at = 0;
  std::string file; // in full
};
std::vector<Picture> pictures(const std::string& stills);
void keep(const std::vector<std::string>& stills); // these belong to a complaint: every other one is deleted

void tick(double now); // every frame
void clear();
} // namespace footage
