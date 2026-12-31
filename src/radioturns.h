#pragma once

// Who gets the radio next when more is said than fits: plain logic with no game calls (radio.cpp uses it).
// A line with something to do once it's said is never dropped by any of this: radio.cpp sees to that.

#include <cctype>
#include <string>

namespace radioturns
{
// Where the suspect is, in a chase: an older one still waiting is out of date as soon as there's a newer one.
enum class Where
{
  No,
  Vehicle, // "All units, suspect vehicle northbound in Rockridge, speed 80."
  Seen     // "Air one, we have eyes on the suspect, 90 yards from you, north."
};
inline Where position(const std::string& text)
{
  const auto has = [&](const char* w) { return text.find(w) != std::string::npos; };
  if (has("suspect vehicle ") && (has("bound in ") || has(" slowed in ")))
    return Where::Vehicle;
  return has(" eyes on the suspect, ") || has("we have the suspect in ") ? Where::Seen : Where::No;
}
// By the same speaker, or dispatch and Air One reading out the same car.
inline bool replaces(const std::string& newer, const std::string& newerBy, const std::string& older, const std::string& olderBy)
{
  const Where w = position(newer);
  return w != Where::No && w == position(older) && newerBy == olderBy;
}

inline bool callsignFirst(const std::string& s)
{
  return !s.empty() && std::isdigit(static_cast<unsigned char>(s[0]));
}
// The other units' own business: a unit with a callsign of its own ("3 Mary 14"), or dispatch talking to one that isn't you.
// Not when that unit talks to you: "That's them right by you!" is all that tells you who you're after.
inline bool others(const std::string& unit, const std::string& text, const std::string& you)
{
  if (unit.empty())
    return callsignFirst(text) && text.rfind(you + ",", 0) != 0;
  return callsignFirst(unit) && text.find(" you") == std::string::npos && text.rfind("You", 0) != 0;
}
// ...which in a chase waits this long (s) and is then left out: your own chase needs the channel.
constexpr double kOthersInChase = 6.0;
} // namespace radioturns
