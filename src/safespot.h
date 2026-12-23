#pragma once

// Where a driver you've stopped can go to be out of the way: off a side street or into a lot a little way on, else
// further along the road. The road ahead is followed node by node, so what's found can be driven to without turning
// back. No game code here: the road is asked for through `nearest`.

#include <algorithm>
#include <cmath>
#include <vector>

namespace safespot
{
// What the game says about a road node (GET_VEHICLE_NODE_PROPERTIES' flags, read from its code in 1.0.2.1: as in GTA V,
// but "switched off" (8) and "traffic light" (256) are never set).
constexpr unsigned kTunnel = 16, kDeadEnd = 32, kHighwayFlag = 64, kJunction = 128, kWater = 1024;
struct Node
{
  float x = 0, y = 0, z = 0;
  float h = 0;       // degrees, 0 north, anticlockwise
  float mph = 30;    // its speed limit
  int density = 0;   // 0..15 (streets are mostly 5 to 9)
  unsigned flags = 0;
};
struct Spot
{
  Node node;
  float along = 0;   // how far on along the road (m)
  int side = 0;      // -1 off to the left, 1 to the right, 0 at the side of the road itself
  float dirX = 0, dirY = 1; // the way the road runs there, as they drive
};

inline bool highway(const Node& n) { return (n.flags & kHighwayFlag) || n.mph >= 52.f; }
inline bool bad(const Node& n) { return (n.flags & (kTunnel | kJunction | kWater)) != 0; }
// A lot, an alley, a driveway: 15 and 20 mph (streets are 25 and up, most of them 40).
inline bool lot(const Node& n) { return n.mph <= 21.f; }
inline bool quiet(const Node& n)
{
  if (bad(n) || highway(n))
    return false;
  return lot(n) || (n.density <= 4 && n.mph <= 36.f);
}
inline float turn(float a, float b)
{
  float d = std::fmod(std::fabs(a - b), 360.f);
  return d > 180.f ? 360.f - d : d;
}

// The road ahead of (x, y, z) heading H, as far as LIMIT m.
template <class Nearest> std::vector<Spot> follow(float x, float y, float z, float h, float limit, Nearest nearest)
{
  std::vector<Spot> road;
  float along = 0.f;
  for (int i = 0; i < 90 && along < limit; ++i)
  {
    bool on = false;
    for (float step : {14.f, 24.f, 36.f, 50.f})
    {
      const float r = h * 0.0174533f, dx = -std::sin(r), dy = std::cos(r);
      Node n;
      if (!nearest(x + dx * step, y + dy * step, z, &n))
        continue;
      const float ox = n.x - x, oy = n.y - y;
      const float fwd = ox * dx + oy * dy, off = std::fabs(ox * dy - oy * dx);
      if (fwd < 5.f || fwd > step + 20.f || off > 5.f + fwd * 0.6f || std::fabs(n.z - z) > 3.f + fwd * 0.2f)
        continue;
      const float t = turn(n.h, h);
      if (t > 50.f && t < 130.f)
        continue; // the street that crosses it
      float nh = t >= 130.f ? n.h + 180.f : n.h;
      nh = std::fmod(nh + 360.f, 360.f);
      along += std::sqrt(ox * ox + oy * oy);
      Spot s;
      s.node = n;
      s.along = along;
      const float nr = nh * 0.0174533f;
      s.dirX = -std::sin(nr), s.dirY = std::cos(nr);
      road.push_back(s);
      x = n.x, y = n.y, z = n.z, h = nh;
      on = true;
      break;
    }
    if (!on)
      break;
  }
  return road;
}

// The best place: a quiet one off the road when there is one, else the road's side away from junctions. FALSE: neither.
template <class Nearest> bool safer(const std::vector<Spot>& road, Nearest nearest, Spot* out)
{
  float best = 1e9f;
  for (size_t i = 0; i < road.size(); ++i)
  {
    const Spot& s = road[i];
    if (s.along < 40.f)
      continue;
    const float rx = s.dirY, ry = -s.dirX; // to the right
    for (int side : {1, -1})
      for (float off : {24.f, 36.f, 50.f})
      {
        Node n;
        if (!nearest(s.node.x + rx * off * float(side), s.node.y + ry * off * float(side), s.node.z, &n))
          continue;
        const float ox = n.x - s.node.x, oy = n.y - s.node.y;
        const float lateral = (ox * rx + oy * ry) * float(side), fwd = ox * s.dirX + oy * s.dirY;
        if (lateral < 15.f || lateral > 62.f || std::fabs(fwd) > 20.f || std::fabs(n.z - s.node.z) > 3.5f || !quiet(n))
          continue;
        // The same road's other half, or one just like it alongside, is no better.
        const float roadH = std::atan2(-s.dirX, s.dirY) * 57.29578f;
        const float t = turn(n.h, roadH);
        const bool alongside = t < 25.f || t > 155.f;
        if (alongside && !lot(n) && n.mph >= s.node.mph && n.density >= s.node.density)
          continue;
        const float score = s.along + (side < 0 ? 90.f : 0.f) + (lot(n) ? -60.f : 0.f) + float(n.density) * 12.f + lateral * 0.3f;
        if (score < best)
        {
          best = score;
          *out = s;
          out->node = n;
          out->side = side;
        }
      }
    // At the road's side: where nothing crosses it near by.
    if (s.along >= 70.f && !bad(s.node) && !highway(s.node) && !(i > 0 && bad(road[i - 1].node)) &&
        !(i + 1 < road.size() && bad(road[i + 1].node)))
    {
      const float score = 260.f + s.along + float(s.node.density) * 14.f + s.node.mph;
      if (score < best)
        best = score, *out = s;
    }
  }
  if (best < 1e8f)
    return true;
  // A highway with no way off it: on past the junction or the tunnel, at least.
  for (const Spot& s : road)
    if (s.along >= 90.f && !bad(s.node))
    {
      *out = s;
      return true;
    }
  return false;
}

// Just a bit further up the road.
inline bool further(const std::vector<Spot>& road, Spot* out)
{
  for (const Spot& s : road)
    if (s.along >= 32.f && s.along < 160.f && !bad(s.node))
    {
      *out = s;
      return true;
    }
  return false;
}
} // namespace safespot
