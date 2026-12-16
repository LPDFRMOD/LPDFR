#pragma once

// Police radio: a dispatcher's voice (Windows text-to-speech, filtered to sound like a handheld radio,
// with the key-up chirp and squelch tail), menu sounds, ambient chatter, district names and your callsign.
// GTA VI has no script sound natives, so everything plays through Windows audio, mixed with the game.
//
// Speech is rendered and played on short-lived background threads; nothing here blocks the game.

#include "game.h"

namespace radio
{
void load(const core::Ini& ini);
void save(core::Ini& ini);

// The dispatcher says this (queued; one line at a time).
void say(const std::string& spoken);
// The key-up chirp alone (you keying your radio).
void chirp();

enum class Sfx
{
  Move,
  Select,
  Back,
  Open,
  Close,
  Alert // dispatch tone before a call
};
void sfx(Sfx s);

void tick(double now);
// From DLL_PROCESS_DETACH: stops every sound thread (they must not outlive the plugin).
void shutdown(bool processExit);
// Gives the voice another try after it failed (switching it on in Settings).
void resetVoice();
// Background dispatch traffic every few minutes while you are on duty and not busy.
void chatterTick(double now, bool onDuty, bool busy);

// Where something is: "Ocean Beach", "Little Cuba", "Kelly County" (nearest district) or "Leonida".
std::string district(Vector3 at);
// "north", "south-west"... from a heading (game headings: 0 north, 90 west).
const char* headingWord(float heading);
const char* directionWord(Vector3 from, Vector3 to);

// Your unit's callsign, kept across shifts: "2-Adam-14" on screen, "2 Adam 14" spoken.
std::string callsign();
std::string callsignSpoken();

// "a male in his 30s" for a ped (from the model's sex and their record's age).
std::string describe(const Ped& p, int age);

// Runs fn on the script fiber after this many seconds (for dispatch replies that take a moment).
void later(double seconds, std::function<void()> fn);
void clearLater();

extern bool voice, sounds, chatter;
extern int volume; // 0..100
}
