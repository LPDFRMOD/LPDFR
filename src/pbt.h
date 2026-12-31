// The breath tester in your hand, shown close up while someone blows into it: its screen, the breath and its beeps
// (pbt.cpp). sobriety.cpp says when. The first half is what happens when, and what it sounds like: no game calls in there,
// so it can be tested, looked at and listened to without the game.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace pbtrules
{
constexpr int kRate = 44100;

struct Rng
{
  uint64_t s;
  explicit Rng(uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 0x2545F4914F6CDD1Dull) {}
  float next() // 0..1
  {
    s ^= s << 13, s ^= s >> 7, s ^= s << 17;
    return float((s >> 40) & 0xFFFFFF) / 16777216.f;
  }
  float in(float a, float b) { return a + (b - a) * next(); }
};

inline float clamp(float x) { return std::max(0.f, std::min(1.f, x)); }
inline float smooth(float a, float b, float x)
{
  const float t = clamp((x - a) / (b - a));
  return t * t * (3.f - 2.f * t);
}

// What it will read, in thousandths: the very digits the report has.
inline int thousandths(float bac)
{
  char b[32];
  std::snprintf(b, sizeof(b), "%.3f", double(std::max(0.f, std::min(9.999f, bac))));
  int n = 0;
  for (const char* p = b; *p; ++p)
    if (*p >= '0' && *p <= '9')
      n = n * 10 + (*p - '0');
  return n;
}

// One go at it, in seconds from the deep breath: they blow, it takes its sample, and the number climbs to what it is.
// WEAK: they don't blow hard enough at first, and it wants another.
struct Course
{
  bool weak = false;
  float puff0 = 0, puff1 = 0, again = 0;  // the weak one, and the beep after it
  float breath = 0, blow0 = 0, blow1 = 0; // the breath in, and the good one
  float click = 0, count0 = 0, count1 = 0; // its sample taken; the number climbs, and stands
  float wave[4] = {};
};

constexpr float kBreathIn = 0.75f;

// ROOM: the number stands by then at the latest (s).
inline Course course(uint64_t seed, bool weak, float room)
{
  Rng r(seed);
  Course c;
  for (float& w : c.wave)
    w = r.in(0.f, 6.2831853f);
  room = std::max(6.4f, room);
  c.weak = weak && room > 8.2f;
  if (c.weak)
  {
    c.puff0 = kBreathIn + 0.1f;
    c.puff1 = c.puff0 + r.in(0.85f, 1.15f);
    c.again = c.puff1 + 0.18f;
    c.breath = c.again + 0.45f;
  }
  c.blow0 = c.breath + kBreathIn + 0.1f;
  const float left = room - c.blow0;
  c.blow1 = c.blow0 + std::min(c.weak ? r.in(2.9f, 3.4f) : r.in(3.5f, 4.4f), left - 2.1f);
  c.click = c.blow1 - 0.16f;
  c.count0 = c.click + 0.42f;
  c.count1 = std::min(c.count0 + r.in(2.9f, 3.3f), room);
  return c;
}

// How hard they blow, 0..1 and a little over it as they start.
inline float flow(const Course& c, float t)
{
  const bool puff = c.weak && t < c.again;
  const float a = puff ? c.puff0 : c.blow0, b = puff ? c.puff1 : c.blow1;
  if (t <= a || t >= b + 0.12f)
    return 0.f;
  const float in = t - a, k = clamp(in / (b - a));
  float f = smooth(0.f, 0.13f, in) * (1.f + 0.16f * std::exp(-in / 0.22f));
  f *= 1.f + 0.045f * std::sin(6.2831853f * 1.9f * t + c.wave[0]) + 0.030f * std::sin(6.2831853f * 5.1f * t + c.wave[1]) +
       0.035f * std::sin(6.2831853f * 0.8f * t + c.wave[2]);
  f *= puff ? 0.52f - 0.22f * k : 1.f - 0.30f * k * k; // the air runs out
  f *= 1.f - 0.55f * smooth(b - 0.45f, b, t);
  return f * (1.f - smooth(b, b + 0.12f, t));
}

// How much air it has had, of what it wants (its bar).
inline float air(const Course& c, float t)
{
  if (c.weak && t < c.breath)
    return t < c.again ? 0.34f * clamp((t - c.puff0) / (c.puff1 - c.puff0)) : 0.f;
  return clamp((t - c.blow0 - 0.1f) / (c.click - c.blow0 - 0.1f));
}

// The number on it: up only, in uneven steps, quickly at first and slower towards what it is. READS is that.
inline int count(const Course& c, int reads, float t)
{
  if (t >= c.count1)
    return reads;
  if (t <= c.count0 || reads <= 0)
    return 0;
  // (It shows a new number about eleven times a second, never quite evenly.)
  constexpr float kStep = 0.09f;
  const auto turn = [&c](float i) { return (i + 0.2f + 0.2f * std::sin(i * 2.4f + c.wave[3])) * kStep; };
  const float in = t - c.count0, i = std::floor(in / kStep);
  const float at = std::max(0.f, turn(i) <= in ? turn(i) : turn(i - 1.f));
  const float u = clamp(at / (c.count1 - c.count0));
  return std::min(reads, int(float(reads) * (1.f - std::pow(1.f - u, 2.5f))));
}

enum class Face
{
  Wait,
  Ready,
  Blow,
  Again,
  Testing,
  Result
};

inline Face face(const Course& c, float t)
{
  if (t >= c.count1)
    return Face::Result;
  if (t >= c.click)
    return Face::Testing;
  return c.weak && t >= c.puff1 + 0.12f && t < c.blow0 ? Face::Again : Face::Blow;
}

// ---- What it sounds like ----
// A band of the noise (state variable filter), its pitch free to move.
struct Band
{
  float low = 0, band = 0;
  float next(float in, float hz, float q)
  {
    const float f = 2.f * std::sin(3.14159265f * std::min(hz, float(kRate) / 6.f) / float(kRate));
    low += f * band;
    const float high = in - low - band / q;
    band += f * high;
    return band / q;
  }
};

constexpr float kTone = 2370.f; // its little speaker

inline float length(const Course& c, bool over)
{
  return c.count1 + (over ? 0.95f : 0.45f);
}

// All of it, one channel, peaks around a third of full.
inline std::vector<float> sound(const Course& c, uint64_t seed, bool over)
{
  Rng r(seed ^ 0xB4EA7Bull);
  std::vector<float> out(size_t(length(c, over) * float(kRate)), 0.f);
  Band mouth, tube, lips, hiss, in1, in2, rumble;
  const float voice = r.in(0.90f, 1.12f); // (no two mouths are the same)
  float level = 0.f, inhale = 0.f, soft1 = 0.f, soft2 = 0.f;
  for (size_t i = 0; i < out.size(); ++i)
  {
    const float t = float(i) / float(kRate);
    if (t > c.blow1 + 0.6f)
      break;
    const float white = r.next() * 2.f - 1.f;
    level += (flow(c, t) - level) * 0.004f;
    // Air through a narrow tube: louder and brighter the harder it goes.
    const float loud = level * std::sqrt(std::max(0.f, level));
    float s = mouth.next(white, 520.f * voice * (0.8f + 0.2f * level), 1.1f) * 0.42f + tube.next(white, 1380.f * voice * (0.75f + 0.25f * level), 2.3f) * 0.85f +
              lips.next(white, 2950.f * voice * (0.8f + 0.2f * level), 1.7f) * 0.62f + hiss.next(white, 5600.f, 0.8f) * 0.30f * level;
    s += rumble.next(white, 150.f, 0.9f) * 0.9f * std::max(0.f, level - 0.75f);
    s *= loud * 0.29f;
    // The breath in before it.
    float b = 0.f;
    for (const float at : {0.f, c.weak ? c.breath : 0.f})
      if (t >= at && t < at + kBreathIn)
        b = smooth(at, at + 0.38f, t) * (1.f - smooth(at + kBreathIn - 0.12f, at + kBreathIn, t));
    inhale += (b - inhale) * 0.006f;
    s += (in1.next(white, (900.f + 500.f * inhale) * voice, 1.6f) * 0.6f + in2.next(white, 2500.f * voice, 1.5f) * 0.55f) * inhale * 0.085f;
    // (Hardly anything of a breath is higher than this.)
    soft1 += (s - soft1) * 0.62f;
    soft2 += (soft1 - soft2) * 0.62f;
    out[i] = soft2;
  }
  // Its tones: a steady one while the air is right, two short ones when it has its sample, two low ones when it hasn't.
  const auto beep = [&out](float from, float to, float hz, float amp) {
    const size_t a = size_t(std::max(0.f, from) * float(kRate)), b = std::min(out.size(), size_t(std::max(0.f, to) * float(kRate)));
    for (size_t i = a; i < b; ++i)
    {
      const float t = float(i - a) / float(kRate), left = float(b - i) / float(kRate), e = std::min(1.f, std::min(t, left) / 0.004f), w = 6.2831853f * hz * t;
      out[i] += amp * e * (std::sin(w) + 0.30f * std::sin(2.f * w) + 0.16f * std::sin(3.f * w));
    }
  };
  // The valve that takes the sample: a tick and a small knock.
  const auto valve = [&out, &r](float at, float amp) {
    const size_t a = size_t(at * float(kRate));
    for (size_t i = 0; i < size_t(kRate / 25) && a + i < out.size(); ++i)
    {
      const float t = float(i) / float(kRate), up = std::min(1.f, t / 0.0004f);
      out[a + i] += amp * up * ((r.next() * 2.f - 1.f) * std::exp(-t / 0.0011f) + 0.55f * std::sin(6.2831853f * 1850.f * t) * std::exp(-t / 0.0030f) +
                                0.70f * std::sin(6.2831853f * 210.f * t) * std::exp(-t / 0.0090f));
    }
  };
  if (c.weak)
  {
    beep(c.puff0 + 0.20f, c.puff1 - 0.10f, kTone, 0.026f);
    beep(c.again, c.again + 0.12f, 1180.f, 0.055f);
    beep(c.again + 0.19f, c.again + 0.33f, 1180.f, 0.055f);
  }
  beep(c.blow0 + 0.20f, c.click, kTone, 0.026f);
  valve(c.click, 0.20f);
  valve(c.click + 0.075f, 0.11f);
  beep(c.click + 0.13f, c.click + 0.20f, kTone, 0.060f);
  beep(c.click + 0.27f, c.click + 0.34f, kTone, 0.060f);
  if (over)
    for (int i = 0; i < 3; ++i)
      beep(c.count1 + 0.26f * float(i), c.count1 + 0.26f * float(i) + 0.17f, kTone, 0.060f);
  else
    beep(c.count1, c.count1 + 0.28f, kTone, 0.055f);
  return out;
}
} // namespace pbtrules

namespace pbt
{
// Someone is going to blow into it: BAC is what it will read. Made ready out of sight.
void begin(float bac, uint64_t seed, bool weak);
void show();             // it comes up on the screen, warming up
void blow(float room);   // they breathe in now; the number stands within ROOM seconds
bool started();
bool read();             // it stands
void away();             // it's over: nothing more is heard, and it goes (by itself a while after the number stands)
void tick(double now);   // every frame, whether there's a test or not
void clear();            // at once
} // namespace pbt
