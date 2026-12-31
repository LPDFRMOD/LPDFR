#pragma once

// How the menu is moved through, without the game: a button that flips the page, a direction held down, the pages beside
// each other, and which rows make it onto the first page.

#include <algorithm>
#include <cstddef>
#include <vector>

namespace navrules
{
// ---- Flipping the page (LB, RB) ----
// A tap by itself: down and up again with the menu open all the while and nothing else pressed with it. Held from before the
// menu came up (it opened it), or together with another button (LB and the D-pad are a siren plugin's), it flips nothing.
struct Tap
{
  static constexpr double kLongest = 0.6; // (longer: you were holding it for something)
  bool was = false, spoiled = false;
  double since = 0;

  // Once a frame. ALONE: the menu is up and no other button is down. QUICK: it went down and up between two frames.
  bool tick(bool down, bool alone, bool quick, double now)
  {
    if (down)
    {
      if (!was)
        since = now, spoiled = false;
      was = true;
      spoiled = spoiled || !alone;
      return false;
    }
    const bool tapped = was ? !spoiled && alone && now - since <= kLongest : quick && alone;
    was = false;
    return tapped;
  }
};

// The page beside this one: AT of N (-1: you're on the page over them all, and go to the first or the last).
inline int beside(int at, int n, int dir)
{
  if (n <= 0)
    return -1;
  if (at < 0 || at >= n)
    return dir > 0 ? 0 : n - 1;
  return ((at + (dir > 0 ? 1 : -1)) % n + n) % n;
}

// ---- Holding up or down ----
constexpr double kFirst = 0.35; // before it goes on by itself
// The time to the next row after N of them, and how many rows that one is: slow enough at first to stop on the third, and
// through a list of a hundred calls in a few seconds.
inline double pause(int n)
{
  return n < 5 ? 0.080 : n < 14 ? 0.055 : 0.034;
}
inline int rows(int n)
{
  return n < 40 ? 1 : 2;
}

// ---- The first page ----
// The rows for what's going on, the ones worth the most first and no more than MOST. Rows worth the same keep their order;
// one worth nothing isn't for this page.
inline std::vector<size_t> best(const std::vector<int>& worth, size_t most)
{
  std::vector<size_t> order;
  for (size_t i = 0; i < worth.size(); ++i)
    if (worth[i] > 0)
      order.push_back(i);
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return worth[a] > worth[b]; });
  if (order.size() > most)
    order.resize(most);
  return order;
}
} // namespace navrules
