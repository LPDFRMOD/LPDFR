#pragma once

// What a police radio does to a voice (22 kHz mono samples, -1..1): the narrow voice channel, the levelling every
// two-way radio has, the carrier's hiss, a small speaker, the click of the key and the crash of the squelch when it's
// let go. No game code here.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fx
{
constexpr float kHz = 22050.f;
using Sound = std::vector<float>;

struct Rng
{
  uint32_t s = 0x1234567u;
  float next()
  {
    s ^= s << 13, s ^= s >> 17, s ^= s << 5;
    return float(s & 0xFFFF) / 32767.5f - 1.f;
  }
  float in(float a, float b) { return a + (b - a) * (next() * 0.5f + 0.5f); }
};

// One second-order filter (the usual audio cookbook ones).
struct Biquad
{
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
  static Biquad make(int kind, float hz, float q, float db = 0.f) // 0 low pass, 1 high pass, 2 peak
  {
    const float w = 6.2831853f * hz / kHz, c = std::cos(w), al = std::sin(w) / (2.f * q), A = std::pow(10.f, db / 40.f);
    float b0, b1, b2, a0, a1, a2;
    if (kind == 2)
      b0 = 1 + al * A, b1 = -2 * c, b2 = 1 - al * A, a0 = 1 + al / A, a1 = -2 * c, a2 = 1 - al / A;
    else
    {
      b1 = kind == 0 ? 1 - c : -(1 + c);
      b0 = b2 = kind == 0 ? b1 / 2 : -b1 / 2;
      a0 = 1 + al, a1 = -2 * c, a2 = 1 - al;
    }
    Biquad f;
    f.b0 = b0 / a0, f.b1 = b1 / a0, f.b2 = b2 / a0, f.a1 = a1 / a0, f.a2 = a2 / a0;
    return f;
  }
  float run(float x)
  {
    const float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
};

inline void filter(Sound& s, Biquad f)
{
  for (float& x : s)
    x = f.run(x);
}

// The voice channel: 24 dB an octave at both ends.
inline void band(Sound& s, float lo, float hi)
{
  for (float q : {0.541f, 1.307f})
  {
    filter(s, Biquad::make(1, lo, q));
    filter(s, Biquad::make(0, hi, q));
  }
}

inline void add(Sound& s, const Sound& more) { s.insert(s.end(), more.begin(), more.end()); }
inline void silence(Sound& s, float seconds) { s.insert(s.end(), size_t(seconds * kHz), 0.f); }

// Every voice at the same loudness (its loud parts: the pauses don't count).
inline void level(Sound& s, float rms)
{
  float peak = 0.f;
  for (float x : s)
    peak = std::max(peak, std::fabs(x));
  if (peak < 0.001f)
    return;
  double sum = 0;
  size_t n = 0;
  for (float x : s)
    if (std::fabs(x) > peak * 0.05f)
      sum += double(x) * x, ++n;
  const float now = float(std::sqrt(sum / double(std::max<size_t>(1, n))));
  const float g = std::min(rms / now, 8.f);
  for (float& x : s)
    x *= g;
}

// Loud parts held down, quiet ones brought up.
inline void compress(Sound& s, float over, float ratio, float makeup)
{
  const float up = 1.f - std::exp(-1.f / (0.004f * kHz)), down = 1.f - std::exp(-1.f / (0.11f * kHz));
  float env = 0.f;
  for (float& x : s)
  {
    const float a = std::fabs(x);
    env += (a > env ? up : down) * (a - env);
    x *= (env > over ? std::pow(env / over, 1.f / ratio - 1.f) : 1.f) * makeup;
  }
}

// Hiss through the same channel, breathing a little.
inline Sound hiss(size_t n, float amp, Rng& rng)
{
  Sound s(n);
  float drift = 0.f;
  for (float& x : s)
  {
    drift += 0.0004f * (rng.next() - drift);
    x = rng.next() * amp * (1.f + 20.f * drift);
  }
  band(s, 450.f, 2900.f);
  return s;
}

enum class From
{
  Dispatch, // a quiet desk
  Unit,     // a car on the road
  Air       // a helicopter
};

// A whole transmission as it comes out of your radio: squelch opens, the voice, squelch closes. inCar: the car's
// speaker, in the cabin; else the small one on your shoulder.
inline Sound received(Sound voice, From from, bool inCar, Rng& rng)
{
  const size_t lead = size_t(rng.in(0.10f, 0.20f) * kHz), tail = size_t(rng.in(0.09f, 0.16f) * kHz);
  level(voice, 0.16f);
  Sound s(lead, 0.f);
  add(s, voice);
  s.resize(s.size() + tail, 0.f);
  // Where they are: you hear the road, or the rotor, behind them.
  if (from != From::Dispatch)
  {
    Biquad low = Biquad::make(0, from == From::Air ? 900.f : 600.f, 0.7f);
    for (size_t i = 0; i < s.size(); ++i)
    {
      const float beat = from == From::Air ? 0.35f + 0.65f * std::pow(0.5f + 0.5f * std::sin(6.2831853f * 17.f * float(i) / kHz), 3.f) : 1.f;
      s[i] += low.run(rng.next()) * beat * (from == From::Air ? 0.055f : 0.028f);
    }
  }
  band(s, 300.f, 3000.f);
  filter(s, Biquad::make(2, 1900.f, 0.9f, 5.f)); // radios lift the consonants
  compress(s, 0.06f, 4.f, 2.4f);
  for (float& x : s)
    x = std::tanh(x * 1.5f) * 0.75f;
  filter(s, Biquad::make(0, 3100.f, 0.707f)); // what the drive added above the channel goes
  // The air between: hiss all along, and in the field now and then a moment where the signal flutters.
  const Sound noise = hiss(s.size(), from == From::Dispatch ? 0.020f : 0.034f, rng);
  size_t next = size_t(rng.in(0.8f, 3.f) * kHz), until = 0;
  float fade = 0.f, depth = 0.f;
  for (size_t i = 0; i < s.size(); ++i)
  {
    if (i == next)
    {
      depth = from == From::Dispatch ? rng.in(0.08f, 0.18f) : rng.in(0.2f, 0.5f);
      until = i + size_t(rng.in(0.03f, 0.09f) * kHz);
      next = until + size_t(rng.in(from == From::Dispatch ? 2.5f : 1.2f, 5.f) * kHz);
    }
    fade += 0.01f * ((i < until ? depth : 0.f) - fade);
    s[i] = s[i] * (1.f - fade) + noise[i] * (1.f + 5.f * fade);
  }
  // Let go: a burst of open squelch, cut off short.
  const size_t crash = size_t(rng.in(0.07f, 0.12f) * kHz);
  Sound burst = hiss(crash, 0.36f, rng);
  for (size_t i = 0; i < 40 && i < crash; ++i)
    burst[i] *= float(i) / 40.f, burst[crash - 1 - i] *= float(i) / 40.f;
  add(s, burst);
  // The speaker it comes out of.
  filter(s, Biquad::make(1, inCar ? 260.f : 480.f, 0.707f));
  filter(s, Biquad::make(2, inCar ? 850.f : 1500.f, 1.1f, 3.5f));
  if (inCar)
  {
    const Sound dry = s;
    const int d1 = int(0.0037f * kHz), d2 = int(0.0071f * kHz), d3 = int(0.0113f * kHz);
    for (int i = d3; i < int(s.size()); ++i)
      s[size_t(i)] += 0.22f * dry[size_t(i - d1)] + 0.15f * dry[size_t(i - d2)] + 0.09f * dry[size_t(i - d3)];
  }
  for (size_t i = 0; i < 60 && i < s.size(); ++i) // no hard edge as it opens
    s[i] *= float(i) / 60.f;
  silence(s, 0.03f);
  return s;
}

// The button on your own microphone.
inline Sound click(float amp, Rng& rng)
{
  Sound s(size_t(0.012f * kHz));
  for (size_t i = 0; i < s.size(); ++i)
  {
    const float t = float(i) / kHz;
    s[i] = amp * std::exp(-t * 520.f) * (0.6f * rng.next() + 0.7f * std::sin(6.2831853f * 1750.f * t));
  }
  return s;
}

// You key up: the click and the three quick beeps that say the channel is yours.
inline Sound keyUp(Rng& rng)
{
  Sound s = click(0.30f, rng);
  silence(s, 0.05f);
  for (int b = 0; b < 3; ++b)
  {
    const int n = int(0.034f * kHz);
    for (int i = 0; i < n; ++i)
      s.push_back(0.13f * std::min(1.f, float(std::min(i, n - i)) / 60.f) * std::sin(6.2831853f * 910.f * float(i) / kHz));
    silence(s, 0.026f);
  }
  return s;
}

// Your own voice: you hear yourself, not the radio.
inline Sound spoken(Sound voice)
{
  level(voice, 0.13f);
  for (float& x : voice)
    x = std::fabs(x) < 0.7f ? x : std::copysign(0.7f + 0.3f * std::tanh((std::fabs(x) - 0.7f) / 0.3f), x);
  return voice;
}

// Your voice through the horn behind the car's grille: no lows, no highs, two hard peaks, driven until it's rough, and
// the street throwing it back.
inline Sound loudspeaker(Sound voice, Rng& rng)
{
  level(voice, 0.17f);
  Sound s = click(0.34f, rng);
  silence(s, 0.07f);
  add(s, voice);
  silence(s, 0.05f);
  add(s, click(0.24f, rng));
  band(s, 420.f, 3800.f);
  filter(s, Biquad::make(2, 1150.f, 1.6f, 6.f));
  filter(s, Biquad::make(2, 2500.f, 2.2f, 5.f));
  compress(s, 0.07f, 5.f, 2.6f);
  for (float& x : s)
    x = std::tanh(x * 2.1f) * 0.62f;
  filter(s, Biquad::make(0, 4600.f, 0.707f));
  // The walls and the cars around: three returns, each duller than the last.
  const Sound dry = s;
  silence(s, 0.55f);
  Biquad dull[3] = {Biquad::make(0, 2300.f, 0.7f), Biquad::make(0, 1700.f, 0.7f), Biquad::make(0, 1200.f, 0.7f)};
  const float late[3] = {0.083f, 0.171f, 0.318f}, loud[3] = {0.26f, 0.17f, 0.10f};
  for (int e = 0; e < 3; ++e)
  {
    const size_t from = size_t(late[e] * kHz);
    for (size_t i = 0; i < dry.size() && from + i < s.size(); ++i)
      s[from + i] += loud[e] * dull[e].run(dry[i]);
  }
  for (float& x : s)
    x = std::max(-0.98f, std::min(0.98f, x));
  return s;
}
} // namespace fx
