#pragma once

// What a row of a menu can have besides its words: a small picture in front and a bar at its end (ui::Item's icon and meter).
// Only shapes and sizes, no game calls: the menu, the Bare look and the laptop each draw them with their own pen.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <vector>

namespace rowart
{
enum Icon : int
{
  kNone,
  kGun,
  kBlade,
  kClub,
  kCasing,
  kPill,
  kBox,
  kTool,
  kBag,
  kDrop,
  kCup,
  kSwab,
  kPhoto,
  kSaid,
  kAdmitted,
  kFilm,
  kBadge,
  kGauge,
  kPaper,
  kLight,
  kIcons
};

struct Pen
{
  std::function<void(const std::vector<float>& xy, uint32_t color)> poly; // convex
  std::function<void(float x1, float y1, float x2, float y2, float width, uint32_t color)> line;
};

// ASPECT: the window's height over its width. INK on BACK: what's cut out of a shape shows what's behind the row.
inline void icon(const Pen& pen, int which, float x, float y, float h, float aspect, uint32_t ink, uint32_t back)
{
  const auto poly = [&](std::initializer_list<float> uv, uint32_t c) {
    std::vector<float> p(uv);
    for (size_t i = 0; i + 1 < p.size(); i += 2)
      p[i] = x + p[i] * h * aspect, p[i + 1] = y + p[i + 1] * h;
    pen.poly(p, c);
  };
  const auto box = [&](float u0, float v0, float u1, float v1, uint32_t c) { poly({u0, v0, u1, v0, u1, v1, u0, v1}, c); };
  const auto line = [&](float u0, float v0, float u1, float v1, float w, uint32_t c) {
    pen.line(x + u0 * h * aspect, y + v0 * h, x + u1 * h * aspect, y + v1 * h, w * h, c);
  };
  const auto dot = [&](float u, float v, float r, uint32_t c) {
    std::vector<float> p;
    for (int i = 0; i < 16; ++i)
    {
      const float a = 6.2831853f * float(i) / 16.f;
      p.push_back(x + (u + std::cos(a) * r) * h * aspect);
      p.push_back(y + (v + std::sin(a) * r) * h);
    }
    pen.poly(p, c);
  };
  const auto bubble = [&] {
    box(0.06f, 0.16f, 0.94f, 0.68f, ink);
    poly({0.22f, 0.66f, 0.48f, 0.66f, 0.22f, 0.92f}, ink);
  };
  switch (which)
  {
  case kGun:
    box(0.04f, 0.24f, 0.94f, 0.46f, ink);
    poly({0.60f, 0.44f, 0.90f, 0.44f, 0.98f, 0.84f, 0.70f, 0.84f}, ink);
    line(0.36f, 0.46f, 0.40f, 0.62f, 0.07f, ink);
    line(0.38f, 0.62f, 0.64f, 0.62f, 0.07f, ink);
    break;
  case kBlade:
    poly({0.04f, 0.78f, 0.56f, 0.22f, 0.70f, 0.36f, 0.30f, 0.72f}, ink);
    line(0.58f, 0.40f, 0.72f, 0.54f, 0.08f, ink);
    line(0.68f, 0.44f, 0.94f, 0.70f, 0.16f, ink);
    break;
  case kClub:
    line(0.12f, 0.88f, 0.50f, 0.50f, 0.10f, ink);
    line(0.44f, 0.56f, 0.86f, 0.14f, 0.20f, ink);
    break;
  case kCasing:
    box(0.32f, 0.12f, 0.68f, 0.76f, ink);
    box(0.24f, 0.82f, 0.76f, 0.92f, ink);
    box(0.38f, 0.74f, 0.62f, 0.84f, ink);
    line(0.42f, 0.20f, 0.42f, 0.66f, 0.05f, back);
    break;
  case kPill:
    line(0.30f, 0.70f, 0.70f, 0.30f, 0.36f, ink);
    dot(0.30f, 0.70f, 0.18f, ink);
    dot(0.70f, 0.30f, 0.18f, ink);
    line(0.38f, 0.38f, 0.62f, 0.62f, 0.06f, back);
    break;
  case kBox:
    box(0.10f, 0.36f, 0.90f, 0.88f, ink);
    box(0.04f, 0.16f, 0.96f, 0.30f, ink);
    box(0.40f, 0.44f, 0.60f, 0.52f, back);
    break;
  case kTool:
    line(0.14f, 0.86f, 0.68f, 0.32f, 0.12f, ink);
    line(0.64f, 0.32f, 0.92f, 0.36f, 0.12f, ink);
    line(0.68f, 0.36f, 0.64f, 0.08f, 0.12f, ink);
    break;
  case kBag:
    box(0.16f, 0.10f, 0.84f, 0.92f, ink);
    box(0.24f, 0.20f, 0.76f, 0.28f, back);
    box(0.24f, 0.46f, 0.76f, 0.52f, back);
    box(0.24f, 0.62f, 0.60f, 0.68f, back);
    break;
  case kDrop:
    poly({0.50f, 0.04f, 0.76f, 0.54f, 0.24f, 0.54f}, ink);
    dot(0.50f, 0.64f, 0.29f, ink);
    break;
  case kCup:
    box(0.18f, 0.10f, 0.82f, 0.22f, ink);
    poly({0.24f, 0.28f, 0.76f, 0.28f, 0.68f, 0.94f, 0.32f, 0.94f}, ink);
    box(0.30f, 0.48f, 0.70f, 0.60f, back);
    break;
  case kSwab:
    line(0.10f, 0.90f, 0.66f, 0.34f, 0.08f, ink);
    line(0.64f, 0.36f, 0.84f, 0.16f, 0.24f, ink);
    dot(0.84f, 0.16f, 0.12f, ink);
    break;
  case kPhoto:
    box(0.06f, 0.28f, 0.94f, 0.84f, ink);
    box(0.34f, 0.16f, 0.66f, 0.30f, ink);
    dot(0.50f, 0.56f, 0.20f, back);
    dot(0.50f, 0.56f, 0.12f, ink);
    break;
  case kSaid:
    bubble();
    box(0.20f, 0.32f, 0.80f, 0.39f, back);
    box(0.20f, 0.47f, 0.60f, 0.54f, back);
    break;
  case kAdmitted:
    bubble();
    line(0.28f, 0.42f, 0.44f, 0.56f, 0.09f, back);
    line(0.43f, 0.56f, 0.72f, 0.27f, 0.09f, back);
    break;
  case kFilm:
    box(0.04f, 0.26f, 0.62f, 0.76f, ink);
    poly({0.68f, 0.48f, 0.96f, 0.28f, 0.96f, 0.74f, 0.68f, 0.56f}, ink);
    dot(0.18f, 0.40f, 0.07f, back);
    break;
  case kBadge:
    poly({0.14f, 0.12f, 0.86f, 0.12f, 0.86f, 0.58f, 0.50f, 0.94f, 0.14f, 0.58f}, ink);
    dot(0.50f, 0.44f, 0.15f, back);
    break;
  case kGauge:
    box(0.24f, 0.06f, 0.76f, 0.94f, ink);
    box(0.32f, 0.16f, 0.68f, 0.44f, back);
    dot(0.50f, 0.68f, 0.10f, back);
    break;
  case kPaper:
    poly({0.18f, 0.06f, 0.62f, 0.06f, 0.82f, 0.26f, 0.82f, 0.94f, 0.18f, 0.94f}, ink);
    box(0.28f, 0.36f, 0.72f, 0.43f, back);
    box(0.28f, 0.52f, 0.72f, 0.59f, back);
    box(0.28f, 0.68f, 0.56f, 0.75f, back);
    break;
  case kLight:
    poly({0.02f, 0.40f, 0.44f, 0.40f, 0.44f, 0.60f, 0.02f, 0.60f}, ink);
    poly({0.44f, 0.40f, 0.60f, 0.26f, 0.60f, 0.74f, 0.44f, 0.60f}, ink);
    line(0.68f, 0.50f, 0.96f, 0.50f, 0.07f, ink);
    line(0.68f, 0.34f, 0.92f, 0.18f, 0.07f, ink);
    line(0.68f, 0.66f, 0.92f, 0.82f, 0.07f, ink);
    break;
  }
}

// ---- The bar: four blocks, one for each word a case can have (evidencewords.h). ----
constexpr int kBlocks = 4;
// FILLED: 0 to 1 over all of them. WAS (when it's less): from there on it's drawn in FRESH, what has just come in.
inline void meter(const Pen& pen, float x, float y, float w, float h, float filled, uint32_t color, uint32_t track, float was = 2.f,
                  uint32_t fresh = 0)
{
  const float gap = w * 0.030f, block = (w - gap * float(kBlocks - 1)) / float(kBlocks);
  const auto bar = [&](float from, float to, float left, uint32_t c) {
    if (to - from > 0.002f)
      pen.poly({left + block * from, y, left + block * to, y, left + block * to, y + h, left + block * from, y + h}, c);
  };
  for (int i = 0; i < kBlocks; ++i)
  {
    const float left = x + (block + gap) * float(i);
    const auto in = [&](float v) { return std::max(0.f, std::min(1.f, v * float(kBlocks) - float(i))); };
    const float full = in(filled), old = std::min(full, in(was));
    bar(0.f, old, left, color);
    bar(old, full, left, fresh);
    bar(full, 1.f, left, track);
  }
}

// ---- Their room in a row (fractions of the window) ----
constexpr float kMeterW = 0.036f, kMeterH = 0.0075f, kMeterGap = 0.007f, kIconH = 0.0170f, kIconGap = 0.0055f;
inline float before(int icon, float aspect, float k = 1.f)
{
  return icon > 0 ? kIconH * k * aspect + kIconGap : 0.f;
}
inline float after(int meter)
{
  return meter >= 0 ? kMeterW + kMeterGap : 0.f;
}
} // namespace rowart
