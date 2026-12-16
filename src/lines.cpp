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
// A speech context's hash: the game's name hash of the line name without its last mixing step (checked
// against VISE's heard contexts: "generic_greet" -> 0x9C023ECA).
uint32_t contextHash(const char* name)
{
  uint32_t h = 0;
  for (const char* c = name; *c; ++c)
  {
    h += uint8_t(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
    h += h << 10;
    h ^= h >> 6;
  }
  return h;
}

enum class Kind
{
  Greet,
  Thanks,
  Bye,
  Insult,
  Taunt,
  Fear,
  Curt,
  None
};

// Candidate lines for each kind: the contexts VISE heard first, then common names to try. The game only
// plays some of them through its speech native; which ones is learned as people talk.
const std::vector<uint32_t>& candidates(Kind k)
{
  static std::vector<std::vector<uint32_t>> table;
  if (table.empty())
  {
    auto list = [](std::initializer_list<uint32_t> known, std::initializer_list<const char*> names) {
      std::vector<uint32_t> v(known);
      for (const char* n : names)
      {
        const uint32_t h = contextHash(n);
        if (std::find(v.begin(), v.end(), h) == v.end())
          v.push_back(h);
      }
      return v;
    };
    using namespace game::speech;
    table.push_back(list({kGreetFriendly, kGreet}, {"generic_hi", "generic_hello", "generic_howsitgoing",
                                                     "generic_how_are_you", "chat_state", "hi", "hello", "greet"}));
    table.push_back(list({kThanks}, {"generic_thanks", "generic_thank_you", "thanks", "thank_you", "generic_cheers"}));
    table.push_back(list({kBye}, {"generic_bye", "generic_goodbye", "bye", "goodbye", "generic_see_you"}));
    table.push_back(list({kInsult}, {"generic_insult_high", "generic_insult_med", "generic_insult", "generic_curse_high",
                                     "generic_curse_med", "generic_curse", "generic_fuck_you", "insult", "curse",
                                     "provoke_generic", "provoke"}));
    table.push_back(list({kTaunt, kCheer}, {"generic_taunt", "taunt", "generic_war_cry", "fight"}));
    table.push_back(list({}, {"generic_frightened_high", "generic_frightened_med", "generic_frightened",
                              "generic_shocked_high", "generic_shocked_med", "generic_shocked", "shocked", "scared",
                              "frightened", "generic_surrender", "surrender", "generic_panic", "panic"}));
    table.push_back(list({}, {"generic_yes", "generic_no", "generic_whatever", "whatever", "generic_ok", "ok"}));
  }
  static const std::vector<uint32_t> none;
  return k == Kind::None ? none : table[size_t(k)];
}

Kind kindFor(Line l, int mood)
{
  const bool hostile = mood >= 2;
  switch (l)
  {
  case Line::PulledOver:
  case Line::Stopped: return hostile ? Kind::Insult : Kind::Greet;
  case Line::HandsUp: return hostile ? Kind::Insult : Kind::Fear;
  case Line::Arrested: return hostile ? Kind::Insult : Kind::Fear;
  case Line::Cited: return hostile ? Kind::Insult : Kind::Bye;
  case Line::Warned:
  case Line::Released: return hostile ? Kind::Bye : Kind::Thanks;
  case Line::Fleeing: return hostile ? Kind::Taunt : Kind::Fear;
  case Line::Fighting: return hostile ? Kind::Taunt : Kind::Insult;
  case Line::Surrender: return Kind::Fear;
  case Line::PatDown:
  case Line::OrderedOut:
  case Line::Breathalyzer: return hostile ? Kind::Insult : Kind::Curt;
  case Line::EngineOff: return Kind::Curt;
  case Line::Booked: return hostile ? Kind::Insult : Kind::Fear;
  case Line::TransportOfficer: return Kind::None;
  case Line::TransportArrive:
  case Line::BackupOfficer: return Kind::Greet;
  }
  return Kind::None;
}

struct Score
{
  int played = 0, refused = 0;
};
std::vector<std::pair<uint32_t, Score>> g_scores;

Score& score(uint32_t ctx)
{
  for (auto& s : g_scores)
    if (s.first == ctx)
      return s.second;
  g_scores.push_back({ctx, Score{}});
  return g_scores.back().second;
}

// Says a line of this kind in the ped's own voice: lines the game played before first, then one untried
// candidate. FALSE when the game played nothing.
bool gameLine(const Ped& p, Kind k)
{
  const std::vector<uint32_t>& list = candidates(k);
  std::vector<uint32_t> known, untried;
  for (uint32_t c : list)
  {
    const Score& s = score(c);
    if (s.played > 0)
      known.push_back(c);
    else if (s.refused < 3)
      untried.push_back(c);
  }
  // A random known one (variety), then one new candidate.
  if (!known.empty())
  {
    const uint32_t c = known[size_t(core::randInt(0, int(known.size()) - 1))];
    if (game::speak(p, c, game::me()))
    {
      ++score(c).played;
      return true;
    }
  }
  if (!untried.empty())
  {
    const uint32_t c = untried.front();
    if (game::speak(p, c, game::me()))
    {
      ++score(c).played;
      core::log("speech: context %08X plays", c);
      return true;
    }
    ++score(c).refused;
  }
  return false;
}
}

void react(const Ped& p, Line l)
{
  if (!game::exists(p) || game::dead(p))
    return;
  const int mood = game::isCop(p) ? 0 : persona::of(p).attitude;
  if (pedVoices == 0)
  {
    // The game's own voice when it has a line for this; otherwise LPDFR's line in a Windows voice.
    const Kind k = kindFor(l, mood);
    if (k != Kind::None && gameLine(p, k))
      return;
    pedSay(p, line(l, mood), true);
    return;
  }
  pedSay(p, line(l, mood));
}
}
