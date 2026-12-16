// What you can ask someone, and what they answer. The questions follow the situation (a traffic stop, a
// stop on foot, someone in custody, the call that brought you there) and the answers follow the person:
// their record, their car, what they did, their mood, and whether they have something to hide (then they
// lie, badly when nervous, flatly when hostile). The same person gives the same answers.
#include "police.h"

namespace questions
{
namespace
{
uint64_t g_seed = 0;

// One of the options, the same one every time for this person and question.
const char* one(std::initializer_list<const char*> options, uint64_t salt)
{
  const uint64_t s = core::mix64(g_seed ^ salt);
  const size_t n = options.size();
  return *(options.begin() + long(s % n));
}

std::string uh(const std::string& s, bool nervous)
{
  return nervous ? "Uh... " + s : s;
}
}

std::vector<Question> forPed(const Ped& p, bool stopped, bool custody, const Vehicle& car)
{
  std::vector<Question> q;
  if (!game::exists(p))
    return q;
  g_seed = core::mix64(p.a ^ core::mix64(p.b));
  const persona::Record r = persona::of(p);
  const persona::Conduct c = persona::conduct(p);
  const bool hasCar = game::exists(car);
  const persona::VehicleRecord v = hasCar ? persona::vehicle(car, p) : persona::VehicleRecord{};
  const std::string call = callouts::reasonFor(p);
  const bool calm = r.attitude == 0, nervous = r.attitude == 1, hostile = r.attitude == 2;
  const bool drunk = r.bac >= 0.08f, buzzed = r.bac > 0.f;
  const bool hiding = r.contraband || !r.warrant.empty() || v.stolen || v.contraband;
  const bool wallet = std::find(r.pockets.begin(), r.pockets.end(), std::string("Wallet")) != r.pockets.end();

  auto add = [&](const char* text, std::string answer) { q.push_back({text, answer}); };

  // ---- About the call that brought you here ----
  if (call == "assault" || call == "domestic")
    add("What happened here?",
        hostile ? one({"Nothing happened. Mind your business.", "They had it coming."}, 1)
                : nervous ? one({"It was just an argument, it got out of hand.", "They started it, I swear!"}, 1)
                          : one({"Look, we had a disagreement. It's over now.", "I was defending myself."}, 1));
  else if (call == "fight")
    add("Who started this?", one({"Not me! Ask them!", "They jumped me first.", "It's nothing, we're friends."}, 2));
  else if (call == "suspicious" || call == "trespass")
    add("What are you doing here?",
        hostile ? "Last I checked it's a free country."
                : uh(one({"Just waiting for a friend.", "I was taking a shortcut.", "Looking for my dog."}, 3), nervous));
  else if (call == "shoplifter")
    add("Did you take anything from the store?",
        r.contraband || nervous ? uh(one({"No! I paid for everything.", "I don't know what you're talking about."}, 4), true)
                                : hostile ? "Prove it." : "No, I didn't even go in.");
  else if (call == "drunk")
    add("How much have you had to drink tonight?",
        drunk ? one({"Just a few... beers. Maybe six.", "I'm fine! I'm totally fine.", "Not enough, man!"}, 5)
              : "Barely anything, honest.");
  else if (call == "stolen")
    add("Whose car is this?", v.stolen ? uh(one({"My cousin's. He lets me drive it.", "A friend lent it to me.",
                                                 "I bought it last week, I don't have the papers yet."},
                                                6),
                                            true)
                                       : "It's mine.");
  else if (call == "hitrun")
    add("Did you hit another car back there?",
        hostile ? "I didn't hit anything." : uh(one({"I didn't feel anything!", "No, that wasn't me."}, 7), nervous));
  else if (call == "reckless" || call == "racing")
    add("Why were you driving like that?",
        hostile ? "Like what?" : one({"I'm late for work.", "Sorry, I didn't realize how fast I was going.",
                                      "Someone was chasing me!"},
                                     8));
  else if (call == "shots" || call == "armed")
    add("Where's the gun?", r.armed ? (hostile ? "What gun?" : uh("I... I don't have a gun.", true))
                                    : "I don't have a gun! Search me!");
  else if (call == "warrant")
    add("Did you know there's a warrant out for you?",
        hostile ? "So what?" : nervous ? "Oh no... I thought that got dropped." : "A warrant? For what?");
  else if (call == "officer")
    add("Why did you attack that officer?", hostile ? "He put his hands on me first." : "I panicked, okay?");

  // ---- In custody ----
  if (custody)
  {
    add("Do you understand your rights?",
        hostile ? "I want a lawyer. I'm not saying anything else." : calm ? "Yes, I understand." : "Yeah... yeah, I get it.");
    if (c.fled || c.fledVehicle)
      add("Why did you run?", hiding ? uh(one({"I panicked.", "I didn't want to go back to jail."}, 9), nervous)
                                     : one({"I don't know, I just freaked out.", "I thought you were someone else."}, 9));
    if (c.fought)
      add("Why did you fight me?", hostile ? "You grabbed me!" : "I'm sorry, I wasn't thinking.");
    add("Anything you want to tell me?",
        hostile ? "Nope."
        : !r.warrant.empty() ? uh("I know about the warrant. I was going to turn myself in.", nervous)
        : r.contraband ? (nervous ? "The stuff in my pocket isn't mine. I'm holding it for a friend." : "No.")
                       : "I didn't do anything wrong.");
    add("Are you hurt? Do you need a doctor?",
        c.fought ? one({"My wrist hurts from the cuffs.", "My head... you hit me pretty hard."}, 10) : "No, I'm fine.");
    add("Is there anyone you want us to call?",
        one({"My mom. Please call my mom.", "My lawyer.", "No one.", "My girlfriend, she'll be worried."}, 11));
    return q;
  }

  // ---- Traffic stop ----
  if (hasCar)
  {
    add("Do you know why I stopped you?",
        hostile ? one({"You tell me. I wasn't doing anything.", "Because you people have nothing better to do?"}, 12)
        : nervous ? one({"N-no... did I do something wrong?", "Was it the light? I swear it was yellow."}, 12)
                  : one({"Was I going a little fast? Sorry about that.", "Is my tail light out again?"}, 12));
    add("License and registration, please.",
        r.license == "None" ? uh(one({"I... left my license at home.", "I don't have it on me."}, 13), true)
        : r.license == "Suspended" ? uh("Here. It, uh, might have an issue.", nervous)
        : r.license == "Expired" ? "Here you go. I've been meaning to renew it."
        : v.registration != "Valid" ? "Here's my license. The registration's... somewhere in the glovebox."
                                    : "Here you go, officer.");
    add("Is this your vehicle?",
        v.ownerIsDriver ? "Yes, it's mine."
        : v.stolen ? uh(one({"It's my cousin's.", "A friend lent it to me."}, 14), true)
                   : one({"It's my mom's car.", "It's my friend's. He knows I have it.", "My boyfriend's."}, 14));
    add("Where are you coming from?",
        drunk ? one({"A friend's place. We had a couple drinks.", "Just the bar down the road."}, 15)
              : one({"Work.", "The gym.", "My sister's house.", "The store."}, 15));
    add("Where are you headed?",
        hostile ? "That's none of your business."
                : uh(one({"Home.", "Picking up my kid.", "To a friend's place in Vice City.", "Just driving around."}, 16),
                     nervous));
    add("How fast do you think you were going?",
        hostile ? "The speed limit." : one({"Maybe a little over?", "I wasn't really looking.", "The speed limit, I think."}, 17));
    add("Have you had anything to drink?",
        drunk ? (nervous || hostile ? "No. Well... maybe two beers. Hours ago." : "Just a couple of beers with dinner.")
        : buzzed ? "One drink, a while back." : hostile ? "No. Am I being detained?" : "No, nothing at all.");
    add("Anything in the car I should know about?",
        v.contraband || r.contraband ? (hostile ? "No. And you're not looking." : uh("No... nothing. Why?", true))
                                     : "No, nothing.");
    add("Any weapons in the vehicle?",
        r.armed ? (nervous ? "There's... there's a gun in the glovebox. It's legal, I think." : "No.") : "No weapons.");
    add("Mind if I search the vehicle?",
        hostile ? "I don't consent to any searches."
        : hiding ? uh("I'd rather you didn't. I'm in a hurry.", nervous) : "Go ahead, I've got nothing to hide.");
  }
  else
  {
    // ---- On foot ----
    add("What are you up to today?",
        hostile ? "Minding my own business. You should try it."
                : uh(one({"Just walking home.", "Heading to the store.", "Waiting for the bus.", "Getting some air."}, 18),
                     nervous));
    add("Do you live around here?",
        one({"Yeah, a few blocks that way.", "No, I'm visiting a friend.", "I just moved here.", "Not far."}, 19));
    add("Do you have any ID on you?",
        wallet ? (hostile ? "Why do you need it?" : "Yeah, it's in my wallet.") : "No, I left it at home.");
    add("Anything on you I should know about? Needles, knives?",
        r.armed ? (nervous ? "I... I have a knife. For protection." : "No.")
        : r.contraband ? uh("No. Nothing.", true) : "No, nothing.");
    add("Have you been drinking or using anything?",
        drunk ? "Maybe a little. I'm not driving!" : buzzed ? "One beer." : "No.");
    add("Mind if I search you?",
        hostile ? "Yeah, I mind." : hiding ? uh("Do you have to?", true) : "Go ahead.");
  }
  if (stopped || !call.empty())
    add("Do you have any warrants?", !r.warrant.empty() ? uh("I don't think so.", nervous || hostile) : "No, never been in trouble.");
  return q;
}
}
