#pragma once

// Which backup units stand down, and when: one at a time rather than all together. Plain logic with no game calls.

#include <algorithm>
#include <tuple>
#include <vector>

namespace standdown
{
enum class Why
{
  Released, // you let them go
  JobOver,  // nothing left to do
  Surplus   // it has calmed down, the job goes on: the extra ones go
};
struct Unit
{
  int id;          // the caller's own number for it
  bool responding; // still on the way
  bool air, swat;
  double since; // when it got there (on the way, or in the air: when it was sent)
};
struct Turn
{
  int id;
  double after; // seconds from now
};

// keep: how many ground units stay (Surplus only): a patrol car before SWAT, the first there before later ones.
// Units on the way turn back almost at once; then the air unit, SWAT, and the patrol cars, last to arrive first.
// rnd(lo, hi): a number in that range.
template <typename Rand> std::vector<Turn> plan(std::vector<Unit> units, Why why, int keep, Rand rnd)
{
  if (why == Why::Surplus)
  {
    std::sort(units.begin(), units.end(), [](const Unit& a, const Unit& b) {
      return std::make_tuple(a.air, a.responding, a.swat, a.since) < std::make_tuple(b.air, b.responding, b.swat, b.since);
    });
    int ground = 0;
    for (const Unit& u : units)
      ground += u.air ? 0 : 1;
    units.erase(units.begin(), units.begin() + std::max(0, std::min(keep, ground)));
  }
  std::sort(units.begin(), units.end(), [](const Unit& a, const Unit& b) {
    return std::make_tuple(!a.responding, !a.air, !a.swat, -a.since) <
           std::make_tuple(!b.responding, !b.air, !b.swat, -b.since);
  });
  // The first turn, then the gap between one unit and the next.
  const float first0 = why == Why::Released ? 0.3f : why == Why::JobOver ? 2.f : 4.f;
  const float first1 = why == Why::Released ? 1.5f : why == Why::JobOver ? 6.f : 9.f;
  const float gap0 = why == Why::Released ? 3.f : why == Why::JobOver ? 10.f : 12.f;
  const float gap1 = why == Why::Released ? 7.f : why == Why::JobOver ? 20.f : 22.f;
  std::vector<Turn> out;
  double at = rnd(first0, first1);
  for (const Unit& u : units)
  {
    if (u.responding)
    {
      out.push_back({u.id, rnd(0.2f, 2.f)});
      continue;
    }
    out.push_back({u.id, at});
    at += rnd(gap0, gap1);
  }
  return out;
}
}
