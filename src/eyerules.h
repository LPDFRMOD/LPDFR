// The third eye's rules: when its list shows, follows the pointer and stays put, and what is kept from the game.
// Nothing of the game in here.
//
//   Idle     nothing on screen
//   Looking  Alt is held: the camera stands still, the mouse moves a pointer, and the list of whatever is under it goes
//            along beside it
//   Menu     the list stays put, so the pointer can go to a row. Resting the pointer does it (until it goes elsewhere or
//            Alt is let go), and so does a right-click (until another one, Esc or a choice: Alt may be let go)
//   Letting  all over, but a button or Esc is still down: kept from the game until it's let go, so the click that closed
//            the list can't also fire your gun or open the pause menu
#pragma once

#include <cmath>

namespace eyerules
{
enum class State { Idle, Looking, Menu, Letting };

struct In
{
  bool allowed = false;                                   // on duty, nothing else open
  bool alt = false, left = false, right = false, esc = false; // held now
  bool hasTarget = false; // Looking: something with a list is under the pointer
  bool rested = false;    // Looking: the pointer has stood still on it for a moment
  bool targetOk = false;  // Menu: the one the list is about is still there and near
  bool away = false;      // Menu: the pointer has left the list and where it was, or rests on someone else
  float x = 0, y = 0;     // the pointer, in heights of the window
  int row = -1;           // Menu: the row under the pointer, -1 for none
  bool rowStays = false;  // ... and the list stays up after it (it changes into the next one)
  double now = 0;
};

struct Out
{
  bool started = false; // Alt went down: the eye is on
  bool pinned = false;  // the list stays put from here
  bool closed = false;
  const char* why = ""; // it closed
  int clicked = -1;
};

constexpr double kLettingMax = 3.0; // s: never keep the mouse longer than this after closing
constexpr float kMoveOn = 0.04f;    // after a choice the next list waits until the pointer has gone this far

class Machine
{
public:
  State state() const { return state_; }
  bool up() const { return state_ == State::Looking || state_ == State::Menu; }
  bool keepClicks() const { return state_ != State::Idle; }
  bool keepCamera() const { return up(); }
  bool keepEsc() const { return state_ == State::Menu || state_ == State::Letting; }
  bool quiet() const { return quiet_; } // just chose something: no list yet

  Out step(const In& in)
  {
    Out out;
    // Only a fresh press counts: a button held from before does nothing.
    const bool altDown = in.alt && !alt_, leftDown = in.left && !left_, rightDown = in.right && !right_, escDown = in.esc && !esc_;
    alt_ = in.alt, left_ = in.left, right_ = in.right, esc_ = in.esc;
    if (quiet_ && (altDown || std::hypot(in.x - quietX_, in.y - quietY_) > kMoveOn))
      quiet_ = false;
    switch (state_)
    {
    case State::Idle:
      if (altDown && in.allowed)
        state_ = State::Looking, out.started = true, quiet_ = false;
      break;
    case State::Looking:
      if (escDown)
        close(in, out, "Esc");
      else if (!in.allowed || !in.alt)
        let(in);
      else if (in.hasTarget && !quiet_ && (rightDown || in.rested))
        state_ = State::Menu, out.pinned = true, hard_ = rightDown;
      break;
    case State::Menu:
      if (!in.allowed)
        close(in, out, "something else came up");
      else if (!in.targetOk)
        close(in, out, "gone or too far away");
      else if (escDown)
        close(in, out, "Esc");
      else if (!hard_ && !in.alt)
        close(in, out, "Alt let go");
      else if (leftDown && in.row >= 0)
      {
        out.clicked = in.row;
        if (!in.rowStays)
        {
          close(in, out, "clicked");
        }
      }
      else if (rightDown && !hard_)
        hard_ = true;
      else if (rightDown)
      {
        close(in, out, "right-click");
        again(in);
      }
      else if (!hard_ && in.away)
        state_ = State::Looking;
      break;
    case State::Letting:
      if ((!in.left && !in.right && !in.esc) || in.now - letAt_ > kLettingMax)
        state_ = State::Idle;
      break;
    }
    return out;
  }

private:
  void again(const In& in) // still holding Alt: carry on looking, for the next one
  {
    if (in.alt)
      state_ = State::Looking, quiet_ = true, quietX_ = in.x, quietY_ = in.y;
  }
  void let(const In& in)
  {
    state_ = in.left || in.right || in.esc ? State::Letting : State::Idle;
    letAt_ = in.now;
  }
  void close(const In& in, Out& out, const char* why)
  {
    out.closed = true, out.why = why;
    let(in);
  }

  State state_ = State::Idle;
  bool alt_ = false, left_ = false, right_ = false, esc_ = false;
  bool hard_ = false, quiet_ = false;
  float quietX_ = 0, quietY_ = 0;
  double letAt_ = 0;
};

// Has the pointer stood still for a moment?
class Rest
{
public:
  bool step(float x, float y, double now)
  {
    if (std::hypot(x - x_, y - y_) > 0.006f)
      x_ = x, y_ = y, since_ = now;
    return now - since_ >= 0.14;
  }
  void reset(double now) { since_ = now; }

private:
  float x_ = -9, y_ = -9;
  double since_ = 0;
};

// The row at Y of a list whose first row starts at TOP: -1 in a gap or outside.
inline int rowAt(float y, float top, float rowH, float gap, int rows)
{
  for (int i = 0; i < rows; ++i)
  {
    const float at = top + float(i) * (rowH + gap);
    if (y >= at && y < at + rowH)
      return i;
  }
  return -1;
}
} // namespace eyerules
