#pragma once

// Evidence lying about: when your light has found it, what people leave behind and how much of it, how long it stays, and
// what a call's story put there. Plain logic with no game calls (evidencescene.cpp does the game side).

#include "evidencerules.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace scenerules
{
using evidencerules::Kind;

struct Vec
{
  float x = 0.f, y = 0.f, z = 0.f;
};
inline Vec sub(Vec a, Vec b)
{
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline float length(Vec a)
{
  return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
}
inline float flat(Vec a, Vec b)
{
  return std::hypot(a.x - b.x, a.y - b.y);
}

// ---- The beam ----
constexpr float kReach = 18.f;     // metres
constexpr float kCone = 13.f;      // degrees to each side of its middle
constexpr float kSize = 0.3f;      // a thing isn't a point: the edge of the beam on it will do
constexpr float kLookReach = 10.f; // with the light on, what you look straight at is found too: the light in a hand that hangs
constexpr float kLookCone = 7.f;   // down lights the ground ahead of you, and you see it from behind your own back
constexpr double kDwell = 0.33;    // seconds in the light
constexpr double kLook = 0.1;      // looked at this often

// Degrees between DIR and the way from FROM to AT. 180 when there's no telling.
inline float off(Vec from, Vec dir, Vec at)
{
  const Vec to = sub(at, from);
  const float a = length(to), b = length(dir);
  if (!(a > 1e-4f) || !(b > 1e-4f))
    return 180.f;
  const float c = (to.x * dir.x + to.y * dir.y + to.z * dir.z) / (a * b);
  return std::acos(std::clamp(c, -1.f, 1.f)) * 57.29578f;
}
inline bool inCone(Vec from, Vec dir, Vec at, float cone, float reach)
{
  const float d = length(sub(at, from));
  if (!(d <= reach))
    return false;
  if (d < 0.35f)
    return true; // (the light is on top of it)
  return off(from, dir, at) <= cone + std::atan(kSize / d) * 57.29578f;
}
inline bool inBeam(Vec from, Vec dir, Vec at)
{
  return inCone(from, dir, at, kCone, kReach);
}

// How long it has been lit. A look that missed (a bush, your own arm, a step) takes some back, not all of it.
struct Lit
{
  double have = 0;
  bool look(bool in, double dt) // TRUE: found
  {
    dt = std::clamp(dt, 0.0, 0.25);
    have = in ? have + dt : std::max(0.0, have - 0.5 * dt);
    return have >= kDwell;
  }
};

// Which way of the light's own object the light goes: along +X, by its model. Looked at while you aim, when it has to point
// where the camera does: if it never does and another of its axes does, that's the one.
struct Axis
{
  int now = 0;     // 0..5: +X -X +Y -Y +Z -Z
  int other = -1;  // the one that has fitted better...
  int times = 0;   // ... so many looks running
  bool sure = false;
  // OFFS: degrees between each of the six and the camera. TRUE: changed to another one.
  bool look(const float (&offs)[6])
  {
    if (offs[now] <= 35.f)
    {
      sure = true;
      times = 0;
      return false;
    }
    int best = 0;
    for (int i = 1; i < 6; ++i)
      if (offs[i] < offs[best])
        best = i;
    if (sure || offs[best] > 20.f)
    {
      times = 0;
      return false;
    }
    times = best == other ? times + 1 : 1;
    other = best;
    if (times < 6)
      return false;
    now = best;
    times = 0;
    sure = true;
    return true;
  }
};

// ---- A weapon somebody had in their hand, once they're down ----
enum class Weapon
{
  Held,  // still in their hand
  Loose, // it lies there
  Gone   // no such thing any more
};
// EXISTS, ATTACHED: the object they held. THEIRS: the game still calls it the one in their hand. HAND: how far it is from that
// hand (under 0: the game doesn't say). Fixed to them but far from the hand, it went into a holster or on their back.
inline Weapon where(bool exists, bool attached, bool theirs, float hand)
{
  if (!exists)
    return Weapon::Gone;
  if (attached)
    return Weapon::Held;
  return hand > 0.45f || !theirs ? Weapon::Loose : Weapon::Held;
}
constexpr double kSettles = 0.6;   // so long after they went down it may still fall by itself
constexpr double kGiveUp = 2.4;    // and after this it's marked where they lie
constexpr double kLastHeld = 3.0;  // in their hand no longer ago than this when they went down
constexpr int kDropTries = 3;

// ---- How much there is ----
constexpr int kMostSpots = 20;   // without a call's own
constexpr int kMostProps = 12;
constexpr int kMostCasings = 5, kCasingsEach = 2;
constexpr int kMostBlood = 6, kBloodEach = 3;
constexpr float kCasingsApart = 5.f, kBloodApart = 12.f;
constexpr float kBleeds = 0.12f; // of their health at once: a shot or a knife, not a punch

// Fired from here: is it a place of its own? N: theirs so far, ALL: everybody's, MOVED: from their last one.
inline bool newCasings(int n, int all, float moved)
{
  return n < kCasingsEach && all < kMostCasings && (n == 0 || moved >= kCasingsApart);
}
// HURT: they lost this much of their health since the last look (0..1), LEFT: what they have. A hit bleeds where they stand;
// somebody hit who goes on leaves more on the way.
inline bool newBlood(int n, int all, float moved, float hurt, float left)
{
  if (n >= kBloodEach || all >= kMostBlood)
    return false;
  if (hurt >= kBleeds)
    return n == 0 || moved >= 4.f;
  return n > 0 && left < 0.75f && moved >= kBloodApart;
}

// Running from you with something they'd rather not have on them: seconds until it goes, 0 it doesn't. ROLL, WHEN: 0..1.
inline double throwsAfter(bool drugs, bool weapon, float roll, float when)
{
  const float odds = weapon ? 0.45f : drugs ? 0.5f : 0.25f;
  return roll < odds ? 3.0 + 9.0 * double(std::clamp(when, 0.f, 1.f)) : 0.0;
}

// ---- How long it stays ----
constexpr double kStays = 900.0, kStaysGun = 1500.0; // seconds
constexpr float kTooFar = 300.f;
constexpr double kAwayFor = 45.0; // further than that for so long
inline bool over(double age, bool gun, double away)
{
  return age > (gun ? kStaysGun : kStays) || away > kAwayFor;
}

// ---- Near enough ----
constexpr float kAround = 25.f; // "near you"
constexpr float kArm = 1.6f, kUp = 1.6f;
constexpr float kClose = 6.f;   // what looking a place over turns up without a light
constexpr float kShown = 35.f;  // the marker over it
constexpr float kNamed = 9.f;   // ... with its name
constexpr float kAtFeet = 2.f;  // a thing you can plainly see (a gun) needs no light from here
inline bool inReach(Vec you, Vec at) // YOU: at your feet
{
  return flat(you, at) <= kArm && std::fabs(you.z - at.z) <= kUp;
}

// ---- You search and don't find it ----
constexpr double kHelpNear = 12.0, kHelpSide = 28.0; // seconds with the light on
enum class Help
{
  Sweep, // "sweep the ground"
  Near,  // about how far
  Side   // ... and on which side of you
};
inline Help help(double searched)
{
  return searched < kHelpNear ? Help::Sweep : searched < kHelpSide ? Help::Near : Help::Side;
}
// How far, only roughly: 5, 10, 15 or 25 m.
inline float band(float d)
{
  return d <= 5.f ? 5.f : d <= 10.f ? 10.f : d <= 15.f ? 15.f : 25.f;
}
enum class Side
{
  Ahead,
  Right,
  Behind,
  Left
};
// ANGLE: degrees clockwise from where you look.
inline Side side(float angle)
{
  while (angle > 180.f)
    angle -= 360.f;
  while (angle <= -180.f)
    angle += 360.f;
  return angle > -45.f && angle <= 45.f ? Side::Ahead : angle > 45.f && angle <= 135.f ? Side::Right : angle <= -45.f && angle > -135.f ? Side::Left : Side::Behind;
}
// Clockwise from (FX, FY) to (X, Y), degrees.
inline float clockwise(float fx, float fy, float x, float y)
{
  return std::atan2(fy * x - fx * y, fx * x + fy * y) * 57.29578f;
}

// ---- What a thing is, by its text ----
// MODEL: the game's own prop for it (nullptr: there's none that fits, only the marker).
struct Look
{
  const char* word; // in the text, small letters
  Kind kind;
  const char* name;
  const char* act; // on the button
  const char* model;
};

constexpr const char* kBaggie = "prop_am_com_drugs_molly_bag_small_01a";
constexpr const char* kBaggies = "prop_am_coke_baggies_01a";
constexpr const char* kCup = "prop_am_cup_paper_01a";
constexpr const char* kButt = "prop_am_rub_litter_cig_anim_01a";
constexpr const char* kWallet = "prop_am_wallet_mens_01a";
constexpr const char* kPhone = "prop_am_smartphone_01a";
constexpr const char* kCrowbar = "prop_am_tool_crowbar_01a";

constexpr const char* is(const char* word) // (only looked for: tools/gen_lang.py leaves these out)
{
  return word;
}

inline std::string small(std::string s)
{
  for (char& c : s)
    c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// What a story says there is at the scene (stories.inc): the first word that fits.
inline const Look* clue(const std::string& text)
{
  static const Look k[] = {
      {is("skid marks"), Kind::Trace, "Skid marks", "Photograph the skid marks", nullptr},
      {is("tire marks"), Kind::Trace, "Tire marks", "Photograph the tire marks", nullptr},
      {is("glass and plastic"), Kind::Trace, "Broken glass", "Photograph the broken glass", nullptr},
      {is("tire iron"), Kind::Weapon, "Tire iron", "Bag the tire iron", kCrowbar},
      {is("torn page"), Kind::Item, "Torn page", "Bag the torn page", nullptr},
      {is("broken at the neck"), Kind::Weapon, "Broken bottle", "Bag the broken bottle", nullptr},
      {is("pry marks"), Kind::Trace, "Pry marks", "Photograph the pry marks", nullptr},
      {is("loose round"), Kind::Casing, "Loose round", "Bag the loose round", nullptr},
      {is("shell casings"), Kind::Casing, "Shell casings", "Bag the casings", nullptr},
      {is("casings on the ground"), Kind::Casing, "Shell casings", "Bag the casings", nullptr},
      {is("torn bag"), Kind::Trace, "Torn bag", "Photograph the torn bag", nullptr},
      {is("tripod"), Kind::Item, "Phone on a tripod", "Bag the phone", kPhone},
      {is("security tags"), Kind::Item, "Cut security tags", "Bag the security tags", nullptr},
      {is("sandwich wrapper"), Kind::Item, "Sandwich wrapper", "Bag the wrapper", nullptr},
      {is("crowbar"), Kind::Tool, "Crowbar", "Bag the crowbar", kCrowbar},
      {is("bag of cash"), Kind::Stolen, "Bag of cash", "Bag the cash", nullptr},
      {is("unplugged"), Kind::Trace, "Alarm cable", "Photograph the alarm cable", nullptr},
      {is("broken glass"), Kind::Trace, "Broken glass", "Photograph the broken glass", nullptr},
      {is("funeral program"), Kind::Item, "Funeral program", "Bag the program", nullptr},
      {is("speaker"), Kind::Trace, "Speaker", "Photograph the speaker", nullptr},
      {is("phone in pieces"), Kind::Item, "Broken phone", "Bag the broken phone", kPhone},
      {is("cardboard sign"), Kind::Item, "Cardboard sign", "Bag the cardboard sign", nullptr},
      {is("few coins"), Kind::Item, "Cup of coins", "Take a look at the cup", kCup},
      {is("scrap of cloth"), Kind::Touch, "Scrap of cloth", "Bag the scrap of cloth", nullptr},
      {is("handwritten"), Kind::Item, "Handwritten sign", "Take a look at the sign", nullptr},
      {is("spray can"), Kind::Tool, "Spray can", "Bag the spray can", nullptr},
      {is("brick with a note"), Kind::Item, "Brick with a note", "Bag the brick", nullptr},
      {is("cigarette ends"), Kind::Touch, "Cigarette ends", "Bag the cigarette ends", kButt},
      {is("bank card"), Kind::Item, "Bank card", "Bag the bank card", nullptr},
      {is("sunflower"), Kind::Touch, "Sunflower shells", "Bag the sunflower shells", nullptr},
      {is("dollar bill"), Kind::Item, "Torn dollar bill", "Bag the torn bill", nullptr},
      {is("broken rim"), Kind::Item, "Broken beer glass", "Bag the broken glass", nullptr},
      {is("microphone"), Kind::Weapon, "Dented microphone", "Bag the microphone", nullptr},
      {is("lamp on its side"), Kind::Trace, "Knocked-over lamp", "Photograph the lamp", nullptr},
      {is("job offer"), Kind::Item, "Job offer", "Take a look at the job offer", nullptr},
      {is("backpack"), Kind::Item, "Backpack", "Look through the backpack", nullptr},
      {is("orange vest"), Kind::Touch, "Orange vest", "Bag the vest", nullptr},
      {is("staff schedule"), Kind::Item, "Staff schedule", "Take a look at the schedule", nullptr},
      {is("plastic bags"), Kind::Drugs, "Little plastic bags", "Bag the little plastic bags", kBaggies},
      {is("foil wrappers"), Kind::Item, "Foil wrappers", "Take a look at the wrappers", nullptr},
      {is("pill bottle"), Kind::Item, "Pill bottle", "Take a look at the pill bottle", nullptr},
      {is("glucose meter"), Kind::Item, "Glucose meter", "Take a look at the meter", nullptr},
      {is("footprints"), Kind::Trace, "Footprints", "Photograph the footprints", nullptr},
      {is("notebook"), Kind::Item, "Notebook", "Take a look at the notebook", nullptr},
      {is("groceries"), Kind::Item, "Bag of groceries", "Take a look at the groceries", nullptr},
      {is("empty wallet"), Kind::Stolen, "Empty wallet", "Bag the wallet", kWallet},
      {is("wallet's still in it"), Kind::Stolen, "Stolen bag", "Take the stolen bag", nullptr},
      {is("lost shoe"), Kind::Item, "Lost shoe", "Bag the shoe", nullptr},
      {is("gun case"), Kind::Item, "Empty gun case", "Bag the gun case", nullptr},
      {is("boards on one window"), Kind::Trace, "Loose boards", "Photograph the boards", nullptr},
      {is("cable, cut"), Kind::Stolen, "Cut cable", "Photograph the cable", nullptr},
      {is("burnt patch"), Kind::Trace, "Burnt patch", "Photograph the burnt patch", nullptr},
      {is("signs of a disturbance"), Kind::Trace, "Signs of a disturbance", "Photograph the mess", nullptr},
      {is("scuff marks"), Kind::Trace, "Scuff marks", "Photograph the scuff marks", nullptr},
      {is("spilled drinks"), Kind::Trace, "Spilled drinks", "Photograph the mess", nullptr},
  };
  static const Look any{is(""), Kind::Item, "Something left behind", "Take a closer look", nullptr};
  // Nothing lies there: that's what you make of it once you've looked round.
  const std::string t = small(text);
  for (const char* none : {is("nothing here"), is("nothing's been touched"), is("nothing out of the ordinary"), is("no forced locks")})
    if (t.find(none) != std::string::npos)
      return nullptr;
  for (const Look& l : k)
    if (t.find(l.word) != std::string::npos)
      return &l;
  return &any;
}

// Out of somebody's pocket (persona.cpp's lists). nullptr: nothing they'd need to throw away.
inline const Look* thrown(const std::string& item)
{
  constexpr const char* kAct = "Bag what they threw away";
  static const Look k[] = {
      {is("concealed pistol"), Kind::Gun, "Pistol", "Bag the pistol", nullptr},
      {is("compact 9mm"), Kind::Gun, "Pistol", "Bag the pistol", nullptr},
      {is("ghost gun"), Kind::Gun, "Pistol", "Bag the pistol", nullptr},
      {is("revolver"), Kind::Gun, "Revolver", "Bag the revolver", nullptr},
      {is("switchblade"), Kind::Blade, "Knife", "Bag the knife", nullptr},
      {is("butterfly knife"), Kind::Blade, "Knife", "Bag the knife", nullptr},
      {is("hunting knife"), Kind::Blade, "Knife", "Bag the knife", nullptr},
      {is("box cutter"), Kind::Blade, "Knife", "Bag the knife", nullptr},
      {is("scale"), Kind::Drugs, "Baggies of drugs", kAct, kBaggies},
      {is("pills"), Kind::Drugs, "Bag of drugs", kAct, kBaggie},
      {is("powder"), Kind::Drugs, "Bag of drugs", kAct, kBaggie},
      {is("crystal"), Kind::Drugs, "Bag of drugs", kAct, kBaggie},
      {is("mushrooms"), Kind::Drugs, "Bag of drugs", kAct, kBaggie},
      {is("joints"), Kind::Drugs, "Rolled joints", kAct, kButt},
      {is("pipe"), Kind::Drugs, "Drug pipe", kAct, nullptr},
      {is("syringes"), Kind::Drugs, "Syringes", kAct, nullptr},
      {is("stolen credit cards"), Kind::Stolen, "Stolen credit cards", kAct, nullptr},
      {is("stolen gift cards"), Kind::Stolen, "Stolen gift cards", kAct, nullptr},
      {is("someone else's wallet"), Kind::Stolen, "Somebody's wallet", kAct, kWallet},
      {is("stolen phone"), Kind::Stolen, "Stolen phone", kAct, kPhone},
      {is("stolen jewelry"), Kind::Stolen, "Stolen jewelry", kAct, nullptr},
      {is("lock picks"), Kind::Tool, "Lock picks", kAct, nullptr},
  };
  const std::string t = small(item);
  for (const Look& l : k)
    if (t.find(l.word) != std::string::npos)
      return &l;
  return nullptr;
}
} // namespace scenerules
