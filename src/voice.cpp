// Voice: hold the push-to-talk button (K on the keyboard, View on a pad; lpdfr.ini voice_key / voice_pad) and
// speak. Radio commands go to dispatch ("requesting backup", "show me ten six", "shots fired"...), and while
// someone is in front of you (or the driver you stopped) you talk to them: "license and registration", "step
// out of the vehicle", "hands up", "you're under arrest", and any question on their questions page, said as
// written ("How much have you had to drink tonight?").
//
// Recognition is Windows' own speech recogniser (SAPI, offline), listening only while the button is held, for a
// fixed list of phrases built each time you press it (so it knows the questions for the person you face). The
// recogniser runs on its own thread; what it heard is carried out on the script thread.
// lpdfr.ini: voice = 0 turns it off; voice_min_confidence (0-1, default 0.3).
#include "police.h"
#include "radio.h"

#include <sapi.h>

#include <atomic>
#include <mutex>

namespace voice
{
namespace
{
// SAPI GUIDs written out (no import library), from sapi53.h.
const GUID kClsidInprocReco = {0x41b89b6b, 0x9399, 0x11d2, {0x96, 0x23, 0x00, 0xc0, 0x4f, 0x8e, 0xe6, 0x28}};
const GUID kIidRecognizer = {0xc2b5f241, 0xdaa0, 0x4507, {0x9e, 0x16, 0x5a, 0x1e, 0xaa, 0x2b, 0x7a, 0x5c}};
const GUID kClsidAudioIn = {0xcf3d2e50, 0x53f2, 0x11d2, {0x96, 0x0c, 0x00, 0xc0, 0x4f, 0x8e, 0xe6, 0x28}};
const GUID kClsidTokenCategory = {0xa910187f, 0x0c7a, 0x45ac, {0x92, 0xcc, 0x59, 0xed, 0xaf, 0xb7, 0x7b, 0x53}};
const GUID kIidTokenCategory = {0x2d3d3845, 0x39af, 0x4850, {0xbb, 0xf9, 0x40, 0xb4, 0x97, 0x80, 0x01, 0x1d}};
const GUID kClsidToken = {0xef411752, 0x3736, 0x4cb4, {0x9c, 0x8c, 0x8e, 0xf4, 0xcc, 0xb5, 0x8e, 0xfe}};
const GUID kIidToken = {0x14056589, 0xe16c, 0x11d2, {0xbb, 0x90, 0x00, 0xc0, 0x4f, 0x8e, 0xe6, 0xc0}};
const IID kIidUnknown = {0x00000000, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

// ---- Commands ----
enum Cmd
{
  // radio
  kBackup3,
  kBackup2,
  kSwat,
  kAir,
  kEms,
  kTransport,
  kTow,
  kShots,
  kBusy,
  kAvailable,
  kCode4,
  kRespond,
  kPursuitUnits,
  kStopTraffic,
  kOpenRoad,
  kRadioCount,
  // the person in front of you (100+)
  kPersonBase = 100,
  // questions (1000 + index)
  kQuestionBase = 1000
};

struct RadioCmd
{
  Cmd id;
  std::vector<const char*> phrases;
};
const std::vector<RadioCmd>& radioCmds()
{
  static const std::vector<RadioCmd> k = {
      {kBackup3,
       {"request backup", "requesting backup", "send backup", "I need backup", "backup code three",
        "code three backup", "requesting backup code three", "send me another unit", "requesting additional units"}},
      {kBackup2, {"backup code two", "code two backup", "requesting backup code two", "send a unit code two"}},
      {kSwat, {"request swat", "requesting swat", "send swat", "I need swat", "send the swat team"}},
      {kAir,
       {"request air support", "requesting air support", "air support", "send the helicopter",
        "requesting an air unit", "send air one"}},
      {kEms,
       {"request ems", "requesting ems", "send ems", "request E M S", "requesting E M S", "send E M S", "I need an ambulance", "send an ambulance",
        "requesting medical", "send a medic", "I need a medic"}},
      {kTransport,
       {"request transport", "requesting transport", "send a transport unit", "requesting prisoner transport",
        "I need a transport"}},
      {kTow, {"request a tow", "requesting a tow truck", "send a tow truck", "I need a tow truck"}},
      {kShots, {"shots fired", "shots fired shots fired", "ten ninety nine", "officer needs assistance",
                "officer needs help"}},
      {kBusy, {"ten six", "show me ten six", "show me busy", "I'm busy"}},
      {kAvailable, {"ten eight", "show me ten eight", "show me available", "back in service", "I'm available"}},
      {kCode4,
       {"code four", "show me code four", "all units code four", "release the units", "units can clear",
        "you can clear"}},
      {kRespond,
       {"show me responding", "show me en route", "en route", "responding", "I'll take it", "ten four en route",
        "I'll take the call"}},
      {kPursuitUnits,
       {"in pursuit", "I'm in pursuit", "requesting units for the pursuit", "suspect is fleeing",
        "send pursuit units"}},
      {kStopTraffic, {"stop traffic", "hold traffic", "shut down the road", "block the road"}},
      {kOpenRoad, {"open the road", "resume traffic", "release traffic", "let traffic go"}},
  };
  return k;
}

struct PersonCmd
{
  std::vector<const char*> phrases;
  std::vector<std::string> labels; // labels on the person page, the first one the page has now is run
};
const std::vector<PersonCmd>& personCmds()
{
  static const std::vector<PersonCmd> k = {
      {{"license and registration", "license and registration please", "can I see your ID",
        "can I see your license", "ID please", "identification please", "do you have ID", "let me see your ID", "I D please",
        "can I see your I D"},
       {"Ask for identification"}},
      {{"step out of the vehicle", "step out of the car", "get out of the car", "out of the car",
        "exit the vehicle"},
       {"Order out of the vehicle"}},
      {{"turn off the engine", "shut off the engine", "turn the car off", "kill the engine"}, {"Turn off the engine"}},
      {{"run the plate", "run the plates", "run the registration", "dispatch run a plate"}, {"Run the registration"}},
      {{"search the vehicle", "search the car", "I'm going to search the car"}, {"Search the vehicle"}},
      {{"hands up", "put your hands up", "show me your hands", "let me see your hands"}, {"Hands up"}},
      {{"pat down", "I'm going to pat you down", "turn around", "I'm going to search you"}, {"Pat down"}},
      {{"you're under arrest", "you are under arrest", "put your hands behind your back"}, {"Arrest"}},
      {{"breathalyzer", "blow into this", "I'm going to give you a breathalyzer"}, {"Breathalyzer"}},
      {{"I'll let you off with a warning", "this is just a warning", "I'm giving you a warning"},
       {"Let go with a warning"}},
      {{"you're free to go", "you can go", "have a nice day", "drive safe"}, {"Release"}},
      {{"stop police", "police stop", "stop right there", "pull over", "freeze"}, {"Stop", "Pull over"}},
      {{"follow me", "come with me"}, {"Follow me"}},
      {{"stay here", "wait here", "don't move"}, {"Stay here"}},
      {{"walk with me", "I've got you"}, {"Drag"}},
      {{"get in the car", "get in the vehicle", "watch your head"}, {"Place in your vehicle", "Put in the nearest vehicle"}},
      {{"I'm writing you a ticket", "I'm going to write you a citation", "here's your ticket"}, {"Issue a citation"}},
      {{"I'm taking the cuffs off", "take the cuffs off"}, {"Uncuff"}},
      {{"tow the vehicle", "this car is getting towed"}, {"Tow the vehicle"}},
      {{"I have a few questions", "can I ask you some questions"}, {"Ask questions"}},
  };
  return k;
}

// ---- Recogniser thread ----
struct Phrase
{
  std::wstring text;
  int id;
};
struct Heard
{
  int id;
  float confidence;
  int level; // SAPI's own: -1 low, 0 normal, 1 high
  std::string text;
};

std::mutex g_mx;
std::vector<Phrase> g_grammar;
bool g_grammarNew = false;
std::vector<Heard> g_heard;
std::atomic<bool> g_listen{false}, g_quit{false};
std::atomic<int> g_state{0}; // 0 starting, 1 ready, -1 not available
HANDLE g_thread = nullptr;
std::atomic<bool> g_running{false};
std::string g_failure;

std::wstring widen(const std::string& s)
{
  if (s.empty())
    return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n);
  return w;
}

std::string narrow(const wchar_t* w)
{
  if (!w)
    return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  std::string s(size_t(std::max(0, n - 1)), '\0');
  if (n > 1)
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
  return s;
}

template <typename T> void release(T*& p)
{
  if (p)
    p->Release();
  p = nullptr;
}

void fail(const char* why, HRESULT hr)
{
  std::lock_guard<std::mutex> lock(g_mx);
  g_failure = core::fmt("%s (0x%08lX)", why, (unsigned long)hr);
  g_state = -1;
}

void recogniser()
{
  const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  ISpRecognizer* reco = nullptr;
  ISpObjectTokenCategory* cat = nullptr;
  ISpObjectToken* token = nullptr;
  IUnknown* audio = nullptr;
  ISpRecoContext* ctx = nullptr;
  ISpRecoGrammar* grammar = nullptr;
  HRESULT hr = CoCreateInstance(kClsidInprocReco, nullptr, CLSCTX_ALL, kIidRecognizer, reinterpret_cast<void**>(&reco));
  if (FAILED(hr))
    return fail("no speech recogniser", hr), CoUninitialize();
  // The default recogniser (Windows' desktop speech recognition) and the default microphone.
  wchar_t* id = nullptr;
  if (SUCCEEDED(CoCreateInstance(kClsidTokenCategory, nullptr, CLSCTX_ALL, kIidTokenCategory,
                                 reinterpret_cast<void**>(&cat))) &&
      SUCCEEDED(cat->SetId(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Recognizers", FALSE)) &&
      SUCCEEDED(cat->GetDefaultTokenId(&id)) &&
      SUCCEEDED(CoCreateInstance(kClsidToken, nullptr, CLSCTX_ALL, kIidToken, reinterpret_cast<void**>(&token))) &&
      SUCCEEDED(token->SetId(nullptr, id, FALSE)))
    reco->SetRecognizer(token);
  if (id)
    CoTaskMemFree(id);
  hr = CoCreateInstance(kClsidAudioIn, nullptr, CLSCTX_ALL, kIidUnknown, reinterpret_cast<void**>(&audio));
  if (FAILED(hr) || FAILED(hr = reco->SetInput(audio, TRUE)))
  {
    fail("no microphone", hr);
    release(audio), release(token), release(cat), release(reco);
    CoUninitialize();
    return;
  }
  reco->SetRecoState(SPRST_INACTIVE);
  if (FAILED(hr = reco->CreateRecoContext(&ctx)) || FAILED(hr = ctx->SetNotifyWin32Event()) ||
      FAILED(hr = ctx->SetInterest((1ULL << SPEI_RECOGNITION) | (1ULL << SPEI_RESERVED1) | (1ULL << SPEI_RESERVED2),
                                   (1ULL << SPEI_RECOGNITION) | (1ULL << SPEI_RESERVED1) | (1ULL << SPEI_RESERVED2))) ||
      FAILED(hr = ctx->CreateGrammar(1, &grammar)))
  {
    fail("the recogniser wouldn't start", hr);
    release(grammar), release(ctx), release(audio), release(token), release(cat), release(reco);
    CoUninitialize();
    return;
  }
  SPSTATEHANDLE rule = nullptr;
  grammar->GetRule(L"lpdfr", 1, SPRAF_TopLevel | SPRAF_Active | SPRAF_Dynamic, TRUE, &rule);
  g_state = 1;
  const HANDLE ev = ctx->GetNotifyEventHandle();
  bool listening = false;
  while (!g_quit)
  {
    std::vector<Phrase> fresh;
    bool rebuild = false;
    {
      std::lock_guard<std::mutex> lock(g_mx);
      if (g_grammarNew)
      {
        fresh.swap(g_grammar);
        g_grammarNew = false;
        rebuild = true;
      }
    }
    if (rebuild)
    {
      grammar->SetRuleState(nullptr, nullptr, SPRS_INACTIVE);
      grammar->ClearRule(rule);
      for (const Phrase& p : fresh)
      {
        SPPROPERTYINFO prop = {};
        prop.pszName = L"id";
        prop.ulId = 1;
        prop.vValue.vt = VT_I4;
        prop.vValue.lVal = p.id;
        grammar->AddWordTransition(rule, nullptr, p.text.c_str(), L" ", SPWT_LEXICAL, 1.0f, &prop);
      }
      grammar->Commit(0);
      listening = false; // re-armed below
    }
    const bool want = g_listen;
    if (want != listening)
    {
      listening = want;
      grammar->SetRuleState(nullptr, nullptr, want ? SPRS_ACTIVE : SPRS_INACTIVE);
      reco->SetRecoState(want ? SPRST_ACTIVE : SPRST_INACTIVE);
    }
    WaitForSingleObject(ev, 40);
    SPEVENT e;
    ULONG got = 0;
    while (SUCCEEDED(ctx->GetEvents(1, &e, &got)) && got == 1)
    {
      if (e.eEventId == SPEI_RECOGNITION && e.elParamType == SPET_LPARAM_IS_OBJECT && e.lParam)
      {
        ISpRecoResult* r = reinterpret_cast<ISpRecoResult*>(e.lParam);
        SPPHRASE* ph = nullptr;
        if (SUCCEEDED(r->GetPhrase(&ph)) && ph)
        {
          Heard h;
          h.id = ph->pProperties ? int(ph->pProperties->vValue.lVal) : -1;
          h.confidence = ph->Rule.SREngineConfidence;
          h.level = ph->Rule.Confidence;
          wchar_t* text = nullptr;
          if (SUCCEEDED(r->GetText(SP_GETWHOLEPHRASE, SP_GETWHOLEPHRASE, TRUE, &text, nullptr)) && text)
          {
            h.text = narrow(text);
            CoTaskMemFree(text);
          }
          CoTaskMemFree(ph);
          std::lock_guard<std::mutex> lock(g_mx);
          g_heard.push_back(h);
        }
      }
      // Free what the event holds (SpClearEvent).
      if (e.elParamType == SPET_LPARAM_IS_OBJECT || e.elParamType == SPET_LPARAM_IS_TOKEN)
      {
        if (e.lParam)
          reinterpret_cast<IUnknown*>(e.lParam)->Release();
      }
      else if ((e.elParamType == SPET_LPARAM_IS_POINTER || e.elParamType == SPET_LPARAM_IS_STRING) && e.lParam)
        CoTaskMemFree(reinterpret_cast<void*>(e.lParam));
    }
  }
  reco->SetRecoState(SPRST_INACTIVE);
  release(grammar), release(ctx), release(audio), release(token), release(cat), release(reco);
  if (SUCCEEDED(co))
    CoUninitialize();
}

// ---- Script thread ----
bool g_loaded = false, g_enabled = true;
int g_key = 'K';
WORD g_padButton = 0x0020; // View
float g_minConfidence = 0.3f;
bool g_held = false;
double g_stopAt = 0, g_nextToast = 0;
bool g_reportedState = false;
Ped g_talkingTo;
std::vector<std::string> g_questions;

using PadFn = BOOL (*)(VhPad*);
PadFn padFn()
{
  static PadFn fn = reinterpret_cast<PadFn>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "getPadState"));
  return fn;
}

WORD padBit(const std::string& name)
{
  static const std::pair<const char*, WORD> k[] = {
      {"NONE", 0},       {"DPAD_UP", 0x0001}, {"DPAD_DOWN", 0x0002}, {"DPAD_LEFT", 0x0004}, {"DPAD_RIGHT", 0x0008},
      {"MENU", 0x0010},  {"VIEW", 0x0020},    {"LS", 0x0040},        {"RS", 0x0080},        {"LB", 0x0100},
      {"RB", 0x0200},    {"A", 0x1000},       {"B", 0x2000},         {"X", 0x4000},         {"Y", 0x8000}};
  std::string n = name;
  for (char& c : n)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  for (const auto& b : k)
    if (n == b.first)
      return b.second;
  return 0x0020;
}

void loadSettings()
{
  core::Ini ini;
  ini.load(core::iniPath());
  g_enabled = ini.geti("voice", 1) != 0;
  const std::string key = ini.get("voice_key", "K");
  g_key = key.size() == 1 ? std::toupper(static_cast<unsigned char>(key[0])) : 'K';
  g_padButton = padBit(ini.get("voice_pad", "VIEW"));
  g_minConfidence = float(std::atof(ini.get("voice_min_confidence", "0.3").c_str()));
  g_loaded = true;
}

bool pttHeld()
{
  bool held = g_key && game::gameFocused() && game::keyDown(g_key);
  if (!held && g_padButton && padFn())
  {
    VhPad pad = {};
    if (padFn()(&pad) && (pad.buttons & g_padButton))
      held = true;
  }
  return held && !ui::isOpen();
}

// The phrases for this press: radio always, and the person you face with their questions.
void buildGrammar()
{
  std::vector<Phrase> list;
  for (const RadioCmd& c : radioCmds())
    for (const char* p : c.phrases)
      list.push_back({widen(p), int(c.id)});
  g_talkingTo = contacts::voiceTarget();
  g_questions.clear();
  if (game::exists(g_talkingTo))
  {
    for (size_t i = 0; i < personCmds().size(); ++i)
      for (const char* p : personCmds()[i].phrases)
        list.push_back({widen(p), int(kPersonBase + i)});
    g_questions = contacts::voiceQuestions(g_talkingTo);
    for (size_t i = 0; i < g_questions.size(); ++i)
    {
      std::string q = g_questions[i];
      while (!q.empty() && (q.back() == '?' || q.back() == '.' || q.back() == '!'))
        q.pop_back();
      list.push_back({widen(q), int(kQuestionBase + i)});
    }
  }
  std::lock_guard<std::mutex> lock(g_mx);
  g_grammar.swap(list);
  g_grammarNew = true;
}

void runRadio(int id)
{
  using backup::Type;
  switch (Cmd(id))
  {
  case kBackup3: backup::request(Type::Patrol3); break;
  case kBackup2: backup::request(Type::Patrol2); break;
  case kSwat: backup::request(Type::Swat); break;
  case kAir: backup::request(Type::Air); break;
  case kEms: backup::request(Type::Ems); break;
  case kTransport:
    if (contacts::custodyCount() == 0)
      core::notify("Dispatch: you have no one in custody to transport.");
    else
      transport::request();
    break;
  case kTow: tow::requestLooking(); break;
  case kShots: scene::shotsFired(); break;
  case kBusy: callouts::setBusy(true); break;
  case kAvailable: callouts::setBusy(false); break;
  case kCode4:
    if (backup::count() > 0)
      backup::dismiss();
    else
      radio::say(core::fmt("Copy %s, code four.", radio::callsignSpoken().c_str()));
    break;
  case kRespond:
    if (callouts::pending())
      callouts::accept();
    else
      core::notify("Dispatch: no call waiting for you.");
    break;
  case kPursuitUnits: pursuit::requestUnits(); break;
  case kStopTraffic: scene::stopTraffic(true, 50.f); break;
  case kOpenRoad: scene::stopTraffic(false); break;
  default: break;
  }
}

void carryOut(const Heard& h)
{
  core::log("voice: heard \"%s\" (command %d, confidence %.2f, level %d)", h.text.c_str(), h.id, h.confidence,
            h.level);
  if (h.id < 0 || (h.level < 0 && h.confidence < g_minConfidence))
  {
    ui::toast("Radio", {"(Didn't catch that. Say it again.)"}, 2.5);
    return;
  }
  ui::toast("You", {"\"" + h.text + "\""}, 3.5);
  if (h.id < kRadioCount)
  {
    radio::chirp();
    runRadio(h.id);
    return;
  }
  if (!game::exists(g_talkingTo))
    return;
  if (h.id >= kQuestionBase)
  {
    const size_t i = size_t(h.id - kQuestionBase);
    if (i < g_questions.size() && !contacts::voiceAsk(g_talkingTo, g_questions[i]))
      core::notify("You can't ask them that now.");
    return;
  }
  const size_t i = size_t(h.id - kPersonBase);
  if (i < personCmds().size() && !contacts::voiceAction(g_talkingTo, personCmds()[i].labels))
    core::notify("That can't be done with them right now.");
}
} // namespace

void tick(double now)
{
  if (!g_loaded)
    loadSettings();
  if (!g_enabled)
    return;
  if (!g_thread && !g_quit)
  {
    // The thread holds a reference to this module and lets go of it as its very last step, so a reload never
    // unmaps code it's running (as the radio's sound threads).
    HMODULE self = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&voice::tick), &self))
    {
      g_running = true;
      g_thread = CreateThread(
          nullptr, 0,
          [](LPVOID m) -> DWORD {
            recogniser();
            g_running = false;
            FreeLibraryAndExitThread(static_cast<HMODULE>(m), 0);
            return 0;
          },
          self, 0, nullptr);
      if (!g_thread)
      {
        g_running = false;
        FreeLibrary(self);
        g_quit = true;
      }
    }
  }
  if (!g_reportedState && g_state != 0)
  {
    g_reportedState = true;
    if (g_state == 1)
      core::log("voice: ready (hold %c or the pad's push-to-talk button and speak)", g_key);
    else
    {
      std::lock_guard<std::mutex> lock(g_mx);
      core::log("voice: off: %s", g_failure.c_str());
    }
  }
  if (g_state != 1)
    return;

  const bool held = duty::on() && pttHeld();
  if (held && !g_held)
  {
    buildGrammar();
    g_listen = true;
    radio::chirp();
  }
  if (!held && g_held)
    g_stopAt = now + 0.8; // the end of what you said
  g_held = held;
  if (held && now >= g_nextToast)
  {
    g_nextToast = now + 0.5;
    ui::toast(game::exists(g_talkingTo) ? "Talking" : "Radio", {"Listening..."}, 0.7);
  }
  if (!held && g_listen && now >= g_stopAt)
    g_listen = false;

  std::vector<Heard> heard;
  {
    std::lock_guard<std::mutex> lock(g_mx);
    heard.swap(g_heard);
  }
  for (const Heard& h : heard)
    carryOut(h);
}

void shutdown(bool wait)
{
  g_quit = true;
  g_listen = false;
  // Before a reload (outside the loader lock): let the recogniser close the microphone and finish.
  for (int waited = 0; wait && g_running && waited < 2000; waited += 10)
    Sleep(10);
  if (g_thread)
  {
    CloseHandle(g_thread);
    g_thread = nullptr;
  }
}

void reload()
{
  g_loaded = false;
}
} // namespace voice
