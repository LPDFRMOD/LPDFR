// Hands up, and what was in them (handsup.cpp): someone told to drop it lets go of what they hold, their hands really go
// up and stay up, and they walk backwards to you with their back turned when you tell them to. contacts.cpp says who has
// to hold their hands up; as soon as it doesn't any more, everything played on them here is given back.
#pragma once

#include "core.h"
#include "game.h"

namespace handsup
{
// ---- What's in their hand ----
enum class Thing
{
  None,
  Gun,
  Knife,
  Club, // a bat, a hammer, a bottle
  Other // anything else the game counts as held (to be thrown, to be used)
};
Thing inHand(const Ped& p);
inline bool weapon(Thing t)
{
  return t == Thing::Gun || t == Thing::Knife || t == Thing::Club;
}
// They let go of it: it lies on the ground then. Looked at again for a second, and put away should they still hold it.
// Says what it was (None: nothing in their hand, or they're at it already).
Thing drop(const Ped& p);
bool dropping(const Ped& p); // told to a moment ago, and it isn't sure yet that it's gone
// As the game has it (evidencescene.cpp): the weapon in one of their hands (0: none), at which of the two, and its object.
uint32_t holding(const Ped& p, int* point, Entity* thing);
// Dead, out cold or being cuffed: made to let go of it, in one of three ways. What the game says it is then.
Entity letGo(const Ped& p, int point, int way);

// ---- Their hands ----
// Every frame for whoever has to hold their hands up, on foot. BACK: with their back to you (they stay as they stand),
// else facing you. Only the first call's counts; after that ask backTurned().
void keep(const Ped& p, bool back);
bool backTurned(const Ped& p);
// Turned round to you again, hands still up.
void face(const Ped& p);
bool raised(const Ped& p); // they stand there facing you with their hands up already: nothing to give them
// They turn their back to you and walk backwards until they're 2.5 m from you. FALSE: that can't be shown here, and they
// walk to you as they are.
// TO: an officer they walk back to instead, whose back they turn to and who takes your place in all of this until the next
// walk (you, once that officer is gone).
bool walk(const Ped& p, const Ped& to = Ped{});
bool walking(const Ped& p);
void stay(const Ped& p); // stop there
// Their hands may come down (FACEYOU: and they turn round to you). Nothing happens to someone who isn't in here.
void end(const Ped& p, const char* why, bool faceYou = false);
// Someone who has their back to you turns round.
void turnToYou(const Ped& p);
// An officer takes hold of them this moment, and plays what comes next (arrestscene.cpp).
void taken(const Ped& p);

void tick(double now);
void clear();
void reload();
} // namespace handsup
