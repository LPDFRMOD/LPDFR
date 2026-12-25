#pragma once

// Where the laptop's screen is in each police car, and the camera that looks straight at it. Plain numbers with no game
// calls (mdt.cpp does the game side), so it can be tried without the game.
//
// Read from the game's models with vicerpf: each car has its own mount (<car>_int_pol_laptop_mount_1) whose bone
// int_pol_laptop holds the shared laptop (cmn_int_police_laptop_01), and that one's bone screenglow_2 is the middle of
// its lid. The display on it is 29.1 x 16.4 cm. Checked against a first person picture from a Police Lowline: the lid's
// corners in it put the eyes 5 cm from the middle of the driver's seat, 78 cm over it, with no tilt.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mdtcam
{
struct V
{
  float x = 0.f, y = 0.f, z = 0.f;
};
inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(V a) { return std::sqrt(dot(a, a)); }
inline V unit(V a)
{
  const float l = length(a);
  return l > 1e-6f ? a * (1.f / l) : V{0.f, 1.f, 0.f};
}

constexpr float kWide = 0.291f, kTall = 0.164f; // the display, in metres

// A car's laptop, in the car's own space (x right, y ahead, z up, from its origin).
struct Car
{
  uint64_t model;
  const char* name;
  V middle, out, up; // the display's middle, the way it faces, its top
  V bone;            // screenglow_2
  V seat;            // seat_dside_f
};
constexpr Car kCars[] = {
    {0xBF0A70C52349C98Full, "Stanier", {0.0121f, 0.3471f, 0.3279f}, {-0.7539f, -0.6563f, -0.0285f}, {-0.0215f, -0.0187f, 0.9996f}, {0.0110f, 0.3495f, 0.3539f}, {-0.4446f, 0.0442f, -0.0573f}},
    {0x4A107770FE63D53Aull, "Buffalo (older)", {0.0396f, 0.4583f, 0.4485f}, {-0.6152f, -0.7780f, -0.1277f}, {-0.0771f, -0.1018f, 0.9918f}, {0.0366f, 0.4583f, 0.4744f}, {-0.4104f, 0.0717f, -0.0924f}},
    {0x006FB8715D528CAEull, "Buffalo", {0.1531f, 0.2347f, 0.4694f}, {-0.7071f, -0.7071f, -0.0058f}, {-0.0041f, -0.0041f, 1.0000f}, {0.1523f, 0.2374f, 0.4954f}, {-0.4086f, -0.0046f, 0.0924f}},
    {0xE72C86983FEF4C16ull, "Lowline", {0.0698f, 0.4549f, 0.5172f}, {-0.5181f, -0.8282f, -0.2138f}, {-0.1148f, -0.1804f, 0.9769f}, {0.0655f, 0.4528f, 0.5429f}, {-0.4140f, 0.1477f, 0.0583f}},
    {0xAB8A9425D879B1C4ull, "Montagne", {0.0393f, 0.3565f, 0.4823f}, {-0.5953f, -0.7983f, -0.0914f}, {-0.0546f, -0.0732f, 0.9958f}, {0.0367f, 0.3573f, 0.5083f}, {-0.4413f, -0.1177f, 0.0342f}},
    {0x1226EFAFEE3CCE80ull, "Granger", {0.0647f, 0.8041f, 0.6192f}, {-0.3986f, -0.8977f, -0.1879f}, {-0.0762f, -0.1717f, 0.9822f}, {0.0610f, 0.8020f, 0.6450f}, {-0.4385f, 0.3871f, 0.2820f}},
    {0x0969E976D376E60Bull, "Landstalker", {0.2401f, 0.7166f, 0.5091f}, {-0.5511f, -0.7826f, -0.2894f}, {-0.1666f, -0.2366f, 0.9572f}, {0.2346f, 0.7130f, 0.5345f}, {-0.4454f, 0.3222f, 0.1434f}},
    {0x090032E09079F6FEull, "Bison 1800", {0.1772f, 0.8988f, 0.6531f}, {-0.6602f, -0.7511f, 0.0096f}, {0.0063f, 0.0072f, 1.0000f}, {0.1765f, 0.9017f, 0.6791f}, {-0.4705f, 0.4767f, 0.1750f}},
    {0x1E4C5B339626C217ull, "Gauntlet", {0.1428f, 0.1310f, 0.5577f}, {-0.8073f, -0.5830f, -0.0916f}, {-0.0742f, -0.0536f, 0.9958f}, {0.1406f, 0.1325f, 0.5838f}, {-0.4007f, -0.0447f, 0.2377f}},
    {0x01A1AE9AB2380F78ull, "Dominator", {0.1633f, 0.0770f, 0.6794f}, {-0.6287f, -0.7721f, -0.0929f}, {-0.0587f, -0.0720f, 0.9957f}, {0.1608f, 0.0779f, 0.7054f}, {-0.3908f, -0.1618f, 0.2379f}},
};

inline const Car* car(uint64_t model)
{
  for (const Car& c : kCars)
    if (c.model == model)
      return &c;
  return nullptr;
}

struct Pose // a camera: where, which way, which way is up, and how much it sees from top to bottom
{
  V at, fwd{0.f, 1.f, 0.f}, up{0.f, 0.f, 1.f};
  float fov = 50.f; // degrees
};

// The driver's eyes, looking ahead and a little over to the laptop.
inline Pose eyes(const Car& c)
{
  Pose p;
  p.at = c.seat + V{0.f, -0.04f, 0.77f};
  p.fwd = unit(V{0.f, 1.f, -0.08f} + unit(c.middle - p.at) * 0.35f);
  const V right = unit(cross(p.fwd, V{0.f, 0.f, 1.f}));
  p.up = cross(right, p.fwd);
  p.fov = 55.f;
  return p;
}

constexpr float kAway = 0.32f;  // how far from the screen the camera ends up: past the driver's arm, before the keyboard
constexpr float kFill = 0.70f;  // the display's height in the window's
constexpr float kMiddle = 0.385f; // where its middle is, from the top of the window

// Straight at the display: it's an upright rectangle FILL of the window high with its middle at MIDDLE. FOV as wide as
// that takes (corrected: times what a measured picture says it should be, 1 for none).
inline Pose facing(const Car& c, float correct = 1.f)
{
  Pose p;
  const float seen = kTall / kFill; // metres from the top of the window to the bottom, at the display
  p.at = c.middle + c.out * kAway - c.up * ((0.5f - kMiddle) * seen);
  p.fwd = c.out * -1.f;
  p.up = c.up;
  p.fov = 2.f * std::atan(seen * 0.5f / kAway * correct) * 57.2957795f;
  return p;
}

inline float smooth(float t)
{
  t = std::max(0.f, std::min(1.f, t));
  return t * t * t * (t * (t * 6.f - 15.f) + 10.f);
}

inline Pose blend(const Pose& a, const Pose& b, float t)
{
  Pose p;
  p.at = a.at + (b.at - a.at) * t;
  p.fwd = unit(a.fwd + (b.fwd - a.fwd) * t);
  const V up = a.up + (b.up - a.up) * t;
  p.up = unit(up - p.fwd * dot(up, p.fwd));
  p.fov = a.fov + (b.fov - a.fov) * t;
  return p;
}

// The game's rotation for a camera (pitch, roll, yaw in degrees; order 2: yaw, then pitch, then roll).
inline V angles(const Pose& p)
{
  const V right = cross(p.fwd, p.up);
  const float pitch = std::asin(std::max(-1.f, std::min(1.f, p.fwd.z)));
  const float yaw = std::atan2(-p.fwd.x, p.fwd.y);
  const float roll = std::atan2(-right.z, p.up.z);
  return {pitch * 57.2957795f, roll * 57.2957795f, yaw * 57.2957795f};
}

// Where a point is in the window (0..1 from its top left). FALSE: behind the camera. aspect: the window's width over its height.
inline bool project(const Pose& p, V point, float aspect, float* x, float* y)
{
  const V d = point - p.at, right = cross(p.fwd, p.up);
  const float deep = dot(d, p.fwd);
  if (deep < 0.02f)
    return false;
  const float half = std::tan(p.fov * 0.5f / 57.2957795f) * deep;
  *x = 0.5f + dot(d, right) / (2.f * half * aspect);
  *y = 0.5f - dot(d, p.up) / (2.f * half);
  return true;
}

// The display's corners: top left, top right, bottom right, bottom left, as you look at it.
inline void corners(const Car& c, V out[4])
{
  const V right = cross(c.out * -1.f, c.up) * (kWide * 0.5f), up = c.up * (kTall * 0.5f);
  out[0] = c.middle - right + up;
  out[1] = c.middle + right + up;
  out[2] = c.middle + right - up;
  out[3] = c.middle - right - up;
}

struct Rect
{
  float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
};
// An upright rectangle from the four corners as they were measured, and how far from upright they are.
inline Rect upright(const float x[4], const float y[4], float* off)
{
  Rect r;
  r.x = (x[0] + x[3]) * 0.5f, r.y = (y[0] + y[1]) * 0.5f;
  r.w = (x[1] + x[2]) * 0.5f - r.x, r.h = (y[2] + y[3]) * 0.5f - r.y;
  *off = std::max({std::fabs(x[0] - x[3]), std::fabs(x[1] - x[2]), std::fabs(y[0] - y[1]), std::fabs(y[2] - y[3])});
  return r;
}
} // namespace mdtcam
