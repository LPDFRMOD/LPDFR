#pragma once
// LPDFR's on-screen pieces outside the menu (hud.cpp): the status bar along the top, radio transmissions,
// conversations, notifications and the Leonida driver license a person hands you.
#include "core.h"

#include <string>
#include <vector>

namespace hud
{
// The status bar along the top of the screen.
enum class State
{
  Patrol,   // on patrol, free for calls
  Dispatch, // a call waiting for you
  EnRoute,
  OnScene,
  Pursuit,
  Busy,       // 10-6
  TrafficStop, // 10-11: on a traffic stop (no calls)
  Custody,     // 10-15: prisoners in custody
  Emergency    // 10-99: shots fired, officer needs assistance
};
struct Status
{
  std::string unit, callsign, shift; // "VCPD", "1-Robert-27", "1:24"
  State state = State::Patrol;
  std::string title;                 // the call or the chase
  std::string where;                 // district / distance
  bool code3 = false;
  int custody = 0, backup = 0;
  std::string hint;                  // a line under the bar ("Take suspects to ...")
  uint32_t hintColor = 0xFFC43DFF;
  std::string key;                   // a button to show with the hint or the call (respond...)
};
void statusBar(const Status& s);
std::string shiftLine(); // "VCPD   1 Vice 1   1:24", for a menu that covers the bar ("" off duty)
float middleTop();       // the middle of the screen's top edge is free from here on (the standard look)
const char* stateName(State s);
uint32_t stateColor(State s);

// The MDT fills the middle of the screen: radio messages, notifications and what people say go under it.
void underLaptop(bool on);

// A radio transmission: from ("DISPATCH", your callsign...), what was said. Typed out on a handheld-radio card.
void radio(const std::string& from, const std::string& text);

// Someone talking to you: their name, mood (0 calm, 1 nervous, 2 hostile, -1 an officer), the line; what you
// said to them first and notes under it ("They confess.") are optional. The same line from the same person within
// a moment updates the one showing.
void dialogue(const std::string& speaker, int mood, const std::string& line, const std::string& you = "",
              const std::vector<std::string>& notes = {});

// Push to talk: call each frame while it's held. to: the person you're talking to ("" the radio); level: the
// microphone's level, 0..100.
void listening(const std::string& to, int level);
// What push to talk heard (understood false: it couldn't make it out).
void heard(const std::string& text, bool understood);

// A notification, a card on the right. It stays as long as it takes to read, or SECONDS. The same text while it's still
// up keeps that card there instead of adding another.
void notify(const std::string& text, double seconds = 0.0);

// A Leonida driver license, as the person hands it over.
struct IdCard
{
  std::string first, last, number, street, city, dob, issued, expires, sex, height, eyes, cls;
  bool donor = false;
  std::string status;   // "Valid", "Suspended"... (not printed: read through dispatch)
  std::string document; // the card's own number
  bool safe = false;    // SAFE DRIVER is printed on it (no hint at what dispatch will say)
  std::string until21;  // the day they turn 21, on the card of someone younger
};
void idCard(const IdCard& c, double seconds = 10.0);

// A Leonida license plate, as you run it.
struct PlateCard
{
  std::string text;      // "QWE 4RT"
  std::string county;    // "VICE-DALE COUNTY"
  std::string month;     // the sticker: "DEC"
  int year = 2027;
  bool expired = false;
  std::string design; // which of the game's plates it is (cards.cpp)
};
void plateCard(const PlateCard& p, double seconds = 9.0);
// The driver license or the plate is on screen (they take the right side: other panels move out of their way).
bool cardShowing();

// A report: the result of something you did (a search, a breathalyzer, a booking, a K9 sniff, a court case),
// on a card in the HUD's style: a header with a coloured tag and the title, then the lines. accent 0: picked from
// the title. One at a time; a new one replaces the last. Only a commendation, something unlocked and a promotion wait
// for each other.
void report(const std::string& title, const std::vector<std::string>& lines, double seconds = 8.0, uint32_t accent = 0);

// A marker over something in the world you should look at (a patrol event's suspect): a bobbing chevron at the
// screen position x, y (0..1, from game::screenPos), the label over it and a line under it (the distance). Call it each
// frame while it should show; it goes away by itself a moment after the calls stop.
void marker(float x, float y, const std::string& label, const std::string& sub);

// Draws everything above that's showing (each frame).
void draw(double now);
} // namespace hud
