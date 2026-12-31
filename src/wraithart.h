#pragma once

// The traffic radar and the plate reader drawn as a Wraith ARS 2X (https://github.com/WolfKnight98/wk_wars2x, Copyright (c)
// 2020-2021 WolfKnight, MIT: licenses/WraithARS2X-LICENSE.txt), part for part where its page has them, into a picture as
// many dots across as it takes on the screen. Plain drawing with no game calls (wraith.cpp does the game side), so it can
// be looked at without the game. What it is drawn from is in wraith_art.inc (tools/gen_wraith.py).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "wraithstate.h"

namespace wraithart
{
// ---- What's in wraith_art.inc ----
struct GlyphData
{
  int font;
  char letter;
  int advance, first, contours; // in thousandths of the text's size
};
#include "wraith_art.inc"

using Bytes = std::vector<uint8_t>;

inline Bytes unpack(const char* const* parts)
{
  static uint8_t s_value[128] = {};
  if (!s_value['~'])
  {
    uint8_t n = 0;
    for (int c = 33; c < 127; ++c)
      if (c != '"' && c != '\\' && c != '?' && n < 85)
        s_value[c] = n++;
    s_value['~'] = 1; // (not one of them: says the table is made)
  }
  Bytes out;
  uint32_t v = 0;
  int have = 0;
  for (; *parts; ++parts)
    for (const char* p = *parts; *p; ++p)
    {
      v = v * 85u + s_value[static_cast<unsigned char>(*p) & 127];
      if (++have == 5)
      {
        for (int k = 24; k >= 0; k -= 8)
          out.push_back(uint8_t(v >> k));
        v = 0, have = 0;
      }
    }
  if (out.size() < 4)
    return {};
  uint32_t size = 0;
  std::memcpy(&size, out.data(), 4);
  out.erase(out.begin(), out.begin() + 4);
  out.resize(std::min<size_t>(out.size(), size));
  return out;
}

// Deflate (RFC 1951), as zlib packs it.
class Inflate
{
public:
  static Bytes run(const Bytes& in)
  {
    Inflate f(in);
    return f.all() ? f.m_out : Bytes{};
  }

private:
  struct Codes
  {
    uint16_t count[16] = {}, symbol[288] = {};
  };
  explicit Inflate(const Bytes& in) : m_in(in) {}
  int bits(int n)
  {
    while (m_have < n)
    {
      if (m_at >= m_in.size())
      {
        m_bad = true;
        return 0;
      }
      m_hold |= uint32_t(m_in[m_at++]) << m_have;
      m_have += 8;
    }
    const int v = int(m_hold & ((1u << n) - 1u));
    m_hold >>= n;
    m_have -= n;
    return v;
  }
  static void build(Codes& c, const uint8_t* length, int n)
  {
    c = Codes{};
    for (int i = 0; i < n; ++i)
      ++c.count[length[i]];
    c.count[0] = 0;
    uint16_t at[16] = {};
    for (int i = 1; i < 15; ++i)
      at[i + 1] = uint16_t(at[i] + c.count[i]);
    for (int i = 0; i < n; ++i)
      if (length[i])
        c.symbol[at[length[i]]++] = uint16_t(i);
  }
  int decode(const Codes& c)
  {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16 && !m_bad; ++len)
    {
      code |= bits(1);
      const int n = c.count[len];
      if (code - n < first)
        return c.symbol[index + code - first];
      index += n;
      first = (first + n) << 1;
      code <<= 1;
    }
    m_bad = true;
    return -1;
  }
  bool all()
  {
    static const uint16_t kLen[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t kLenMore[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t kDist[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                     1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t kDistMore[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    for (bool last = false; !last && !m_bad;)
    {
      last = bits(1) != 0;
      const int type = bits(2);
      uint8_t length[320] = {};
      Codes lit, dist;
      if (type == 0)
      {
        m_hold = 0, m_have = 0;
        const int n = bits(16);
        bits(16);
        for (int i = 0; i < n && !m_bad; ++i)
          m_out.push_back(uint8_t(bits(8)));
        continue;
      }
      if (type == 3)
        return false;
      if (type == 1)
      {
        for (int i = 0; i < 288; ++i)
          length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        build(lit, length, 288);
        std::fill(length, length + 30, uint8_t(5));
        build(dist, length, 30);
      }
      else
      {
        static const uint8_t kOrder[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int nl = bits(5) + 257, nd = bits(5) + 1, nc = bits(4) + 4;
        for (int i = 0; i < nc; ++i)
          length[kOrder[i]] = uint8_t(bits(3));
        Codes how;
        build(how, length, 19);
        std::fill(length, length + 320, uint8_t(0));
        for (int i = 0; i < nl + nd && !m_bad;)
        {
          const int s = decode(how);
          if (s < 0)
            return false;
          if (s < 16)
          {
            length[i++] = uint8_t(s);
            continue;
          }
          const uint8_t same = s == 16 && i ? length[i - 1] : uint8_t(0);
          for (int n = s == 16 ? 3 + bits(2) : s == 17 ? 3 + bits(3) : 11 + bits(7); n > 0 && i < 320; --n)
            length[i++] = same;
        }
        build(lit, length, nl);
        build(dist, length + nl, nd);
      }
      while (!m_bad)
      {
        const int s = decode(lit);
        if (s < 0)
          return false;
        if (s == 256)
          break;
        if (s < 256)
        {
          m_out.push_back(uint8_t(s));
          continue;
        }
        if (s > 285)
          return false;
        const int len = kLen[s - 257] + bits(kLenMore[s - 257]), d = decode(dist);
        if (d < 0 || d > 29)
          return false;
        const size_t back = size_t(kDist[d] + bits(kDistMore[d]));
        if (back > m_out.size())
          return false;
        for (int i = 0; i < len; ++i)
          m_out.push_back(m_out[m_out.size() - back]);
      }
    }
    return !m_bad;
  }
  const Bytes& m_in;
  Bytes m_out;
  size_t m_at = 0;
  uint32_t m_hold = 0;
  int m_have = 0;
  bool m_bad = false;
};

struct Color
{
  float r = 0, g = 0, b = 0, a = 1; // 0..255, a 0..1
};

struct Picture
{
  int w = 0, h = 0;
  std::vector<Color> px;
};

inline Picture picture(const char* const* parts)
{
  const Bytes d = Inflate::run(unpack(parts));
  Picture p;
  if (d.size() < 5)
    return p;
  const int w = d[0] | d[1] << 8, h = d[2] | d[3] << 8;
  const bool frame = d[4] != 0;
  const size_t n = size_t(w) * size_t(h), tint = frame ? 0 : size_t(h) * 3;
  if (d.size() < 5 + tint + n * (frame ? 2 : 1))
    return p;
  p.w = w, p.h = h;
  p.px.resize(n);
  const uint8_t* light = d.data() + 5 + tint;
  const uint8_t* alpha = light + n;
  for (int y = 0; y < h; ++y)
  {
    uint8_t v = 0, a = 0;
    for (int x = 0; x < w; ++x)
    {
      const size_t i = size_t(y) * size_t(w) + size_t(x);
      v = uint8_t(v + light[i]);
      Color& c = p.px[i];
      c.r = c.g = c.b = float(v) * 2.f;
      if (frame)
      {
        a = uint8_t(a + alpha[i]);
        c.a = float(a) / 255.f;
      }
      else
      {
        const uint8_t* t = d.data() + 5 + y * 3;
        c.r += (float(t[0]) - 128.f) / 8.f, c.g += (float(t[1]) - 128.f) / 8.f, c.b += (float(t[2]) - 128.f) / 8.f;
      }
    }
  }
  return p;
}

// A sound at 22050 a second, from IMA ADPCM.
inline std::vector<int16_t> sound(const char* const* parts)
{
  static const int kStep[] = {7,    8,    9,    10,   11,   12,   13,   14,    16,    17,    19,    21,    23,    25,    28,    31,    34,   37,
                              41,   45,   50,   55,   60,   66,   73,   80,    88,    97,    107,   118,   130,   143,   157,   173,   190,  209,
                              230,  253,  279,  307,  337,  371,  408,  449,   494,   544,   598,   658,   724,   796,   876,   963,   1060, 1166,
                              1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894, 6484,
                              7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
  static const int kShift[] = {-1, -1, -1, -1, 2, 4, 6, 8};
  const Bytes d = unpack(parts);
  std::vector<int16_t> out;
  if (d.size() < 4)
    return out;
  uint32_t n = 0;
  std::memcpy(&n, d.data(), 4);
  n = std::min<uint32_t>(n, uint32_t(d.size() - 4) * 2);
  out.reserve(n);
  int at = 0, index = 0;
  for (uint32_t i = 0; i < n; ++i)
  {
    const int code = (d[4 + i / 2] >> (i & 1 ? 4 : 0)) & 15, step = kStep[index];
    int delta = step >> 3;
    delta += code & 4 ? step : 0;
    delta += code & 2 ? step >> 1 : 0;
    delta += code & 1 ? step >> 2 : 0;
    at = std::max(-32768, std::min(32767, code & 8 ? at - delta : at + delta));
    index = std::max(0, std::min(88, index + kShift[code & 7]));
    out.push_back(int16_t(at));
  }
  return out;
}

// ---- Drawing ----
struct Canvas // blue, green, red, alpha, the colours times the alpha: as ViceHook takes a picture
{
  int w = 0, h = 0;
  std::vector<uint32_t> px;
  void size(int nw, int nh)
  {
    w = nw, h = nh;
    px.assign(size_t(nw) * size_t(nh), 0u);
  }
  void dot(int x, int y, const Color& c, float cover)
  {
    const float a = c.a * cover;
    if (a <= 0.002f || x < 0 || y < 0 || x >= w || y >= h)
      return;
    uint32_t& p = px[size_t(y) * size_t(w) + size_t(x)];
    const float k = 1.f - a;
    const auto mix = [&](int shift, float v) { return uint32_t(std::min(255.f, float((p >> shift) & 255u) * k + v * a + 0.5f)) << shift; };
    p = mix(24, 255.f) | mix(16, c.r) | mix(8, c.g) | mix(0, c.b);
  }
};

struct Point
{
  float x = 0, y = 0;
};
using Shape = std::vector<std::vector<Point>>; // closed outlines, in the canvas's dots

// How much of each dot a shape covers.
struct Mask
{
  int x = 0, y = 0, w = 0, h = 0;
  std::vector<float> a;
  float at(int px, int py) const
  {
    return px < x || py < y || px >= x + w || py >= y + h ? 0.f : a[size_t(py - y) * size_t(w) + size_t(px - x)];
  }
};

inline Mask cover(const Shape& s, int room = 0)
{
  Mask m;
  float l = 1e9f, t = 1e9f, r = -1e9f, b = -1e9f;
  for (const auto& c : s)
    for (const Point& p : c)
      l = std::min(l, p.x), t = std::min(t, p.y), r = std::max(r, p.x), b = std::max(b, p.y);
  if (l > r)
    return m;
  m.x = int(std::floor(l)) - 1 - room, m.y = int(std::floor(t)) - 1 - room;
  m.w = int(std::ceil(r)) + 3 + room - m.x, m.h = int(std::ceil(b)) + 2 + room - m.y;
  std::vector<float> acc(size_t(m.w) * size_t(m.h) + 2, 0.f);
  // Each edge adds what it covers to the right of it, exactly.
  for (const auto& c : s)
    for (size_t i = 0; i < c.size(); ++i)
    {
      Point p = c[i], q = c[(i + 1) % c.size()];
      if (p.y == q.y)
        continue;
      float dir = 1.f;
      if (p.y > q.y)
        std::swap(p, q), dir = -1.f;
      p.x -= float(m.x), q.x -= float(m.x), p.y -= float(m.y), q.y -= float(m.y);
      const float slope = (q.x - p.x) / (q.y - p.y);
      float x = p.x;
      for (int y = int(p.y); y < std::min(m.h, int(std::ceil(q.y))); ++y)
      {
        float* row = acc.data() + size_t(y) * size_t(m.w);
        const float dy = std::min(float(y + 1), q.y) - std::max(float(y), p.y), next = x + slope * dy, d = dy * dir;
        const float x0 = std::min(x, next), x1 = std::max(x, next), f0 = std::floor(x0);
        const int i0 = int(f0), i1 = int(std::ceil(x1));
        if (i1 <= i0 + 1)
        {
          const float mid = 0.5f * (x + next) - f0;
          row[i0] += d - d * mid;
          row[i0 + 1] += d * mid;
        }
        else
        {
          const float k = 1.f / (x1 - x0), in = x0 - f0, a0 = 0.5f * k * (1.f - in) * (1.f - in), out = x1 - float(i1) + 1.f,
                      am = 0.5f * k * out * out;
          row[i0] += d * a0;
          if (i1 == i0 + 2)
            row[i0 + 1] += d * (1.f - a0 - am);
          else
          {
            const float a1 = k * (1.5f - in);
            row[i0 + 1] += d * (a1 - a0);
            for (int xi = i0 + 2; xi < i1 - 1; ++xi)
              row[xi] += d * k;
            row[i1 - 1] += d * (1.f - (a1 + float(i1 - i0 - 3) * k) - am);
          }
          row[i1] += d * am;
        }
        x = next;
      }
    }
  m.a.resize(size_t(m.w) * size_t(m.h));
  for (int y = 0; y < m.h; ++y)
  {
    float sum = 0.f;
    for (int x = 0; x < m.w; ++x)
    {
      const size_t i = size_t(y) * size_t(m.w) + size_t(x);
      sum += acc[i];
      m.a[i] = std::min(1.f, std::fabs(sum));
    }
  }
  return m;
}

// Softens it, as a page's shadow of that radius does (half the radius is the bell curve's width).
inline void blur(Mask& m, float radius)
{
  const float sigma = std::max(0.05f, radius * 0.5f);
  const int r = std::max(1, int(std::ceil(sigma * 2.6f)));
  std::vector<float> k(size_t(r) + 1), tmp(m.a.size());
  float sum = 0.f;
  for (int i = 0; i <= r; ++i)
    k[size_t(i)] = std::exp(-0.5f * float(i * i) / (sigma * sigma)), sum += i ? 2.f * k[size_t(i)] : k[0];
  for (float& v : k)
    v /= sum;
  const auto pass = [&](const std::vector<float>& in, std::vector<float>& out, int n, int lines, size_t step, size_t line) {
    for (int l = 0; l < lines; ++l)
      for (int i = 0; i < n; ++i)
      {
        const size_t at = size_t(l) * line + size_t(i) * step;
        float v = in[at] * k[0];
        for (int j = 1; j <= r; ++j)
        {
          if (i >= j)
            v += in[at - size_t(j) * step] * k[size_t(j)];
          if (i + j < n)
            v += in[at + size_t(j) * step] * k[size_t(j)];
        }
        out[at] = v;
      }
  };
  pass(m.a, tmp, m.w, m.h, 1, size_t(m.w));
  pass(tmp, m.a, m.h, m.w, size_t(m.w), 1);
}

inline void paint(Canvas& c, const Mask& m, const Color& ink, float opacity = 1.f)
{
  for (int y = 0; y < m.h; ++y)
    for (int x = 0; x < m.w; ++x)
      if (const float v = m.a[size_t(y) * size_t(m.w) + size_t(x)] * opacity; v > 0.f)
        c.dot(m.x + x, m.y + y, ink, v);
}

// A picture laid over x, y, w, h (in dots), inside a shape if there is one.
inline void lay(Canvas& c, const Picture& p, float x, float y, float w, float h, const Mask* inside = nullptr)
{
  if (!p.w || w <= 0.f || h <= 0.f)
    return;
  struct Part
  {
    int first = 0;
    std::vector<float> k;
    float edge = 1.f;
  };
  const auto parts = [](float at, float size, int from, int to, int n) {
    std::vector<Part> out;
    const float step = float(n) / size;
    for (int i = from; i < to; ++i)
    {
      Part part;
      const float l = std::max(float(i), at), r = std::min(float(i + 1), at + size);
      part.edge = std::max(0.f, r - l);
      float a = (l - at) * step, b = (r - at) * step;
      if (step < 1.f) // bigger than it is: between its dots
      {
        const float mid = (a + b) * 0.5f - 0.5f;
        const int i0 = int(std::floor(mid));
        const float f = mid - float(i0);
        part.first = std::max(0, std::min(n - 1, i0));
        part.k = {i0 < 0 || i0 >= n - 1 ? 1.f : 1.f - f};
        if (i0 >= 0 && i0 < n - 1)
          part.k.push_back(f);
      }
      else
      {
        a = std::max(0.f, a), b = std::max(a + 1e-4f, std::min(float(n), b));
        part.first = std::min(n - 1, int(a));
        for (int s = part.first; s < n && float(s) < b - 1e-5f; ++s)
          part.k.push_back((std::min(float(s + 1), b) - std::max(float(s), a)) / (b - a));
        if (part.k.empty())
          part.k = {1.f};
      }
      out.push_back(part);
    }
    return out;
  };
  const int x0 = std::max(0, int(std::floor(x))), x1 = std::min(c.w, int(std::ceil(x + w))), y0 = std::max(0, int(std::floor(y))),
            y1 = std::min(c.h, int(std::ceil(y + h)));
  const std::vector<Part> xs = parts(x, w, x0, x1, p.w), ys = parts(y, h, y0, y1, p.h);
  for (int py = y0; py < y1; ++py)
    for (int px = x0; px < x1; ++px)
    {
      const Part &u = xs[size_t(px - x0)], &v = ys[size_t(py - y0)];
      const float in = u.edge * v.edge * (inside ? inside->at(px, py) : 1.f);
      if (in <= 0.f)
        continue;
      Color sum{0, 0, 0, 0};
      for (size_t j = 0; j < v.k.size(); ++j)
        for (size_t i = 0; i < u.k.size(); ++i)
        {
          const Color& q = p.px[(size_t(v.first) + j) * size_t(p.w) + size_t(u.first) + i];
          const float k = u.k[i] * v.k[j] * q.a;
          sum.r += q.r * k, sum.g += q.g * k, sum.b += q.b * k, sum.a += k;
        }
      if (sum.a > 0.f)
        c.dot(px, py, {sum.r / sum.a, sum.g / sum.a, sum.b / sum.a, sum.a}, in);
    }
}

// ---- Letters ----
enum Font
{
  Label,   // Heebo Bold
  Segments, // Segment7
  Plate    // Barlow Condensed
};

inline const GlyphData* glyph(Font f, char ch)
{
  for (const GlyphData& g : kGlyphs)
    if (g.font == int(f) && g.letter == ch)
      return &g;
  return nullptr;
}

// Adds a letter: its left end and the line it stands on, its size (all in dots), how far it leans and how wide it is.
inline void letter(Shape& s, Font f, char ch, float x, float base, float size, float lean = 0.f, float wide = 1.f)
{
  const GlyphData* g = glyph(f, ch);
  if (!g)
    return;
  const short* p = kOutlines + g->first;
  const float k = size / 1000.f;
  for (int c = 0; c < g->contours; ++c)
  {
    const int n = *p++;
    std::vector<Point> line;
    line.reserve(size_t(n));
    for (int i = 0; i < n; ++i, p += 2)
      line.push_back({x + (float(p[0]) + lean * float(p[1])) * k * wide, base - float(p[1]) * k});
    s.push_back(std::move(line));
  }
}

inline float width(Font f, const std::string& t, float size)
{
  float w = 0.f;
  for (char c : t)
  {
    const GlyphData* g = glyph(f, c);
    w += float(g ? g->advance : 260) * size / 1000.f;
  }
  return w;
}

inline Shape box(float x, float y, float w, float h, float r = 0.f)
{
  std::vector<Point> p;
  if (r <= 0.f)
    p = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
  else
    for (int c = 0; c < 4; ++c)
      for (int i = 0; i <= 8; ++i)
      {
        const float a = (float(c) + float(i) / 8.f) * 1.5707963f - 3.1415927f;
        p.push_back({(c == 1 || c == 2 ? x + w - r : x + r) + std::cos(a) * r, (c >= 2 ? y + h - r : y + r) + std::sin(a) * r});
      }
  return {p};
}

inline Shape polygon(std::initializer_list<Point> p, float x, float y, float s)
{
  std::vector<Point> out;
  for (const Point& q : p)
    out.push_back({(x + q.x) * s, (y + q.y) * s});
  return {out};
}

inline float bell(float x)
{
  return 0.5f * (1.f + std::erf(x * 0.70710678f));
}

// The page's shade along a panel's top: inset 0 20px 20px -15px, black at 40 %.
inline void topShade(Canvas& c, float x, float y, float w, float h, float s, const Mask* inside = nullptr)
{
  const int x0 = std::max(0, int(x * s)), x1 = std::min(c.w, int(std::ceil((x + w) * s)));
  std::vector<float> across;
  for (int px = x0; px < x1; ++px)
  {
    const float u = (float(px) + 0.5f) / s - x;
    across.push_back(u < 0.f || u > w ? -1.f : bell((u + 15.f) / 10.f) - bell((u - w - 15.f) / 10.f));
  }
  for (int py = std::max(0, int(y * s)); py < std::min(c.h, int(std::ceil((y + h) * s))); ++py)
  {
    const float v = (float(py) + 0.5f) / s - y;
    if (v < 0.f || v > h)
      continue;
    const float down = bell((v - 5.f) / 10.f) - bell((v - h - 35.f) / 10.f);
    for (int px = x0; px < x1; ++px)
      if (const float a = across[size_t(px - x0)]; a >= 0.f)
        c.dot(px, py, {0, 0, 0, 0.4f * (1.f - a * down)}, inside ? inside->at(px, py) : 1.f);
  }
}

// A part that's lit or not, ready to lay on: its glow, then itself.
struct Stamp
{
  int x = 0, y = 0;
  Canvas c;
};

inline Stamp stamp(const Shape& s, const Color& ink, const Color& glow = {0, 0, 0, 0}, float radius = 0.f)
{
  Stamp out;
  const int room = glow.a > 0.f ? int(std::ceil(radius * 1.4f)) : 0;
  const Mask m = cover(s, room);
  if (m.a.empty())
    return out;
  out.x = m.x, out.y = m.y;
  out.c.size(m.w, m.h);
  const auto on = [&](Mask k, const Color& c) {
    k.x = k.y = 0;
    paint(out.c, k, c);
  };
  if (room)
  {
    Mask soft = m;
    blur(soft, radius);
    on(soft, glow);
  }
  on(m, ink);
  return out;
}

inline void lay(Canvas& c, const Stamp& s, float opacity = 1.f)
{
  const uint32_t many = uint32_t(std::max(0.f, std::min(1.f, opacity)) * 256.f + 0.5f);
  for (int y = std::max(0, -s.y); y < s.c.h && s.y + y < c.h; ++y)
    for (int x = std::max(0, -s.x); x < s.c.w && s.x + x < c.w; ++x)
    {
      const uint32_t q = s.c.px[size_t(y) * size_t(s.c.w) + size_t(x)];
      const uint32_t a = ((q >> 24) * many) >> 8;
      if (!a)
        continue;
      uint32_t& p = c.px[size_t(s.y + y) * size_t(c.w) + size_t(s.x + x)];
      uint32_t r = 0;
      for (int k = 0; k < 32; k += 8)
        r |= std::min<uint32_t>(255u, ((((q >> k) & 255u) * many) >> 8) + (((p >> k) & 255u) * (255u - a) + 127u) / 255u) << k;
      p = r;
    }
}

// ---- The radar ----
constexpr float kRadarW = 715.f, kRadarH = 230.f;
constexpr Color kLit{242, 70, 24, 1}, kLitGlow{235, 62, 15, 0.5f}, kUnlit{0, 0, 0, 1}, kWhite{255, 255, 255, 1};

// Both are made in steps of a few thousandths of a second (a frame each): begin(), then more() until it says it's done.
class RadarPicture
{
public:
  // `wide` dots across; the height follows.
  void begin(int wide)
  {
    s = float(wide) / kRadarW;
    m_step = 0;
    m_stamps.clear();
    m_base.size(wide, int(std::ceil(kRadarH * s - 0.01f)));
  }
  bool ready() const { return m_step == 5; }
  bool more()
  {
    Canvas& c = m_base;
    switch (m_step)
    {
    case 0: m_part = picture(kFrame); break;
    case 1:
      lay(c, m_part, 0, 0, kRadarW * s, kRadarH * s);
      paint(c, cover(polygon({{20, 2}, {665, 2}, {682, 63}, {682, 147}, {665, 208}, {20, 208}, {3, 147}, {3, 63}}, 15, 10, s)), {20, 22, 18, 1});
      break;
    case 2: m_part = picture(kBack); break;
    case 3:
      lay(c, m_part, 40 * s, 15 * s, 635 * s, 200 * s);
      m_part = Picture{};
      break;
    case 4: rest(); break;
    default: return true;
    }
    return ++m_step == 5;
  }
  void draw(const Radar& r, Canvas& out)
  {
    out = m_base;
    for (int side = 0; side < 2; ++side)
    {
      const Antenna& a = r.antenna[side];
      const float down = float(side) * 100.f, fastDown = float(side) * 85.f;
      word(out, 0 + side, "SAME", 42.5f + down, {92.234f, 100.25f, 109.031f, 120.422f}, a.same);
      word(out, 2 + side, "OPP", 69.f + down, {97.094f, 106.063f, 114.469f}, a.opposite);
      word(out, 4 + side, "XMIT", 95.5f + down, {94.203f, 102.469f, 113.859f, 117.688f}, a.xmit);
      word(out, 6 + side, "FAST", 60.5f + fastDown, {329.609f, 335.469f, 344.25f, 352.281f}, a.fastLit);
      word(out, 8 + side, "LOCK", 92.75f + fastDown, {328.813f, 335.406f, 344.375f, 352.906f}, a.lockLit);
      // Up is away from you in front and closing in behind.
      const auto lit = [&](int way, bool up) { return way == 3 || way == ((up == (side == 0)) ? 2 : 1); };
      arrow(out, 0 + side, 297, 41.609f + down, true, lit(a.way, true));
      arrow(out, 2 + side, 297, 73.f + down, false, lit(a.way, false));
      const float fast = side == 0 ? 48.609f : 134.609f;
      arrow(out, 4 + side, 517, fast, true, lit(a.fastWay, true));
      arrow(out, 6 + side, 517, fast + 31.391f, false, lit(a.fastWay, false));
      digits(out, side, a.strong);
      digits(out, 2 + side, a.fast);
    }
    digits(out, 4, r.patrol);
  }

  float s = 0.f; // dots to one of the page's

private:
  void rest()
  {
    Canvas& c = m_base;
    topShade(c, 40, 15, 635, 200, s);
    // PWR
    {
      Mask m = cover(box(40 * s, 92.5f * s, 45 * s, 45 * s, 10 * s), int(std::ceil(5 * s)));
      Mask soft = m;
      blur(soft, 3 * s);
      for (size_t i = 0; i < soft.a.size(); ++i)
        soft.a[i] *= 1.f - m.a[i];
      paint(c, soft, {80, 80, 80, 1});
      for (int y = 0; y < m.h; ++y)
      {
        const float t = std::max(0.f, std::min(1.f, ((float(m.y + y) + 0.5f) / s - 92.5f) / 45.f));
        // (colours mix the way a page mixes them: by their alpha too)
        Color ink;
        if (t < 0.1f)
        {
          const float k = t / 0.1f, a = 0.8f + 0.2f * k;
          const auto mix = [&](float from, float to) { return (from * 0.8f * (1.f - k) + to * k) / a; };
          ink = {mix(230, 40), mix(230, 168), mix(230, 40), a};
        }
        else
        {
          const float k = (t - 0.1f) / 0.9f;
          ink = {40.f * (1.f - k), 168.f + (134.f - 168.f) * k, 40.f * (1.f - k), 1};
        }
        for (int x = 0; x < m.w; ++x)
          c.dot(m.x + x, m.y + y, ink, m.a[size_t(y) * size_t(m.w) + size_t(x)]);
      }
      fixed("PWR", 14, 119.f, {47.359f, 56.406f, 68.641f}, {34, 34, 34, 1});
    }
    fixed("FRONT ANTENNA", 15, 33.5f, {296.813f, 305.016f, 314.656f, 325.016f, 335.594f, 344.672f, 348.406f, 358.531f, 369.109f, 378.453f, 386.875f, 397.469f, 408.047f}, kWhite);
    fixed("REAR ANTENNA", 15, 205.5f, {301.828f, 311.453f, 319.875f, 330.016f, 339.641f, 343.375f, 353.5f, 364.094f, 373.422f, 381.859f, 392.438f, 403.016f}, kWhite);
    fixed("PATROL SPEED", 13, 165.5f, {562.313f, 569.656f, 577.625f, 585.703f, 594.063f, 603.031f, 609.922f, 613.156f, 621.188f, 629.594f, 636.906f, 644.203f}, kWhite);
    fixed("Wraith", 24, 53.5f, {572.313f, 592.984f, 601.766f, 614.609f, 621.047f, 629.188f}, kWhite, 0.25f);
    fixed("ARS 2X", 18, 71.5f, {576.922f, 589.063f, 600.625f, 611.75f, 616.234f, 626.578f}, kWhite, 0.25f);
    for (const Window& w : kWindows)
    {
      paint(c, cover(box(w.x * s, w.y * s, w.w * s, w.h * s)), kUnlit);
      paint(c, cover(box((w.x + 2) * s, (w.y + 2) * s, (w.w - 4) * s, (w.h - 4) * s)), w.back);
      Shape ghost;
      for (int i = 0; i < 3; ++i)
        letter(ghost, Segments, '8', (w.digits + float(i) * w.pitch) * s, w.base * s, w.size * s);
      paint(c, cover(ghost), w.ghost);
    }
    // The two ends of the panel lie over its edges.
    const Mask left = cover(polygon({{0, 60}, {16, 0}, {20, 0}, {20, 200}, {16, 200}, {0, 140}}, 21, 15, s)),
               right = cover(polygon({{0, 0}, {4, 0}, {20, 60}, {20, 140}, {4, 200}, {0, 200}}, 674, 15, s));
    lay(c, picture(kBackLeft), 21 * s, 15 * s, 20 * s, 200 * s, &left);
    topShade(c, 21, 15, 20, 200, s, &left);
    lay(c, picture(kBackRight), 674 * s, 15 * s, 20 * s, 200 * s, &right);
    topShade(c, 674, 15, 20, 200, s, &right);
  }
  struct Window
  {
    float x, y, w, h, size, digits, pitch, base;
    Color back, ghost, ink, glow;
  };
  static constexpr Window kWindows[5] = {
      {135, 30, 150, 70, 70, 139.141f, 50.945f, 93, {61, 18, 0, 1}, {90, 35, 1, 1}, {252, 113, 1, 1}, {252, 114, 1, 0.65f}},
      {135, 130, 150, 70, 70, 139.141f, 50.945f, 193, {61, 18, 0, 1}, {90, 35, 1, 1}, {252, 113, 1, 1}, {252, 114, 1, 0.65f}},
      {370, 42, 135, 60, 60, 375.688f, 45.094f, 95, {50, 0, 0, 1}, {70, 0, 0, 1}, {243, 12, 10, 1}, {243, 14, 10, 0.65f}},
      {370, 128, 135, 60, 60, 375.688f, 45.094f, 181, {50, 0, 0, 1}, {70, 0, 0, 1}, {243, 12, 10, 1}, {243, 14, 10, 0.65f}},
      {540, 84.984f, 135, 60, 60, 545.688f, 45.094f, 137.984f, {0, 57, 35, 1}, {0, 91, 68, 1}, {15, 244, 57, 1}, {15, 244, 57, 0.65f}},
  };
  Shape line(const char* t, float size, float base, std::initializer_list<float> xs, float lean = 0.f) const
  {
    Shape shape;
    for (float x : xs)
      letter(shape, Label, *t++, x * s, base * s, size * s, lean);
    return shape;
  }
  void fixed(const char* t, float size, float base, std::initializer_list<float> xs, const Color& ink, float lean = 0.f)
  {
    paint(m_base, cover(line(t, size, base, xs, lean)), ink);
  }
  template <typename Make> const Stamp& kept(int key, Make make)
  {
    const auto it = m_stamps.find(key);
    return it != m_stamps.end() ? it->second : m_stamps.emplace(key, make()).first->second;
  }
  void word(Canvas& out, int which, const char* t, float base, std::initializer_list<float> xs, bool on)
  {
    lay(out, kept(1000 + which * 2 + (on ? 1 : 0), [&] { return stamp(line(t, 13, base, xs), on ? kLit : kUnlit, on ? kLitGlow : Color{0, 0, 0, 0}, 6 * s); }));
  }
  void arrow(Canvas& out, int which, float x, float y, bool up, bool on)
  {
    lay(out, kept(2000 + which * 2 + (on ? 1 : 0), [&] {
          constexpr float w = 11.f, h = 15.4f;
          Shape p = polygon({{w * 0.5f, 0}, {w, h * 0.55f}, {w * 0.65f, h * 0.55f}, {w * 0.65f, h}, {w * 0.35f, h}, {w * 0.35f, h * 0.55f}, {0, h * 0.55f}}, x, y, s);
          if (!up)
            for (Point& q : p[0])
              q = {(2.f * x + w) * s - q.x, (2.f * y + h) * s - q.y};
          return stamp(p, on ? kLit : kUnlit);
        }));
  }
  void digits(Canvas& out, int window, const char* t)
  {
    const Window& w = kWindows[window];
    for (int i = 0; i < 3 && t[i]; ++i)
      if (t[i] != ' ')
        lay(out, kept(window * 3 + i + (t[i] << 16), [&] {
              Shape p;
              letter(p, Segments, t[i], (w.digits + float(i) * w.pitch) * s, w.base * s, w.size * s);
              return stamp(p, w.ink, w.glow, 8 * s);
            }));
  }
  int m_step = -1;
  Picture m_part;
  Canvas m_base;
  std::map<int, Stamp> m_stamps;
};

// ---- The plate reader ----
class ReaderPicture
{
public:
  void begin(int wide)
  {
    s = float(wide) / kReaderW;
    m_step = 0;
    m_text[0] = m_text[1] = "\n";
    m_base.size(wide, int(std::ceil(kReaderH * s - 0.01f)));
  }
  bool ready() const { return m_step == 4; }
  bool more()
  {
    Canvas& c = m_base;
    switch (m_step)
    {
    case 0: m_part = picture(kReaderFrame); break;
    case 1:
      lay(c, m_part, 0, 0, kReaderW * s, kReaderH * s);
      paint(c, cover(box(17.5f * s, 12.5f * s, 465 * s, 175 * s, 5 * s)), {20, 22, 18, 1});
      break;
    case 2: m_part = picture(kReaderBack); break;
    case 3:
      lay(c, m_part, 20 * s, 15 * s, 460 * s, 170 * s);
      m_part = Picture{};
      topShade(c, 20, 15, 460, 170, s);
      middle(c, "FRONT", 135, 35.7f, 18, kWhite);
      middle(c, "REAR", 365, 35.7f, 18, kWhite);
      blank();
      break;
    default: return true;
    }
    return ++m_step == 4;
  }

  void draw(const Reader& r, Canvas& out)
  {
    out = m_base;
    for (int side = 0; side < 2; ++side)
    {
      const Camera& a = r.camera[side];
      if (!a.art)
      {
        plate(side, a);
        lay(out, m_plate[side], float(a.shown) / 10.f);
      }
      const float x = side == 0 ? 135.f : 365.f;
      if (a.lit)
        middle(out, a.word, x, 175.5f, 18, kLit, &kLitGlow);
      else
        middle(out, a.word, x, 175.5f, 18, kUnlit);
    }
  }

  float s = 0.f;

private:
  static constexpr float kW = kPlateW, kH = kPlateH;
  static constexpr Color kGreen{11, 79, 51, 1}, kSun{240, 138, 36, 1};

  // Stamps what's on it, when that's something else than before.
  void plate(int side, const Camera& a)
  {
    const std::string all = a.plate + "|" + a.month + a.year + (a.expired ? "!" : "");
    if (m_text[side] != all)
    {
      m_text[side] = all;
      m_plate[side] = m_blank;
      m_plate[side].x = int(kPlateX[side] * s + 0.5f);
      m_plate[side].y = int(kPlateY * s + 0.5f);
      letters(m_plate[side].c, a.plate);
      if (!a.plate.empty())
        stickers(m_plate[side].c, a);
    }
  }

  void middle(Canvas& c, const std::string& t, float x, float base, float size, const Color& ink, const Color* glow = nullptr) const
  {
    float at = x - width(Label, t, size) * 0.5f;
    Shape p;
    for (char ch : t)
    {
      letter(p, Label, ch, at * s, base * s, size * s);
      at += width(Label, std::string(1, ch), size);
    }
    if (p.empty())
      return;
    lay(c, stamp(p, ink, glow ? *glow : Color{0, 0, 0, 0}, 6 * s));
  }
  // A Leonida plate with nothing stamped on it yet: a raised rim, the state's name, two bolt holes, the stickers.
  void blank()
  {
    m_blank = Stamp{};
    Canvas& c = m_blank.c;
    c.size(int(std::ceil(kW * s)), int(std::ceil(kH * s)));
    paint(c, cover(box(0, 0, kW * s, kH * s, 9 * s)), {186, 190, 194, 1});
    paint(c, cover(box(1.2f * s, 1.2f * s, (kW - 2.4f) * s, (kH - 2.4f) * s, 8 * s)), {236, 237, 235, 1});
    paint(c, cover(box(3.6f * s, 3.6f * s, (kW - 7.2f) * s, (kH - 7.2f) * s, 6.2f * s)), {176, 179, 182, 1});
    paint(c, cover(box(4.6f * s, 4.8f * s, (kW - 9.2f) * s, (kH - 9.4f) * s, 5.6f * s)), {226, 227, 225, 1});
    for (float x : {43.5f, kW - 43.5f})
    {
      paint(c, cover(box((x - 3.f) * s, (91.3f - 3.f) * s, 6 * s, 6 * s, 3 * s)), {250, 250, 250, 1});
      paint(c, cover(box((x - 2.3f) * s, (91.3f - 2.5f) * s, 4.6f * s, 4.6f * s, 2.3f * s)), {40, 44, 48, 1});
    }
    small(c, "LEONIDA", kW * 0.5f, 26.5f, 20.f, kGreen, 2.2f);
  }
  // Month and year, top left and top right: red when they've run out.
  void stickers(Canvas& c, const Camera& a) const
  {
    const Color ink = a.expired ? Color{200, 52, 43, 1} : !a.year.empty() && (a.year.back() - '0') % 2 ? Color{47, 111, 214, 1} : Color{47, 160, 90, 1};
    paint(c, cover(box(10 * s, 9 * s, 26 * s, 15 * s, 1.5f * s)), ink);
    small(c, a.month, 23, 20.6f, 11.5f, kWhite, 0.2f);
    paint(c, cover(box((kW - 36) * s, 9 * s, 26 * s, 15 * s, 1.5f * s)), ink);
    small(c, a.year, kW - 23, 20.6f, 11.5f, kWhite, 0.2f);
  }
  void small(Canvas& c, const std::string& t, float x, float base, float size, const Color& ink, float apart) const
  {
    float at = x - (width(Plate, t, size) + apart * float(t.size() - 1)) * 0.5f;
    Shape p;
    for (char ch : t)
    {
      letter(p, Plate, ch, at * s, base * s, size * s);
      at += width(Plate, std::string(1, ch), size) + apart;
    }
    paint(c, cover(p), ink);
  }
  // The characters, raised out of the plate, with the sun between the halves where the plate has a gap.
  void letters(Canvas& c, const std::string& t) const
  {
    if (t.empty())
      return;
    constexpr float size = 63.f, base = 84.5f, gap = 25.f;
    float wide = 0.86f, total = 0.f;
    const auto measure = [&] {
      total = 0.f;
      for (char ch : t)
        total += ch == ' ' ? gap : width(Plate, std::string(1, ch), size) * wide;
    };
    measure();
    if (total > kW - 20.f)
    {
      wide *= (kW - 20.f - gap) / std::max(1.f, total - gap);
      measure();
    }
    float at = (kW - total) * 0.5f;
    Shape high, low, ink, sun;
    int gaps = 0;
    for (char ch : t)
    {
      if (ch == ' ')
      {
        if (!gaps++)
        {
          const float r = 6.6f, y = base - 22.f;
          sun = box((at + gap * 0.5f - r) * s, (y - r) * s, r * 2 * s, r * 2 * s, r * s);
        }
        at += gap;
        continue;
      }
      letter(high, Plate, ch, (at - 1.1f) * s, (base - 1.1f) * s, size * s, 0.f, wide);
      letter(low, Plate, ch, (at + 1.1f) * s, (base + 1.2f) * s, size * s, 0.f, wide);
      letter(ink, Plate, ch, at * s, base * s, size * s, 0.f, wide);
      at += width(Plate, std::string(1, ch), size) * wide;
    }
    if (!sun.empty())
      paint(c, cover(sun), kSun);
    if (ink.empty())
      return;
    paint(c, cover(low), {110, 114, 118, 0.75f});
    paint(c, cover(high), {255, 255, 255, 1});
    paint(c, cover(ink), kGreen);
  }
  int m_step = -1;
  Picture m_part;
  Canvas m_base;
  Stamp m_blank, m_plate[2];
  std::string m_text[2];
};
} // namespace wraithart
