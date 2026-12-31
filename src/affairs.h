#pragma once

// Internal Affairs in career mode (affairs.cpp): complaints against you, the case they make, the hearing you attend on your MDT,
// and what the board takes from you. Who saw what, and films it, is witness.cpp's; the numbers are iarules.h's.

#include "iarules.h"
#include "police.h"

#include <initializer_list>

namespace affairs
{
bool on(); // career mode, with lpdfr.ini career_discipline: misconduct counts
// Something to hold against you, dated now, here. (by: who says so; what: "" for the usual words.)
iarules::Allegation make(iarules::Kind kind, Vector3 at, const std::string& by, const std::string& what = "");
// It's on its way to Internal Affairs, there in `delay` seconds. The same one again (its id): somebody else came forward.
void file(const iarules::Allegation& a, double delay);

// ---- What you're without ----
int withheld(careerrules::Kit k);  // shifts left without it (0: it's yours)
int withheld(careerrules::Cert c);
int hold();    // shifts left without a promotion
int topRank(); // the highest you can be meanwhile
int reprimands();
int probation();
bool caseOpen();
int suspendedSeconds();

// ---- What's going on ----
bool hearing();  // you're in one
bool relieved(); // sent home: the shift is about to end
bool uncounted(); // you're on probation, and this shift hasn't been long enough to count toward it
bool statusLine(std::string* title, std::string* where); // for the status bar and Discord
int badge();     // for the MDT's tab: 1 while the board waits for you
void open();     // the page: the case, the hearing, your file
void rows(ui::Items& items); // for Career and shift in the police menu

// ---- For career.cpp ----
void load(core::Ini& settings, core::Ini& career);
void save(core::Ini& career);
void tick(double now); // a few times a second, on duty in career mode
void shiftStarted();
void shiftEnded();
} // namespace affairs

// What the board can do to your career (career.cpp).
namespace career
{
void store();
int rankIndex();
int shiftsDone();
bool earned(careerrules::Kit k); // your record has opened it, withheld or not
bool certified(careerrules::Cert c);
void sanctioned(int points, bool dropRank);
void dismissed(); // it starts over; the old career file is kept beside the new one
// Who you worked for on your last shift in career mode, in full; "" when that was your own department (for duty.cpp).
std::string lastDepartment();
} // namespace career
