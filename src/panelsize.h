#pragma once

#include "main.h"

#include <vector>

// Drawing at another size: everything gets k times as big round one point (fractions of the screen) that stays where it
// is. The radar and the plate reader are drawn through it (Settings > Screen).
struct Sized
{
  float k = 1.f, ax = 0.f, ay = 0.f;
  float X(float x) const { return ax + (x - ax) * k; }
  float Y(float y) const { return ay + (y - ay) * k; }
  void rect(float x, float y, float w, float h, uint32_t c) const { drawRect(X(x), Y(y), w * k, h * k, c); }
  void text(const char* s, float x, float y, float size, uint32_t c, int align) const { drawText(s, X(x), Y(y), size * k, c, align); }
  void font(const char* s, float x, float y, float size, uint32_t c, int align, int font) const
  {
    drawTextFont(s, X(x), Y(y), size * k, c, align, font);
  }
  void poly(const float* xy, int n, uint32_t c) const
  {
    std::vector<float> p(xy, xy + n * 2);
    for (int i = 0; i < n; ++i)
      p[size_t(i) * 2] = X(p[size_t(i) * 2]), p[size_t(i) * 2 + 1] = Y(p[size_t(i) * 2 + 1]);
    drawPoly(p.data(), n, c);
  }
};
