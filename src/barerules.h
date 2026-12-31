#pragma once

// The Bare look's rules (bare.cpp), without the game: how wide its letters are, what the status says, and which of the
// pieces down the left stay when there isn't room for all of them.

#include <cctype>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "langrules.h"

namespace barerules
{
// ---- How wide a text is in Bahnschrift SemiBold SemiCondensed ----
// ViceHook measures its first font only. Thousandths of the letters' height, U+0020 to U+007E, U+00A0 to U+017F (Latin with
// accents) and U+0400 to U+045F (Cyrillic). -1: the text has a letter that's in none of these.
inline int letter(uint32_t c)
{
  static const uint16_t kAscii[] = {
    235, 234, 328, 546, 504, 638, 576, 158, 283, 283, 351, 428, 198, 418, 198, 324, 484, 301, 458, 463, 500, 476, 450,
    442, 487, 450, 198, 198, 346, 368, 348, 390, 793, 545, 532, 518, 544, 488, 464, 544, 552, 232, 430, 534, 470, 667,
    573, 548, 530, 557, 552, 524, 413, 533, 490, 705, 480, 428, 454, 250, 324, 250, 432, 380, 243, 470, 473, 438, 470,
    464, 285, 470, 488, 224, 238, 466, 260, 742, 488, 462, 473, 470, 370, 422, 294, 482, 444, 671, 455, 429, 424, 306,
    233, 306, 417,
  };
  static const uint16_t kLatin[] = {
    235, 234, 428, 506, 527, 428, 233, 520, 324, 640, 312, 466, 437, 418, 640, 346, 318, 428, 286, 292, 243, 509, 602,
    190, 238, 226, 315, 466, 638, 630, 657, 385, 545, 545, 545, 545, 545, 545, 772, 518, 488, 488, 488, 488, 232, 232,
    232, 232, 561, 573, 548, 548, 548, 548, 548, 428, 548, 533, 533, 533, 533, 428, 522, 486, 470, 470, 470, 470, 470,
    470, 720, 438, 464, 464, 464, 464, 224, 224, 224, 224, 456, 488, 462, 462, 462, 462, 462, 392, 462, 482, 482, 482,
    482, 429, 473, 429, 545, 470, 545, 470, 545, 470, 518, 438, 600, 600, 518, 438, 518, 438, 544, 576, 561, 470, 488,
    464, 600, 600, 488, 464, 488, 464, 488, 464, 600, 600, 544, 470, 544, 470, 544, 470, 600, 600, 600, 494, 232, 224,
    232, 224, 600, 600, 232, 224, 232, 224, 600, 600, 600, 600, 534, 466, 600, 470, 260, 470, 260, 470, 338, 600, 600,
    502, 260, 573, 488, 573, 488, 573, 488, 600, 573, 488, 548, 462, 600, 600, 548, 462, 796, 711, 552, 370, 552, 370,
    552, 370, 524, 422, 600, 600, 524, 422, 524, 422, 413, 294, 413, 344, 600, 600, 533, 482, 533, 482, 533, 482, 533,
    482, 533, 482, 533, 482, 600, 600, 600, 600, 428, 454, 424, 454, 424, 454, 424, 600,
  };
  static const uint16_t kCyrillic[] = {
    488, 488, 594, 400, 518, 524, 232, 232, 430, 846, 834, 648, 538, 573, 502, 552, 545, 532, 532, 400, 608, 488, 814,
    507, 573, 573, 538, 584, 667, 552, 548, 552, 530, 518, 413, 502, 680, 480, 594, 510, 724, 766, 580, 700, 530, 518,
    770, 525, 470, 474, 462, 367, 541, 464, 634, 402, 486, 486, 450, 478, 536, 488, 462, 488, 473, 438, 412, 429, 647,
    455, 522, 481, 628, 670, 521, 614, 458, 438, 664, 466, 464, 464, 496, 367, 438, 422, 224, 224, 238, 688, 700, 496,
    450, 486, 429, 480,
  };
  if (c >= 0x20 && c <= 0x7E)
    return kAscii[c - 0x20];
  if (c >= 0xA0 && c < 0x180)
    return kLatin[c - 0xA0];
  if (c >= 0x400 && c < 0x460)
    return kCyrillic[c - 0x400];
  static const std::pair<uint32_t, int> kMarks[] = {{0x2013, 490}, {0x2014, 754}, {0x2018, 158}, {0x2019, 158}, {0x201C, 300}, {0x201D, 300}, {0x201E, 300}, {0x2022, 243}, {0x2026, 520}, {0x2039, 276}, {0x203A, 276}, {0x20AC, 533}};
  for (const auto& m : kMarks)
    if (m.first == c)
      return m.second;
  return -1;
}
inline float em(const std::string& s)
{
  int all = 0;
  for (size_t i = 0; i < s.size();)
  {
    const int w = letter(langrules::codepoint(s, i, &i));
    if (w < 0)
      return -1.f;
    all += w;
  }
  return float(all) / 1000.f;
}

// ---- Its wording ----
// The standard look sets its tags in capitals; here they read as words: "SPEEDING" is "Speeding". Short names stay.
inline std::string quiet(const std::string& s)
{
  for (char c : s)
    if (c >= 'a' && c <= 'z')
      return s;
  std::string out;
  bool first = true;
  for (size_t i = 0; i < s.size();)
  {
    size_t n = i;
    while (n < s.size() && s[n] != ' ' && s[n] != '-')
      ++n;
    std::string word = s.substr(i, n - i);
    bool keep = false;
    static constexpr const char* kKeep[] = {"BOLO", "DUI", "EMS", "ID", "SWAT", "K9", "ALPR", "VIN", "MDT"};
    for (const char* k : kKeep)
      keep = keep || word == k;
    if (!keep)
      for (size_t k = 0; k < word.size(); ++k)
        if (word[k] >= 'A' && word[k] <= 'Z' && (k > 0 || !first))
          word[k] = char(word[k] - 'A' + 'a');
    first = first && word.empty();
    out += word;
    if (n < s.size())
      out += s[n];
    i = n + 1;
  }
  return out;
}

// "Little Havana  \xC2\xB7  0.6 mi" with a comma. LOW: what comes after one goes on in small letters ("Talk, pulled over"),
// but not a plate or an abbreviation.
inline std::string low(std::string s)
{
  if (s.size() > 1 && s[0] >= 'A' && s[0] <= 'Z' && s[1] >= 'a' && s[1] <= 'z')
    s[0] = char(s[0] - 'A' + 'a');
  return s;
}
inline std::string plain(const std::string& s, bool lower = false)
{
  std::string out;
  size_t at = 0;
  for (;;)
  {
    const size_t dot = s.find("\xC2\xB7", at);
    std::string part = s.substr(at, dot == std::string::npos ? std::string::npos : dot - at);
    while (!part.empty() && part.front() == ' ')
      part.erase(0, 1);
    while (!part.empty() && part.back() == ' ')
      part.pop_back();
    if (!part.empty())
      out += out.empty() ? part : ", " + (lower ? low(part) : part);
    if (dot == std::string::npos)
      return out;
    at = dot + 2;
  }
}

// The status bar's title says the state again in half of them ("Traffic stop: Ana Ruiz" beside 10-11): here the state is
// the headline and only the rest goes under it. HEAD: the state's own words; SPLIT: its title may bring better ones.
struct Headline
{
  std::string head, rest;
};
inline Headline headline(const std::string& head, const std::string& title, bool split)
{
  constexpr const char* kPatrolling = "Patrolling ";
  if (title.rfind(kPatrolling, 0) == 0)
    return {head, title.substr(std::char_traits<char>::length(kPatrolling))};
  if (!split || title.empty())
    return {head, title};
  const size_t colon = title.find(": ");
  if (colon == std::string::npos)
    return title.size() <= 24 ? Headline{title, ""} : Headline{head, title};
  if (colon > 24)
    return {head, title};
  std::string rest = title.substr(colon + 2);
  if (!rest.empty() && rest[0] >= 'a' && rest[0] <= 'z')
    rest[0] = char(rest[0] - 'a' + 'A');
  return {title.substr(0, colon), rest};
}

// ---- Room ----
// Which of the pieces show, one under the other in this order: when they're higher together than ROOM, the one worth the
// least goes first, and of two worth the same the lower one.
inline std::vector<bool> fits(const std::vector<float>& heights, const std::vector<int>& worth, float room)
{
  std::vector<bool> show(heights.size(), true);
  float all = 0.f;
  for (float h : heights)
    all += h;
  while (all > room + 0.0001f)
  {
    int least = -1;
    for (int i = 0; i < int(show.size()); ++i)
      if (show[size_t(i)] && (least < 0 || worth[size_t(i)] <= worth[size_t(least)]))
        least = i;
    if (least < 0)
      break;
    show[size_t(least)] = false;
    all -= heights[size_t(least)];
  }
  return show;
}
} // namespace barerules
