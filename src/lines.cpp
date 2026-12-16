// What people say out loud during a contact. Three moods per moment: calm, nervous, hostile.
#include "police.h"
#include "radio.h"

namespace radio
{
namespace
{
struct Set
{
  Line line;
  std::vector<const char*> calm, nervous, hostile;
};

const std::vector<Set>& sets()
{
  static const std::vector<Set> k = {
      {Line::PulledOver,
       {"Evening, officer. Is there a problem?", "Hi, officer. What seems to be the trouble?",
        "Sorry, was I going too fast?"},
       {"Oh man... hi, officer. Did I do something wrong?", "Is everything okay, officer?",
        "I wasn't speeding, I swear."},
       {"What now? I was doing the speed limit.", "Seriously? You've got nothing better to do?",
        "Am I being detained, or what?"}},
      {Line::Stopped,
       {"Sure, officer. What's going on?", "Okay. How can I help you?", "No problem, what do you need?"},
       {"Uh... yeah? What's this about?", "I didn't do anything, I promise.", "Is this about something?"},
       {"Why are you stopping me?", "I know my rights.", "Make it quick, I've got places to be."}},
      {Line::HandsUp,
       {"Okay, okay, my hands are up.", "Alright, I'm not doing anything."},
       {"Don't shoot! Please!", "My hands are up, my hands are up!"},
       {"Fine! Happy now?", "This is harassment, man."}},
      {Line::Arrested,
       {"Wait, what? This has to be a mistake.", "Okay... can I call my lawyer?"},
       {"No, no, no, please, I can't go to jail!", "I'm sorry, I'm sorry, I'll cooperate."},
       {"You're making a big mistake.", "Get your hands off me!", "I want a lawyer, now."}},
      {Line::Cited,
       {"Alright. Thank you, officer.", "Okay, I understand. Have a good one."},
       {"Okay... thanks. I'll be more careful.", "Right. Okay. Sorry about that."},
       {"Whatever. I'll see you in court.", "Great. Thanks for nothing."}},
      {Line::Warned,
       {"Thank you, officer, I appreciate it.", "Thanks, I'll be more careful."},
       {"Oh, thank you. Thank you so much.", "Really? Thanks, officer."},
       {"Yeah, yeah. Can I go now?", "Wow. Generous."}},
      {Line::Released,
       {"Have a good day, officer.", "Take care, officer."},
       {"Okay... thanks.", "So I can go? Okay. Thanks."},
       {"Finally.", "About time."}},
      {Line::Fleeing,
       {"Not today!"},
       {"I'm not going back!", "Oh no, no, no!"},
       {"You'll never catch me!", "Later, pig!", "Catch me if you can!"}},
      {Line::Fighting,
       {"Back off!"},
       {"Stay away from me!", "Don't touch me!"},
       {"Come on then!", "You want some?", "Get away from me!"}},
      {Line::Surrender,
       {"Okay! Okay! I give up!"},
       {"Don't shoot! I give up!", "Please, I'm done, I'm done!"},
       {"Alright! Alright! I'm done.", "Fine, you got me."}},
      {Line::PatDown,
       {"Go ahead, I've got nothing.", "Sure, no problem."},
       {"Uh... okay. Careful.", "There's nothing on me, really."},
       {"I don't consent to this.", "Watch your hands."}},
      {Line::OrderedOut,
       {"Okay, getting out.", "Sure, officer."},
       {"Why do I have to get out?", "Okay, okay, I'm getting out."},
       {"This is ridiculous.", "Fine, I'm getting out."}},
      {Line::EngineOff,
       {"Sure.", "Engine's off."},
       {"Okay, it's off.", "Turning it off now."},
       {"There. Happy?", "Whatever you say."}},
      {Line::Breathalyzer,
       {"Sure, I haven't been drinking.", "Okay, go ahead."},
       {"Do I have to? Okay...", "I only had one, I swear."},
       {"I refuse. Actually, fine.", "This is a waste of time."}},
      {Line::Booked,
       {"Can I make my phone call now?"},
       {"How long will I be in here?"},
       {"I'll be out by tomorrow."}},
      {Line::TransportOfficer,
       {"Alright, come with me. Watch your head.", "Let's go, partner. Into the car.", "Easy now. This way."},
       {"Alright, come with me. Watch your head."},
       {"Let's go. Don't make this harder than it has to be."}},
      {Line::TransportArrive,
       {"Transport unit. Who've you got for me?", "Evening. I'll take them off your hands.",
        "Transport's here. Let's get them loaded."},
       {"Transport unit. Who've you got for me?"},
       {"Transport's here."}},
      {Line::BackupOfficer,
       {"I'm here. What do you need?", "Backup on scene.", "Right behind you, officer."},
       {"I'm here. What do you need?"},
       {"Backup on scene."}},
  };
  return k;
}
}

std::string line(Line l, int attitude)
{
  for (const Set& s : sets())
    if (s.line == l)
    {
      const std::vector<const char*>& pool = attitude >= 2 ? s.hostile : attitude == 1 ? s.nervous : s.calm;
      const std::vector<const char*>& use = pool.empty() ? s.calm : pool;
      if (use.empty())
        return std::string();
      return use[size_t(core::randInt(0, int(use.size()) - 1))];
    }
  return std::string();
}

namespace
{
// The game's own line for a moment, in the person's mood: 0 when the game has nothing that fits.
uint32_t contextFor(Line l, int mood)
{
  using namespace game::speech;
  const bool hostile = mood >= 2;
  switch (l)
  {
  case Line::PulledOver:
  case Line::Stopped: return hostile ? kInsult : mood == 1 ? kGreet : kGreetFriendly;
  case Line::HandsUp: return hostile ? kInsult : 0;
  case Line::Arrested: return hostile ? kInsult : 0;
  case Line::Cited: return hostile ? kInsult : kBye;
  case Line::Warned: return hostile ? kBye : kThanks;
  case Line::Released: return hostile ? kBye : kThanks;
  case Line::Fleeing: return kTaunt;
  case Line::Fighting: return hostile ? kTaunt : kInsult;
  case Line::Surrender: return 0;
  case Line::PatDown: return hostile ? kInsult : 0;
  case Line::OrderedOut: return hostile ? kInsult : 0;
  case Line::EngineOff: return 0;
  case Line::Breathalyzer: return hostile ? kInsult : 0;
  case Line::Booked: return hostile ? kInsult : 0;
  case Line::TransportOfficer: return 0;
  case Line::TransportArrive: return kGreetFriendly;
  case Line::BackupOfficer: return kGreetFriendly;
  }
  return 0;
}
}

void react(const Ped& p, Line l)
{
  if (!game::exists(p) || game::dead(p))
    return;
  const int mood = game::isCop(p) ? 0 : persona::of(p).attitude;
  if (pedVoices == 0)
  {
    // The game's own voice: the ped says a line of its own kind, in its own voice.
    if (const uint32_t ctx = contextFor(l, mood))
      game::speak(p, ctx, game::me());
    return;
  }
  pedSay(p, line(l, mood));
}
}
