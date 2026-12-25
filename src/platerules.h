#pragma once

// What the automatic plate reader's cameras can make out, and what its two windows show. Plain logic with no game calls
// (platereader.cpp does the game side).

#include <cmath>

namespace platerules
{
// What came back for a plate, the more serious the higher.
enum class Hit
{
  Clear,
  Minor,  // registration or insurance
  Wanted, // the registered owner has a warrant
  Stolen
};
inline bool serious(Hit h)
{
  return h >= Hit::Wanted;
}

constexpr float kFrontRange = 36.f, kRearRange = 28.f; // m, from your car to the plate

struct V
{
  float x = 0, y = 0, z = 0;
};

// Which camera reads a plate: 0 front, 1 rear, -1 neither. Leonida's cars carry their plate at the back only, so one
// coming towards you is read by the rear camera once it has passed. car, ahead: where your car is and the way it faces
// (level, one long); plate: where the other car's plate is; away: the way that car faces (level, one long).
inline int camera(V car, V ahead, V plate, V away)
{
  const float dx = plate.x - car.x, dy = plate.y - car.y;
  const float dist = std::sqrt(dx * dx + dy * dy);
  if (dist < 1.5f || std::fabs(plate.z - car.z) > 4.f)
    return -1;
  const float along = dx * ahead.x + dy * ahead.y, side = std::fabs(dx * ahead.y - dy * ahead.x);
  const int cam = along >= 0.f ? 0 : 1;
  if (dist > (cam == 0 ? kFrontRange : kRearRange))
    return -1;
  // Within 50 degrees of straight ahead (or behind), and the lane beside you up close.
  if (side > 1.5f + std::fabs(along) * 1.19f)
    return -1;
  // The plate faces back from its car: read from no more than 65 degrees off its face.
  const float facing = (dx * away.x + dy * away.y) / dist;
  return facing >= 0.42f ? cam : -1;
}

// One camera's window: the last plate it read. A plain read makes way for the next almost at once; something wrong with
// a car stays up long enough to see which plate it was, a hit longer still. A more serious one always takes over.
struct Window
{
  Hit hit = Hit::Clear;
  double at = -1000;
};
inline double holds(Hit h)
{
  return serious(h) ? 12.0 : h == Hit::Minor ? 4.0 : 0.6;
}
inline bool takes(const Window& w, Hit h, double now)
{
  return h > w.hit || now - w.at >= holds(w.hit);
}
} // namespace platerules
