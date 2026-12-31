#pragma once

// The people who see what you do when somebody gets hurt for nothing (witness.cpp): real passers-by who take their phone out,
// film you, call it in, and send Internal Affairs what they have. Only in career mode, with discipline on (affairs.h).

#include "iarules.h"
#include "police.h"

namespace witness
{
void happened(const Ped& victim, iarules::Kind kind); // somebody was hurt or killed who was no threat
// You killed somebody who left you no choice, and it isn't plain from who lies there (they came at you with a car): whoever
// saw it says so. WHY: "they ran you down with their car".
void standsUp(const Ped& victim, const std::string& why);
// Somebody has you on video for this, `seconds` of it, and sends it in now (meeting.cpp). They're this module's from here.
void hasVideo(const Ped& p, const iarules::Allegation& a, int seconds);
bool saw(const Ped& p); // they saw it, and are doing something about it
std::vector<contacts::ContextAction> actions(const Ped& p); // what you can say to them now
std::vector<callouts::Person> people();                     // for their name plates
void tick(double now);
void clear();
} // namespace witness
