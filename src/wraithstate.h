#pragma once

// What the Wraith ARS 2X panels show at a moment (radar.cpp and platereader.cpp fill it in, wraithart.h draws it). Plain
// data with no game calls.

#include <algorithm>
#include <cstring>
#include <string>

namespace wraithart
{
// ---- The radar ----
struct Antenna
{
  char strong[4] = "   ", fast[4] = "   "; // three places, a blank for none
  bool same = false, opposite = false, xmit = false, fastLit = false, lockLit = false;
  int way = 0, fastWay = 0; // 1 closing in, 2 going away, 3 both lit (the lamp test)
};
struct Radar
{
  Antenna antenna[2]; // front, rear
  char patrol[4] = "   ";
};
inline bool operator==(const Antenna& a, const Antenna& b)
{
  return !std::memcmp(a.strong, b.strong, 4) && !std::memcmp(a.fast, b.fast, 4) && a.same == b.same && a.opposite == b.opposite && a.xmit == b.xmit &&
         a.fastLit == b.fastLit && a.lockLit == b.lockLit && a.way == b.way && a.fastWay == b.fastWay;
}
inline bool operator==(const Radar& a, const Radar& b)
{
  return a.antenna[0] == b.antenna[0] && a.antenna[1] == b.antenna[1] && !std::memcmp(a.patrol, b.patrol, 4);
}

// A speed in its three places, to the right. Standing still, your own car shows "[]".
inline void places(char out[4], float speed, bool patrol = false)
{
  std::memcpy(out, "   ", 4);
  if (patrol && speed < 0.5f)
    std::memcpy(out, " []", 4);
  if (speed < 0.5f)
    return;
  int v = std::min(999, int(speed + 0.5f));
  for (int i = 2; i >= 0 && v > 0; --i, v /= 10)
    out[i] = char('0' + v % 10);
}

// The lamp test it does as it comes on.
inline Radar allLit()
{
  Radar r;
  for (Antenna& a : r.antenna)
  {
    std::memcpy(a.strong, "888", 4);
    std::memcpy(a.fast, "888", 4);
    a.same = a.opposite = a.xmit = a.fastLit = a.lockLit = true;
    a.way = a.fastWay = 3;
  }
  std::memcpy(r.patrol, "888", 4);
  return r;
}

// ---- The plate reader ----
constexpr float kReaderW = 500.f, kReaderH = 200.f;
constexpr float kPlateW = 207.f, kPlateH = 103.5f, kPlateX[2] = {31.5f, 261.5f}, kPlateY = 48.25f; // its two plates
struct Camera
{
  std::string plate; // "AH3 76Y"; empty: none read yet
  std::string word;  // what stands under it, "LOCKED" as it comes
  bool lit = false;
  int shown = 10; // tenths of the plate that's to be seen (it flashes on a hit)
  std::string month, year; // its stickers: "MAY", "27"
  bool expired = false;
  bool art = false; // it's drawn over this from its own picture (platereader.cpp): the window stays empty here
};
struct Reader
{
  Camera camera[2]; // front, rear
};
inline bool operator==(const Camera& a, const Camera& b)
{
  return a.plate == b.plate && a.word == b.word && a.lit == b.lit && a.shown == b.shown && a.month == b.month && a.year == b.year &&
         a.expired == b.expired && a.art == b.art;
}
inline bool operator==(const Reader& a, const Reader& b)
{
  return a.camera[0] == b.camera[0] && a.camera[1] == b.camera[1];
}

// Two plates to look at while the reader is off and its size is being chosen.
inline Reader sample()
{
  Reader r;
  r.camera[0].plate = "AH3 76Y", r.camera[1].plate = "K42 9TB";
  for (Camera& c : r.camera)
    c.word = "LOCKED", c.month = "MAY", c.year = "27";
  return r;
}
} // namespace wraithart
