#pragma once
// ElevenLabs voices for the dispatcher and for people (optional): set elevenlabs_key in lpdfr.ini. Lines are
// turned into speech by ElevenLabs' text-to-speech API, kept on disk (lpdfr\voices) so a line said again
// costs nothing, and the Windows voices take over whenever ElevenLabs can't answer.

#include "core.h"

#include <string>
#include <vector>

namespace eleven
{
// Reads elevenlabs_key, elevenlabs_model, elevenlabs_dispatcher_voice, elevenlabs_male_voices,
// elevenlabs_female_voices and elevenlabs (0 turns it off with a key set) from lpdfr.ini.
void load(const core::Ini& ini);
// FALSE too while it rests after three failures in a row (5 minutes; 30 after a wrong key or no credits).
bool enabled();
// Another try now (the player switched the voice on again).
void retry();
// Worker threads only (they wait on the network). 22,050 Hz mono samples, -1..1; empty when it failed.
// mood: how it's said (only the models that take direction, v3 and later, do anything with it).
enum class Mood
{
  Plain,
  Radio, // the dispatcher: steady
  Nervous,
  Angry,
  Shouting,
  Drunk
};
std::vector<float> speak(const std::string& text, const std::string& voiceId, Mood mood = Mood::Plain);
// An American voice from your ElevenLabs account for a person of that age (the same one for the same seed), or for the
// dispatcher. Voices named in lpdfr.ini are used as they are.
// Worker threads only: the first call reads your account's voices.
std::string voiceFor(uint64_t seed, bool male, int age = 40);
std::string dispatcherVoice();
// Yours: elevenlabs_my_voice, else one that nobody else has.
std::string officerVoice(bool male);
// Worker threads only, once at start: past voice_cache_mb (300; 0 no limit) the saved lines not heard for longest go.
void prune();
}
