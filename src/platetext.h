#pragma once

// A license plate's text as it is read out, typed and shown, from the eight places on the game's own plate. Plain logic
// with no game calls (plates.cpp does the game side).

#include <string>

namespace platetext
{
// "AH3  76Y" (the two blanks in the middle are under the plate's picture) becomes "AH3 76Y". Anything but letters, digits
// and dashes counts as a blank. Empty: there is nothing on it.
inline std::string tidy(const char* raw, int cap = 8)
{
  std::string out;
  bool gap = false;
  for (int i = 0; i < cap && raw[i]; ++i)
  {
    char c = raw[i];
    if (c >= 'a' && c <= 'z')
      c = char(c - 'a' + 'A');
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-'))
    {
      gap = !out.empty();
      continue;
    }
    if (gap)
      out += ' ';
    gap = false;
    out += c;
  }
  return out.find_first_not_of("- ") == std::string::npos ? std::string() : out;
}

// Eight zeros: what the game has on a car it has only just made. Its real plate comes a moment later.
inline bool unmade(const std::string& text)
{
  return text == "00000000";
}
} // namespace platetext
