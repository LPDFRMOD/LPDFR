#pragma once

// Police radio: a dispatcher's voice (Windows text-to-speech, filtered to sound like a handheld radio,
// with the key-up chirp and squelch tail), menu sounds, ambient chatter, district names and your callsign.
// GTA VI has no script sound natives, so everything plays through Windows audio, mixed with the game.
//
// Speech is rendered and played on short-lived background threads; nothing here blocks the game. ElevenLabs
// speech is fetched ahead, as soon as a line is queued, so a slow request never holds up the other voices.

#include "game.h"

namespace radio
{
void load(const core::Ini& ini);
void save(core::Ini& ini);

// The dispatcher says this (queued; one line at a time).
// force: said even if the same line went out in the last 30 s (an answer to something you just did).
void say(const std::string& spoken, bool force = false);
// You key your radio and say this ("1 Adam 12, " goes in front unless bare), then what comes of it: then() runs on the
// script fiber when you've finished (at once when you said it into your microphone yourself, or your voice is off; 9 s
// at the latest). Dispatch's lines said after this are heard after it.
void call(const std::string& words, std::function<void()> then = nullptr, bool urgent = false, bool bare = false);
// You're saying something on the radio right now (your own voice; push to talk is voice::onRadio).
bool youTalking();
// You say this to someone in front of you, then the same. loudspeaker: over your car's.
void youSay(const std::string& words, std::function<void()> then = nullptr, bool loudspeaker = false);
// You're still asking something (one question at a time).
bool asking();
// While one of these lives, what you'd say has been said already: by you, into the microphone.
struct SaidIt
{
  SaidIt();
  ~SaidIt();
};
// While one of these lives (and `when` is TRUE), dispatch has answered you already: what else say() is asked for isn't said.
struct Answered
{
  explicit Answered(bool when);
  ~Answered();
  bool when;
};
// Another unit on the radio ("Medic unit", "Air one"): their own voice, from where they are.
void unit(const std::string& who, const std::string& spoken);
// "ABC 123" as it's read out: "Adam Boy Charles 1 2 3".
std::string phonetic(const std::string& plate);
// A person near you says this out loud (their own voice: male or female from the model, a pitch of their own;
// quieter with distance, silent past 35 m).
void pedSay(const Ped& p, const std::string& line, bool fallback = false);

enum class Line
{
  PulledOver,  // driver as you walk up
  Stopped,     // pedestrian stopped
  HandsUp,
  Arrested,
  Cited,
  Warned,
  Released,
  Fleeing,
  Fighting,
  Surrender,
  PatDown,
  OrderedOut,
  EngineOff,
  Breathalyzer,
  Booked,
  TransportOfficer, // the transport officer to the suspect
  TransportArrive,  // the transport officer to you on arrival
  BackupOfficer     // a backup officer arriving
};
// A random line for this moment, in this person's mood (0 calm, 1 nervous, 2 hostile).
std::string line(Line l, int attitude);
// Says a line for this moment in the person's own mood.
void react(const Ped& p, Line l);

// The key-up chirp alone (you keying your radio).
void chirp();

enum class Sfx
{
  Move,
  Select,
  Back,
  Open,
  Close,
  Alert, // dispatch tone before a call
  Plate  // the plate reader has a hit
};
void sfx(Sfx s);
// A short recorded sound (22050 a second, one channel), as loud as the radio is set. Nothing with the sounds off.
void clip(const std::vector<int16_t>& pcm);

void tick(double now);
// From DLL_PROCESS_DETACH: stops every sound thread (they must not outlive the plugin).
void shutdown(bool processExit);
// Just before a plugin reload, on the script thread: stops every sound and lets their threads finish.
void drain();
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
extern bool myVoice; // you say your side out loud (officer_voice)
// How people talk: 0 the game's own voice lines, 1 Windows voices, 2 silent.
extern int pedVoices;
extern int volume; // 0..100
}
