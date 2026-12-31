// The breath tester on the screen and what's heard of it (pbt.h).
//
// Its body is a picture, worked out once from its shape and a light above it, on a thread of its own at the size it takes
// on this screen. The glass in it is left open: behind it come the lit panel and the numbers, drawn anew every frame. The
// breath and the beeps are made on the same thread when the blow begins, and played from there: they stop with the test, and
// wait while the game stands still.
#include "pbt.h"

#include <atomic>
#include <memory>
#include <string>

#include "game.h"
#include "hud.h"
#include "input.h"
#include "lang.h"
#include "police.h"
#include "radio.h"

#include <mmsystem.h>

namespace pbt
{
namespace
{
using namespace pbtrules;

// ---- Its shape, in units of its own (the picture is kWide by kTall of them, y down) ----
constexpr float kWide = 150.f, kTall = 250.f;
constexpr float kOnScreen = 0.465f; // how tall the picture is, of the screen
struct Rect
{
  float x, y, w, h;
};
constexpr Rect kBody = {24.f, 33.f, 104.f, 206.f};
constexpr Rect kFace = {33.f, 46.f, 86.f, 78.f};  // the dark glass
constexpr Rect kGlass = {38.f, 51.f, 76.f, 58.f}; // the panel behind it
constexpr float kTubeY = 21.f, kTubeR = 8.2f, kTubeFrom = 5.f, kTubeTo = 116.f;
constexpr Rect kCradle = {57.f, 9.f, 38.f, 34.f};
constexpr float kBigX = 76.f, kBigY = 156.f, kBigR = 17.f;
constexpr float kSmallY = 201.f, kSmallL = 52.f, kSmallR = 100.f;

struct V
{
  float x = 0, y = 0, z = 0;
};
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
V mixed(V a, V b, float k) { return a * (1.f - k) + b * k; }
float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V unit(V a)
{
  const float l = std::sqrt(std::max(1e-12f, dot(a, a)));
  return a * (1.f / l);
}

// Under 0 inside.
float box(float x, float y, const Rect& b, float r)
{
  const float dx = std::fabs(x - b.x - b.w * 0.5f) - b.w * 0.5f + r, dy = std::fabs(y - b.y - b.h * 0.5f) - b.h * 0.5f + r;
  return std::hypot(std::max(0.f, dx), std::max(0.f, dy)) + std::min(0.f, std::max(dx, dy)) - r;
}
float disc(float x, float y, float cx, float cy, float r)
{
  return std::hypot(x - cx, y - cy) - r;
}

float grain(int x, int y)
{
  uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return float((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
}
float grains(float x, float y) // the fine pebbling of moulded plastic
{
  const float fx = std::floor(x), fy = std::floor(y), u = x - fx, v = y - fy;
  const int i = int(fx), j = int(fy);
  const float a = u * u * (3 - 2 * u), b = v * v * (3 - 2 * v);
  return (grain(i, j) * (1 - a) + grain(i + 1, j) * a) * (1 - b) + (grain(i, j + 1) * (1 - a) + grain(i + 1, j + 1) * a) * b;
}

// The body is a little narrower at the hand.
float bodyAt(float x, float y)
{
  const float t = clamp((y - 120.f) / 110.f), k = 1.f + 0.085f * t * t * (3.f - 2.f * t);
  return box(76.f + (x - 76.f) * k, y, kBody, 17.f);
}
float grip(float x, float y) // the softer sides
{
  const float side = std::fabs(x - 76.f) - 43.5f + 3.5f * smooth(118.f, 215.f, y);
  const float u = std::max(0.f, 6.f - side), v = std::max(0.f, std::max(139.f - y, y - 213.f)); // (round at its ends)
  return std::hypot(u, v) - 6.f;
}

float height(float x, float y)
{
  const float d = -bodyAt(x, y);
  if (d < 0.f)
    return 0.f;
  const float k = clamp(d / 10.f), c = (x - 76.f) / 52.f;
  float h = 9.f * std::sqrt(std::max(0.f, 1.f - (1.f - k) * (1.f - k))) + 6.5f * (1.f - c * c);
  h -= 0.55f * std::exp(-std::pow((d - 5.2f) / 0.42f, 2.f)); // where its two halves meet
  const float g = grip(x, y);
  h += 0.7f * smooth(0.8f, -0.8f, g);
  if (g < 0.f)
    h -= 0.75f * std::pow(0.5f + 0.5f * std::cos(6.2831853f * y / 6.4f), 6.f) * smooth(0.f, -2.f, g); // ribs
  const float f = box(x, y, kFace, 7.f);
  h -= 1.0f * smooth(0.9f, -0.5f, f);
  const float big = disc(x, y, kBigX, kBigY, kBigR);
  h -= 1.1f * std::exp(-std::pow((big - 1.3f) / 1.1f, 2.f));
  if (big < 0.f)
    h += 2.0f * std::sqrt(clamp(-big / 3.2f)) - 1.3f * smooth(-4.f, -kBigR, big); // a dished key
  for (float cx : {kSmallL, kSmallR})
  {
    const float s = box(x, y, {cx - 11.f, kSmallY - 6.5f, 22.f, 13.f}, 6.4f);
    h -= 0.9f * std::exp(-std::pow((s - 1.0f) / 0.9f, 2.f));
    if (s < 0.f)
      h += 1.5f * std::sqrt(clamp(-s / 2.6f));
  }
  return h;
}

// What stands around it: a big soft light above on the left, a cool edge from the right, a dark street below.
V around(V d)
{
  V c = mixed({0.050f, 0.054f, 0.062f}, {0.34f, 0.37f, 0.42f}, smooth(-0.35f, 0.95f, -d.y));
  c = c + V{1.f, 0.96f, 0.90f} * (2.4f * smooth(0.80f, 0.97f, dot(d, unit({-0.50f, -0.62f, 0.60f}))));
  c = c + V{0.62f, 0.78f, 1.f} * (0.9f * smooth(0.86f, 0.98f, dot(d, unit({0.86f, -0.10f, 0.50f}))));
  return c;
}

struct Skin
{
  V colour;
  float shine = 0.04f, polish = 0.f; // how much it mirrors, head on; 1: like glass
};

V lit(const Skin& s, V n)
{
  static const V key = unit({-0.46f, -0.66f, 0.60f}), fill = unit({0.75f, 0.10f, 0.66f});
  const V r = {2.f * n.z * n.x, 2.f * n.z * n.y, 2.f * n.z * n.z - 1.f};
  const float edge = std::pow(1.f - clamp(n.z), 5.f), mirror = s.shine + (1.f - s.shine) * edge * (0.25f + 0.75f * s.polish);
  // (A rough skin mirrors the light spread out.)
  const V sheen = mixed(V{0.30f, 0.31f, 0.33f} * (0.30f + 1.5f * clamp(dot(r, key))), around(r), 0.25f + 0.75f * s.polish);
  const float day = 0.30f + 1.05f * clamp(dot(n, key)) + 0.22f * clamp(dot(n, fill));
  return {s.colour.x * day + sheen.x * mirror, s.colour.y * day + sheen.y * mirror, s.colour.z * day + sheen.z * mirror};
}

struct Dot // premultiplied
{
  V c;
  float a = 0.f;
};
void over(Dot& below, V c, float a)
{
  below.c = below.c * (1.f - a) + c * a;
  below.a = below.a * (1.f - a) + a;
}

float line(float d, float half, float soft) // how much of a line's there, D from its middle
{
  return 1.f - smooth(half - soft, half + soft, std::fabs(d));
}

// The marks printed on its keys.
float marks(float x, float y, float px)
{
  float m = 0.f;
  // big: a breath, three bent lines
  for (int i = -1; i <= 1; ++i)
  {
    const float u = (x - kBigX) / 7.f, bend = 1.1f * std::sin(u * 3.1f), len = i == 0 ? 7.f : 5.2f;
    if (std::fabs(x - kBigX) < len)
      m = std::max(m, line(y - kBigY - float(i) * 4.2f - bend, 0.62f, px) * smooth(len, len - 0.8f, std::fabs(x - kBigX)));
  }
  // left: on and off
  {
    const float dx = x - kSmallL, dy = y - kSmallY, d = std::hypot(dx, dy);
    const bool gap = dy < 0.f && std::fabs(dx) < 1.4f;
    if (!gap)
      m = std::max(m, line(d - 3.1f, 0.46f, px));
    if (std::fabs(dx) < 1.2f && dy < 0.2f && dy > -4.3f)
      m = std::max(m, line(dx, 0.46f, px));
  }
  // right: its light
  {
    const float dx = x - kSmallR, dy = y - kSmallY, d = std::hypot(dx, dy);
    m = std::max(m, line(d - 1.7f, 0.42f, px));
    if (d > 3.0f && d < 4.7f)
      for (int i = 0; i < 4; ++i)
      {
        const float a = 0.7853982f * float(i), across = dx * std::sin(a) - dy * std::cos(a);
        m = std::max(m, line(across, 0.36f, px));
      }
  }
  return m;
}

Dot dotAt(float x, float y, float px)
{
  Dot out;
  // Its shadow on whatever's behind.
  {
    const float d = std::min(bodyAt(x - 3.5f, y - 5.5f), box(x - 3.5f, y - 5.5f, {kTubeFrom, kTubeY - kTubeR, kTubeTo - kTubeFrom, kTubeR * 2}, 7.f));
    over(out, {0, 0, 0}, 0.46f * (1.f - smooth(-5.f, 9.f, d)));
  }
  // The mouthpiece: a clear tube lying across the top, its lip towards them.
  {
    const float lip = smooth(26.f, 12.f, x), radius = kTubeR * (1.f - 0.22f * lip) + 1.7f * line(x - 33.f, 1.5f, 0.5f) + 1.3f * smooth(kTubeTo - 5.f, kTubeTo - 3.5f, x);
    const float v = (y - kTubeY) / radius, ends = std::max(kTubeFrom - x, x - kTubeTo);
    const float in = 1.f - smooth(-px, px, std::max((std::fabs(v) - 1.f) * radius, ends));
    if (in > 0.f)
    {
      const float w = std::min(0.999f, std::fabs(v)), z = std::sqrt(1.f - w * w);
      const float bore = std::fabs(y - kTubeY) / (radius * 0.60f);
      const V milk = {0.80f, 0.86f, 0.90f};
      const float wall = std::exp(-std::pow((bore - 1.f) / 0.10f, 2.f)), high = std::exp(-std::pow((v + 0.52f) / 0.085f, 2.f)), low = std::exp(-std::pow((v - 0.66f) / 0.10f, 2.f));
      // (Thicker to look through at its edges; its ends and rings show most.)
      float a = 0.17f + 0.55f * std::pow(w, 6.f) + 0.20f * wall + 0.16f * line(x - 33.f, 1.3f, 0.5f) + 0.10f * lip;
      const V c = milk * (0.62f + 0.38f * z) + V{1.f, 1.f, 1.f} * (0.55f * high + 0.30f * low);
      a += 0.62f * high + 0.24f * low;
      a = std::max(a, 0.85f * line(x - kTubeFrom - 0.6f, 0.5f, px + 0.2f));
      over(out, c, clamp(a) * in);
    }
  }
  // What holds the tube.
  {
    const float d = box(x, y, kCradle, 6.f), in = 1.f - smooth(-px, px, d);
    if (in > 0.f)
    {
      const auto h = [](float u, float w) {
        const float e = clamp(-box(u, w, kCradle, 6.f) / 4.f);
        const float v2 = (w - kTubeY) / (kTubeR + 2.6f);
        return 3.2f * std::sqrt(std::max(0.f, 1.f - (1.f - e) * (1.f - e))) + 7.f * std::sqrt(std::max(0.f, 1.f - v2 * v2));
      };
      const float e = 0.35f;
      const V n = unit({(h(x - e, y) - h(x + e, y)) / (2 * e), (h(x, y - e) - h(x, y + e)) / (2 * e), 1.6f});
      const float g = grains(x * 2.4f, y * 2.4f) - 0.5f;
      over(out, lit({{0.020f, 0.021f, 0.024f}, 0.045f, 0.12f}, unit({n.x + g * 0.10f, n.y + g * 0.08f, n.z})), in);
    }
  }
  // The body.
  const float d = bodyAt(x, y), in = 1.f - smooth(-px, px, d);
  if (in <= 0.f)
    return out;
  const float e = std::max(0.30f, px);
  V n = unit({(height(x - e, y) - height(x + e, y)) / (2 * e), (height(x, y - e) - height(x, y + e)) / (2 * e), 1.25f});
  const float f = box(x, y, kFace, 7.f), big = disc(x, y, kBigX, kBigY, kBigR), g = grip(x, y);
  float small = 99.f;
  for (float cx : {kSmallL, kSmallR})
    small = std::min(small, box(x, y, {cx - 11.f, kSmallY - 6.5f, 22.f, 13.f}, 6.4f));
  Skin s;
  float rough = 1.f;
  if (f < -0.4f)
    s = {{0.010f, 0.011f, 0.013f}, 0.045f, 1.f}, rough = 0.f, n = unit({(x - 76.f) * 0.0012f, (y - 85.f) * 0.0012f, 1.f});
  else if (big < 0.f)
    s = {{0.060f, 0.125f, 0.200f}, 0.040f, 0.22f}, rough = 0.35f; // blue rubber
  else if (small < 0.f)
    s = {{0.120f, 0.126f, 0.137f}, 0.040f, 0.18f}, rough = 0.35f;
  else if (g < 0.f)
    s = {{0.013f, 0.0135f, 0.015f}, 0.026f, 0.02f}, rough = 0.6f;
  else
    s = {{0.034f, 0.036f, 0.041f}, 0.050f, 0.20f};
  if (rough > 0.f)
  {
    const float a = grains(x * 2.1f, y * 2.1f) - 0.5f, b = grains(x * 2.1f + 40.f, y * 2.1f + 17.f) - 0.5f;
    n = unit({n.x + a * 0.16f * rough, n.y + b * 0.16f * rough, n.z});
  }
  V c = lit(s, n);
  // In the gaps round the keys and the glass it's darker.
  c = c * (1.f - 0.60f * std::exp(-std::pow((big - 1.1f) / 1.3f, 2.f))) * (1.f - 0.55f * std::exp(-std::pow((small - 0.9f) / 1.1f, 2.f))) *
      (1.f - 0.45f * std::exp(-std::pow((f - 0.4f) / 0.8f, 2.f)));
  const float m = marks(x, y, px);
  if (m > 0.f)
    c = mixed(c, V{0.80f, 0.83f, 0.86f} * (0.55f + 0.45f * clamp(n.z)), m * 0.88f);
  over(out, c, in);
  // The glass: open over the panel but for the shadow its frame throws on it and a sheen across it.
  const float p = box(x, y, kGlass, 2.2f), hole = 1.f - smooth(-px, px, p);
  if (hole > 0.f)
  {
    const float top = y - kGlass.y, left = x - kGlass.x, right = kGlass.x + kGlass.w - x, foot = kGlass.y + kGlass.h - y;
    const float shade = clamp(0.62f * std::exp(-top / 2.4f) + 0.42f * std::exp(-left / 2.0f) + 0.16f * std::exp(-right / 1.4f) + 0.10f * std::exp(-foot / 1.4f));
    Dot glass;
    over(glass, {0.f, 0.f, 0.f}, shade);
    const float slant = x + y * 0.62f, sheen = 0.075f * smooth(74.f, 76.f, slant) * (1.f - smooth(97.f, 99.f, slant)) + 0.045f * smooth(103.f, 104.f, slant) * (1.f - smooth(109.f, 110.f, slant));
    over(glass, {1.f, 1.f, 1.f}, sheen * (1.f - 0.5f * clamp(top / kGlass.h)));
    out.c = out.c * (1.f - hole) + glass.c * hole;
    out.a = out.a * (1.f - hole) + glass.a * hole;
  }
  else // the dark glass round it has the same sheen
  {
    const float slant = x + y * 0.62f;
    if (f < -0.4f)
      out.c = out.c + V{1.f, 1.f, 1.f} * (0.016f * smooth(74.f, 76.f, slant) * (1.f - smooth(97.f, 99.f, slant)));
  }
  return out;
}

uint32_t packed(const Dot& d)
{
  const auto film = [](float v) { return std::pow(clamp(v / (1.f + 0.18f * v)), 1.f / 2.2f); };
  const float a = clamp(d.a);
  // (Premultiplied light goes through the film as itself, and is multiplied again.)
  const float k = a > 0.001f ? 1.f / a : 0.f;
  const uint32_t A = uint32_t(a * 255.f + 0.5f);
  const auto one = [&](float v) { return std::min(A, uint32_t(film(v * k) * a * 255.f + 0.5f)); };
  return A << 24 | one(d.c.x) << 16 | one(d.c.y) << 8 | one(d.c.z);
}

// ---- Its own thread ----
struct Job
{
  std::atomic<bool> stop{false}, go{false}, drawn{false};
  std::atomic<ULONGLONG> beat{0}; // the last frame (GetTickCount64)
  int w = 0, h = 0;               // the picture to draw; 0: there's one already
  std::vector<uint32_t> picture;
  Course course;
  uint64_t seed = 0;
  bool over = false;
  float gain = 0.f;
  std::atomic<int> played{-1}; // for the log: ms of it heard, -2 no sound here
};
using JobPtr = std::shared_ptr<Job>;

void paint(Job& j)
{
  j.picture.assign(size_t(j.w) * size_t(j.h), 0);
  const float unitsX = kWide / float(j.w), unitsY = kTall / float(j.h);
  for (int y = 0; y < j.h && !j.stop; ++y)
    for (int x = 0; x < j.w; ++x)
      j.picture[size_t(y) * size_t(j.w) + size_t(x)] = packed(dotAt((float(x) + 0.5f) * unitsX, (float(y) + 0.5f) * unitsY, unitsX * 0.75f));
}

// In short pieces, so that it fades out when the test is stopped and waits while the game stands still.
void play(Job& j)
{
  const std::vector<float> all = sound(j.course, j.seed, j.over);
  constexpr int kPiece = kRate / 50, kPieces = 5; // 20 ms each
  WAVEFORMATEX wf{};
  wf.wFormatTag = WAVE_FORMAT_PCM;
  wf.nChannels = 1;
  wf.nSamplesPerSec = DWORD(kRate);
  wf.wBitsPerSample = 16;
  wf.nBlockAlign = 2;
  wf.nAvgBytesPerSec = wf.nSamplesPerSec * 2;
  HWAVEOUT out = nullptr;
  if (waveOutOpen(&out, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
  {
    j.played = -2;
    return;
  }
  std::vector<int16_t> pcm(size_t(kPiece * kPieces));
  WAVEHDR hdr[kPieces] = {};
  bool ok = true;
  for (int i = 0; i < kPieces; ++i)
  {
    hdr[i].lpData = reinterpret_cast<LPSTR>(&pcm[size_t(i * kPiece)]);
    hdr[i].dwBufferLength = DWORD(kPiece * 2);
    ok = ok && waveOutPrepareHeader(out, &hdr[i], sizeof(WAVEHDR)) == MMSYSERR_NOERROR;
    hdr[i].dwFlags |= WHDR_DONE;
  }
  float level = 1.f;
  int stuck = 0;
  for (size_t at = 0, turn = 0; ok && at < all.size();)
  {
    const bool still = GetTickCount64() - j.beat > 250;
    if (level == 0.f && j.stop)
      break;
    if (level == 0.f && still)
    {
      Sleep(10);
      continue;
    }
    WAVEHDR& b = hdr[turn % kPieces];
    if (!(b.dwFlags & WHDR_DONE))
    {
      if (++stuck > 600) // (3 s and nothing played: the device is gone)
        break;
      Sleep(5);
      continue;
    }
    stuck = 0;
    const float to = j.stop || still ? 0.f : 1.f;
    int16_t* const p = reinterpret_cast<int16_t*>(b.lpData);
    for (int i = 0; i < kPiece; ++i)
    {
      const float x = at + size_t(i) < all.size() ? all[at + size_t(i)] : 0.f;
      p[i] = int16_t(std::max(-1.f, std::min(1.f, x * j.gain * (level + (to - level) * float(i) / float(kPiece)))) * 32000.f);
    }
    level = to;
    b.dwFlags &= ~DWORD(WHDR_DONE);
    ok = waveOutWrite(out, &b, sizeof(WAVEHDR)) == MMSYSERR_NOERROR;
    at += size_t(kPiece);
    ++turn;
    j.played = int(at * 1000 / size_t(kRate));
  }
  for (int i = 0; ok && i < 40; ++i) // the last pieces play out
  {
    bool done = true;
    for (const WAVEHDR& b : hdr)
      done = done && (b.dwFlags & WHDR_DONE);
    if (done)
      break;
    Sleep(5);
  }
  waveOutReset(out);
  for (WAVEHDR& b : hdr)
    waveOutUnprepareHeader(out, &b, sizeof(WAVEHDR));
  waveOutClose(out);
}

struct Thread
{
  JobPtr job;
  HMODULE self;
};
DWORD WINAPI run(LPVOID p)
{
  Thread* t = static_cast<Thread*>(p);
  const HMODULE self = t->self;
  {
    Job& j = *t->job;
    if (j.w > 0)
    {
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
      paint(j);
      j.drawn = !j.stop; // (put away meanwhile: it's only half a picture)
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    }
    while (!j.stop && !j.go)
      Sleep(5);
    if (!j.stop && j.gain > 0.f)
      play(j);
  }
  delete t;
  FreeLibraryAndExitThread(self, 0); // (it keeps the plugin loaded until here)
  return 0;
}

bool launch(const JobPtr& job)
{
  HMODULE self = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&run), &self))
    return false;
  Thread* t = new Thread{job, self};
  if (const HANDLE h = CreateThread(nullptr, 0, run, t, 0, nullptr))
  {
    CloseHandle(h);
    return true;
  }
  delete t;
  FreeLibrary(self);
  return false;
}

// ---- On the screen ----
using MakeFn = int (*)(const uint32_t*, int, int);
using SetFn = BOOL (*)(int, const uint32_t*, int, int);
MakeFn g_make = nullptr;
SetFn g_set = nullptr;
bool g_looked = false;
int g_texture = -1, g_textureH = 0;
int g_winW = 2560, g_winH = 1440;

JobPtr g_job;
bool g_up = false;            // it belongs on the screen
int g_reads = 0;
bool g_over = false;
float g_level = 0.f;          // how far it has come up
float g_aside = 0.f, g_t = 0.f; // moved over for a panel of LPDFR's; s since the breath in
double g_last = 0, g_shownAt = 0;
bool g_started = false, g_told = false, g_weak = false;
Course g_c;
constexpr float kStay = 3.6f; // s the number stays to be read

void window()
{
  const HWND fg = GetForegroundWindow();
  DWORD pid = 0;
  if (fg)
    GetWindowThreadProcessId(fg, &pid);
  RECT r{};
  if (fg && pid == GetCurrentProcessId() && GetClientRect(fg, &r) && r.right >= 640 && r.bottom >= 360)
    g_winW = int(r.right), g_winH = int(r.bottom);
}

// Its units on the screen.
struct Frame
{
  float x, y, kx, ky;
  float X(float u) const { return x + u * kx; }
  float Y(float v) const { return y + v * ky; }
  void rect(const Rect& r, uint32_t c) const { drawRect(X(r.x), Y(r.y), r.w * kx, r.h * ky, c); }
  void text(const std::string& s, float u, float v, float size, uint32_t c, int align) const { drawTextFont(s.c_str(), X(u), Y(v), size * ky, c, align, 3); }
};

const char* logOnly(const char* text) // (printed on it, in no language but its own: tools/gen_lang.py leaves these out)
{
  return text;
}

uint32_t tone(uint32_t c, float a)
{
  return (c & 0xFFFFFF00u) | uint32_t(clamp(float(c & 0xFF) / 255.f * a) * 255.f + 0.5f);
}

constexpr uint32_t kInk = 0x10170FFF;

// One digit of the panel: seven bars, each cut to a point at its ends, all leaning a little.
void digit(const Frame& f, int what, float x, float y, float w, float h, float thick, uint32_t on, uint32_t off)
{
  static const uint8_t kBars[11] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F, 0x40}; // a..g from the low bit; 10: a dash
  const float t = thick * 0.5f, gap = 0.32f, mid = h * 0.5f;
  struct Bar
  {
    float x0, y0, x1, y1;
  };
  const Bar bars[7] = {{t, t, w - t, t}, {w - t, t, w - t, mid}, {w - t, mid, w - t, h - t}, {t, h - t, w - t, h - t}, {t, mid, t, h - t}, {t, t, t, mid}, {t, mid, w - t, mid}};
  for (int i = 0; i < 7; ++i)
  {
    const uint32_t c = (kBars[what] >> i) & 1 ? on : off;
    if (!(c & 0xFF))
      continue;
    const Bar& b = bars[i];
    const bool flat = b.y0 == b.y1;
    float p[12];
    if (flat)
    {
      const float a = b.x0 + gap, e = b.x1 - gap;
      const float q[12] = {a, b.y0, a + t, b.y0 - t, e - t, b.y0 - t, e, b.y0, e - t, b.y0 + t, a + t, b.y0 + t};
      std::copy(q, q + 12, p);
    }
    else
    {
      const float a = b.y0 + gap, e = b.y1 - gap;
      const float q[12] = {b.x0, a, b.x0 + t, a + t, b.x0 + t, e - t, b.x0, e, b.x0 - t, e - t, b.x0 - t, a + t};
      std::copy(q, q + 12, p);
    }
    for (int k = 0; k < 6; ++k)
      p[k * 2] = f.X(x + p[k * 2] + (h - p[k * 2 + 1]) * 0.10f), p[k * 2 + 1] = f.Y(y + p[k * 2 + 1]);
    drawPoly(p, 6, c);
  }
}

void panel(const Frame& f, float a, double now)
{
  const bool begun = g_started;
  const Face is = begun ? face(g_c, g_t) : now - g_shownAt < 1.1 ? Face::Wait : Face::Ready;
  // Behind the numbers: lit from its foot. The light turns with what it reads.
  const bool stands = is == Face::Result;
  const uint32_t low = !stands ? 0xC9D6BEFF : g_over ? 0xF07A62FF : g_reads > 0 ? 0xF2C65AFF : 0xA6DE96FF;
  const uint32_t high = !stands ? 0xAFC0A4FF : g_over ? 0xD9543FFF : g_reads > 0 ? 0xDDAA38FF : 0x82C474FF;
  constexpr int kRows = 10;
  for (int i = 0; i < kRows; ++i)
  {
    uint32_t c = 0;
    for (int s = 8; s <= 24; s += 8)
    {
      const float u = float((high >> s) & 0xFF), v = float((low >> s) & 0xFF);
      c |= uint32_t(u + (v - u) * float(i) / float(kRows - 1) + 0.5f) << s;
    }
    const float row = kGlass.h / float(kRows);
    f.rect({kGlass.x, kGlass.y + row * float(i), kGlass.w, i + 1 < kRows ? row + 0.8f : row}, c | uint32_t(clamp(a) * 255.f + 0.5f));
  }
  const uint32_t ink = tone(kInk, 0.93f * a), ghost = tone(kInk, 0.055f * a), shade = tone(kInk, 0.15f * a), small = tone(kInk, 0.80f * a);
  // Along the top, printed on the panel: what it measures, and its battery.
  f.text(logOnly("BrAC"), kGlass.x + 4.f, kGlass.y + 2.8f, 7.0f, small, 0);
  f.text(logOnly("g/210 L"), kGlass.x + 25.f, kGlass.y + 2.8f, 7.0f, small, 0);
  {
    const Rect b = {kGlass.x + kGlass.w - 16.f, kGlass.y + 4.2f, 10.f, 5.4f};
    const float t = 0.6f;
    f.rect({b.x, b.y, b.w, t}, small), f.rect({b.x, b.y + b.h - t, b.w, t}, small), f.rect({b.x, b.y, t, b.h}, small), f.rect({b.x + b.w - t, b.y, t, b.h}, small);
    f.rect({b.x + b.w, b.y + 1.5f, 1.1f, b.h - 3.f}, small);
    for (int i = 0; i < 3; ++i)
      f.rect({b.x + 1.2f + 2.65f * float(i), b.y + 1.2f, 2.2f, b.h - 2.4f}, small);
  }
  // The number.
  constexpr float w = 13.6f, h = 24.f, step = 16.5f, thick = 3.4f;
  const float x0 = kGlass.x + 3.6f, y0 = kGlass.y + 13.0f;
  const int n = begun ? count(g_c, g_reads, g_t) : 0;
  const int digits[4] = {(n / 1000) % 10, (n / 100) % 10, (n / 10) % 10, n % 10};
  for (int pass = 0; pass < 2; ++pass) // (what's lit throws a faint shadow on the back of the panel)
    for (int i = 0; i < 4; ++i)
    {
      const float x = x0 + step * float(i) + (i ? 2.2f : 0.f) + (pass ? 0.f : 0.7f), y = y0 + (pass ? 0.f : 0.9f);
      digit(f, is == Face::Wait ? 10 : digits[i], x, y, w, h, thick, pass ? ink : shade, pass ? ghost : 0);
    }
  if (is != Face::Wait)
    f.rect({x0 + w + 0.9f, y0 + h - 3.0f, 3.0f, 3.0f}, ink);
  // The air it has had: a row of blocks that fills.
  const float airY = kGlass.y + 40.4f;
  constexpr int kBlocks = 16;
  const float part = begun ? air(g_c, g_t) : 0.f;
  for (int i = 0; i < kBlocks; ++i)
  {
    const bool full = !stands && part * float(kBlocks) >= float(i) + 0.5f;
    f.rect({kGlass.x + 4.f + 4.27f * float(i), airY, 3.45f, 4.0f}, full ? ink : ghost);
  }
  // And a word.
  std::string word;
  bool blink = false;
  switch (is)
  {
  case Face::Wait: word = lang::tr("Wait"); break;
  case Face::Ready: word = lang::tr("Ready"); break;
  case Face::Blow: word = lang::tr("Blow"), blink = flow(g_c, g_t) < 0.05f; break;
  case Face::Again: word = lang::tr("Blow harder"), blink = true; break;
  case Face::Testing: word = lang::tr("Testing"); break;
  case Face::Result: word = lang::tr(g_over ? "Over the limit" : g_reads > 0 ? "Under the limit" : "No alcohol"); break;
  }
  if (!blink || std::fmod(now, 0.5) < 0.34)
    f.text(word, kGlass.x + kGlass.w * 0.5f, kGlass.y + 46.2f, 9.2f, ink, 1);
}

void picture()
{
  if (!g_job || !g_job->drawn || g_job->picture.empty())
    return;
  const Job& j = *g_job;
  if (g_texture < 0)
    g_texture = g_make(j.picture.data(), j.w, j.h);
  else
    g_set(g_texture, j.picture.data(), j.w, j.h);
  g_textureH = j.h;
  g_job->picture = {};
  core::log("breath tester: drawn %d x %d on a screen of %d x %d%s", j.w, j.h, g_winW, g_winH, g_texture < 0 ? ": ViceHook made no picture of it" : "");
}

void draw(double now)
{
  // Lower right, its middle a little above the prompts; over to the left and up while a card or the command panel has that
  // corner.
  const bool card = hud::cardShowing(), panelUp = input::contextMode();
  const float tall = kOnScreen, wide = tall * kWide / kTall * float(g_winH) / float(g_winW);
  const float home = 0.985f - wide, homeY = 0.965f - tall;
  const float over_ = (card && panelUp ? 0.471f : card ? 0.688f : 0.763f) - wide, overY = 0.560f - tall;
  const float k = g_aside * g_aside * (3.f - 2.f * g_aside);
  const float up = 1.f - (1.f - g_level) * (1.f - g_level) * (1.f - g_level);
  // (Held in a hand: never quite still, and it gives a little while they blow.)
  const float push = g_started ? flow(g_c, g_t) : 0.f, unitY = tall / kTall, unitX = wide / kWide;
  const float sx = 0.8f * std::sin(float(std::fmod(now, 600.0)) * 1.3f) + 0.4f * std::sin(float(std::fmod(now, 600.0)) * 2.9f) + 1.2f * push;
  const float sy = 0.7f * std::sin(float(std::fmod(now, 600.0)) * 1.7f + 1.f) + 0.5f * push;
  Frame f;
  f.kx = unitX, f.ky = unitY;
  f.x = home + (over_ - home) * k + sx * unitX;
  f.y = homeY + (overY - homeY) * k + sy * unitY + (1.f - up) * (1.02f - homeY);
  const float a = clamp(g_level * 2.5f);
  if (g_texture < 0) // (an older ViceHook, or not ready yet: only its panel, on a plain dark plate)
    f.rect({kFace.x, kFace.y, kFace.w, kFace.h}, tone(0x121417FF, a));
  panel(f, a, now);
  if (g_texture < 0)
    return;
  drawImage(g_texture, f.x, f.y, wide, tall, a);
  f.text(logOnly("Breath alcohol tester"), kFace.x + kFace.w * 0.5f, kGlass.y + kGlass.h + 4.6f, 6.6f, tone(0xC9D2DCFF, 0.62f * a), 1);
}

void halt()
{
  if (g_job)
    g_job->stop = true;
}
} // namespace

void begin(float bac, uint64_t seed, bool weak)
{
  halt();
  if (!g_looked)
  {
    g_looked = true;
    const HMODULE hook = GetModuleHandleW(L"ViceHook.dll");
    g_make = reinterpret_cast<MakeFn>(GetProcAddress(hook, "createTextureFromPixels"));
    g_set = reinterpret_cast<SetFn>(GetProcAddress(hook, "setTexturePixels"));
  }
  window();
  g_reads = thousandths(bac);
  g_over = bac >= 0.08f;
  g_up = g_started = g_told = false;
  g_weak = weak;
  g_level = g_aside = g_t = 0.f;
  g_job = std::make_shared<Job>();
  g_job->seed = seed;
  g_job->over = g_over;
  g_job->beat = GetTickCount64();
  g_job->gain = radio::sounds ? float(radio::volume) / 100.f * 1.15f : 0.f;
  const int h = int(float(g_winH) * kOnScreen + 0.5f), w = int(float(h) * kWide / kTall + 0.5f);
  if (g_make && g_set && (g_texture < 0 || g_textureH != h))
    g_job->w = w, g_job->h = h;
  if (!launch(g_job))
    core::log("breath tester: no thread for it: no picture and no sound");
}

void show()
{
  if (g_up || !g_job)
    return;
  g_up = true;
  g_shownAt = core::now();
}

void blow(float room)
{
  if (g_started || !g_job)
    return;
  show();
  g_c = course(g_job->seed, g_weak, room);
  g_t = 0.f;
  g_started = true;
  g_job->course = g_c; // (its thread looks at it once it goes)
  g_job->beat = GetTickCount64();
  g_job->go = true;
  core::log("breath tester: %sa blow of %.1f s, the number climbs to %.3f for %.1f s and stands after %.1f s%s", g_c.weak ? "a weak one, then " : "",
            g_c.blow1 - g_c.blow0, float(g_reads) / 1000.f, g_c.count1 - g_c.count0, g_c.count1, g_job->gain > 0.f ? "" : " (sounds are off)");
}

bool started()
{
  return g_started;
}

bool read()
{
  return g_started && g_t >= g_c.count1;
}

void away()
{
  halt();
  g_up = false;
}

void tick(double now)
{
  const float dt = float(std::max(0.0, std::min(0.1, now - g_last)));
  g_last = now;
  if (!g_job)
    return;
  g_job->beat = GetTickCount64();
  picture();
  if (g_started)
    g_t += dt;
  if (read() && !g_told)
  {
    g_told = true;
    const int ms = g_job->played;
    core::log("breath tester: reads %.3f after %.1f s; heard so far: %s", float(g_reads) / 1000.f, g_t,
              ms == -2 ? "nothing, Windows gave it no sound" : ms < 0 ? "nothing" : core::fmt("%.1f s", double(ms) / 1000.0).c_str());
  }
  if (g_up && g_started && g_t > g_c.count1 + kStay)
    g_up = false; // (its last beeps are over by then)
  g_level = g_up ? std::min(1.f, g_level + dt / 0.45f) : std::max(0.f, g_level - dt / 0.32f);
  const bool aside = hud::cardShowing() || input::contextMode();
  g_aside = aside ? std::min(1.f, g_aside + dt / 0.22f) : std::max(0.f, g_aside - dt / 0.22f);
  if (g_level > 0.f && !input::screenTaken())
    draw(now);
  if (!g_up && g_level <= 0.f && (g_started || g_job->stop) && (g_job->picture.empty() || g_job->stop))
  {
    halt();
    g_job.reset();
    g_started = false;
  }
}

void clear()
{
  halt();
  g_job.reset();
  g_up = g_started = false;
  g_level = 0.f;
}
} // namespace pbt
