#include "eleven.h"

#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <set>

namespace eleven
{
namespace
{
SRWLOCK g_lock = SRWLOCK_INIT;
// The most expressive of ElevenLabs' quick models (under a second a line), at the price of the plain one that was used
// before, which it falls back to on an account that can't have it.
constexpr const char* kModel = "eleven_v4_turbo";
constexpr const char* kPlainModel = "eleven_flash_v2_5";
std::string g_key, g_model = kModel, g_dispatcher, g_mine;
struct Voice
{
  std::string id;
  int age = 0;         // 1 young, 2 middle-aged, 3 old, 0 not said
  bool plain = false;  // recorded talking, not reading an advertisement or a book
};
std::vector<Voice> g_male, g_female;       // named in lpdfr.ini
std::vector<Voice> g_accountMen, g_accountWomen; // the account's own: only read when the library can't be used
std::set<std::string> g_gone;              // voices ElevenLabs doesn't have any more, or not for this account
bool g_library = true;
bool g_libraryWorks = false;               // one of them has spoken: a refusal is about that voice, not about the plan
std::set<std::string> g_ready;             // the library's that have spoken on this account: they answer at once
struct Met
{
  std::string voice;
  uint64_t when = 0;
};
std::map<uint64_t, Met> g_met;             // the people you've heard: who has which voice
std::map<std::string, uint64_t> g_heardAt; // when each voice was last somebody's (g_turn)
uint64_t g_turn = 0;
bool g_on = true, g_listed = false;
volatile LONG g_fails = 0; // in a row; from 3 on ElevenLabs rests for a while after each
std::atomic<ULONGLONG> g_restUntil{0};     // GetTickCount64: no speech asked for before this
std::atomic<ULONGLONG> g_listAgainAt{0};   // nor the account's voices, after that failed
constexpr ULONGLONG kRestMs = 5 * 60 * 1000, kRestRefusedMs = 30 * 60 * 1000; // the longer: a wrong key, no credits
SRWLOCK g_listLock = SRWLOCK_INIT;         // one thread at a time asks for the list, the other waits for it
unsigned g_settings = 0;                   // counts load(): a list asked for with the old key isn't kept
int g_cacheMb = 300;                       // voice_cache_mb: the saved lines kept on disk (0: no limit)
int g_takes = 3;                           // voice_takes: how often a line is recorded, so it isn't the same each time
std::map<uint64_t, int> g_lastTake;        // the one heard last

struct Locked
{
  explicit Locked(bool write) : w(write)
  {
    w ? AcquireSRWLockExclusive(&g_lock) : AcquireSRWLockShared(&g_lock);
  }
  ~Locked()
  {
    w ? ReleaseSRWLockExclusive(&g_lock) : ReleaseSRWLockShared(&g_lock);
  }
  bool w;
};

std::vector<Voice> splitList(const std::string& s)
{
  std::vector<Voice> out;
  std::string cur;
  for (char c : s + ",")
    if (c == ',' || c == ' ' || c == ';')
    {
      if (!cur.empty())
        out.push_back({cur, 0, true});
      cur.clear();
    }
    else
      cur += c;
  return out;
}

std::wstring widen(const std::string& s)
{
  if (s.empty())
    return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), &w[0], n);
  return w;
}

std::string jsonEscape(const std::string& s)
{
  std::string out;
  for (unsigned char c : s)
  {
    if (c == '"' || c == '\\')
      out += '\\', out += char(c);
    else if (c == '\n')
      out += "\\n";
    else if (c < 0x20)
      out += ' ';
    else
      out += char(c);
  }
  return out;
}

// One HTTPS request to api.elevenlabs.io. The status code, 0 when it never got an answer.
int request(const wchar_t* verb, const std::wstring& path, const std::string& body, std::string* out)
{
  int status = 0;
  HINTERNET s = WinHttpOpen(L"LPDFR", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                            WINHTTP_NO_PROXY_BYPASS, 0);
  if (!s)
    return 0;
  WinHttpSetTimeouts(s, 5000, 5000, 8000, 15000);
  HINTERNET c = WinHttpConnect(s, L"api.elevenlabs.io", INTERNET_DEFAULT_HTTPS_PORT, 0);
  HINTERNET r = c ? WinHttpOpenRequest(c, verb, path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                  : nullptr;
  if (r)
  {
    std::string key;
    {
      Locked l(false);
      key = g_key;
    }
    const std::wstring headers = L"xi-api-key: " + widen(key) + L"\r\nContent-Type: application/json\r\n";
    if (WinHttpSendRequest(r, headers.c_str(), DWORD(-1), body.empty() ? nullptr : const_cast<char*>(body.data()),
                           DWORD(body.size()), DWORD(body.size()), 0) &&
        WinHttpReceiveResponse(r, nullptr))
    {
      DWORD code = 0, len = sizeof(code);
      WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code,
                          &len, WINHTTP_NO_HEADER_INDEX);
      status = int(code);
      bool whole = true;
      for (;;)
      {
        DWORD avail = 0;
        whole = WinHttpQueryDataAvailable(r, &avail) != FALSE;
        if (!whole || avail == 0)
          break;
        const size_t at = out->size();
        out->resize(at + avail);
        DWORD got = 0;
        whole = WinHttpReadData(r, &(*out)[at], avail, &got) != FALSE;
        out->resize(at + (whole ? got : 0));
        if (!whole)
          break;
      }
      // The connection broke off half way: no answer. (Half a line would be saved, and said cut off from then on.)
      if (!whole && status == 200)
      {
        status = 0;
        out->clear();
      }
    }
    WinHttpCloseHandle(r);
  }
  if (c)
    WinHttpCloseHandle(c);
  WinHttpCloseHandle(s);
  return status;
}

bool refused(int status)
{
  return status >= 400 && status < 500 && status != 408 && status != 429;
}

// One of a voice's labels ("accent", "gender"...), in lower case.
std::string labelOf(const std::string& labels, const char* key)
{
  const std::string k = std::string("\"") + key + "\"";
  size_t at = labels.find(k);
  if (at == std::string::npos || (at = labels.find(':', at + k.size())) == std::string::npos)
    return {};
  at = labels.find_first_not_of(" \t\r\n", at + 1);
  if (at == std::string::npos || labels[at] != '"')
    return {};
  const size_t end = labels.find('"', at + 1);
  std::string out = end == std::string::npos ? std::string() : labels.substr(at + 1, end - at - 1);
  for (char& c : out)
    c = char(tolower(static_cast<unsigned char>(c)));
  return out;
}

bool american(const std::string& accent)
{
  if (accent.find("latin") != std::string::npos || accent.find("south american") != std::string::npos ||
      accent.find("central american") != std::string::npos)
    return false;
  return accent.find("american") != std::string::npos || accent == "en-us" || accent == "us" || accent == "us-southern";
}

// Real people, recorded talking as they talk, out of ElevenLabs' library: Americans from the Midwest, Texas, the South and
// California. (ElevenLabs' own voices, the ones everybody knows as "the AI voice", are gone from January 2027 besides.)
// Chosen by measuring radio lines: low, even, no sing-song. A plan without the library uses the account's voices instead.
// (Not in them any more, because you hear the room they were recorded in: Matthew fSHiJZJRjTucPUkdq8tm, Robert
// jCj7JUP0daRIatUBw9fw, Lucia EkpXPRVw7LERkOks6f1W. The women who sounded like a studio: Dr Jackie KR3F14pDaNmDXXRLUgx3,
// Ava acEJdA1FtEuGPjGmYhtp, Leah 5xZj4vEjtKaYKe3vCreA. What little the others have, dryvoice.h takes out.)
const std::vector<Voice> kRealMen = {
    // young: Cody, Collin, Asim, Ricky, Michael, Fernando, Mahonri, Dan
    {"m1adptG8JkE4itNQ4Tyh", 1, true}, {"P8dns5xtvcolgwsr50mm", 1, true}, {"I869rxjHrtHMdxuJavfH", 1, true},
    {"x9G2ivoqdzPgvaOC8XUa", 1, true}, {"qfvcNEsagSiZ5izE2aXS", 1, true}, {"hjUL1w8SxQEMlgoUzsuE", 1, true},
    {"grITuusummi07oaR6otU", 1, true}, {"1cuDPO8sIMatoOE4Z2Zv", 1, true},
    // middle-aged: Spencer, Alex Abell (you), Jacob, Mark, Warfield, Chase, Marco, Hank, Allan, Chuck, Phil, Mike, Jerry
    {"hpWfoXefHghbDNXYhcjN", 2, true}, {"EZtNqKTCcOKSfk3p96zM", 2, true}, {"MLmBbCIDVDZvIlWwWvFk", 2, true},
    {"dI86NuM8tNJHpz7JnltZ", 2, true}, {"uXHFEl01erlWtOMMjoQG", 2, true}, {"skPipUX0oSF19dl5XEpr", 2, true},
    {"CXAc4DNZL6wonQQNlNgZ", 2, true}, {"KvaCHcJoMXfOzwtsULOZ", 2, true}, {"AF4eThECdzNpQB97cNFv", 2, true},
    {"IXa3pM2v3YjF2UVeGPGR", 2, true}, {"gYr8yTP0q4RkX1HnzQfX", 2, true}, {"DwEFbvGTcJhAk9eY9m0f", 2, true},
    {"UZvBfqEdvCFLqsBOo9Zr", 2, true},
    // old: Wallace, Shelton, Jim, Joseph
    {"Q0tU1VWx2CaZztXlB5Cp", 3, true}, {"BqrxDT5WoicVMMk115Ui", 3, true}, {"GwgxNQwmgtBTVysWUO5t", 3, true},
    {"TTyZrDYo6LQowrH8mixJ", 3, true}};
const std::vector<Voice> kRealWomen = {
    // young: Courtney, Alesha, Krysti, Nylo, Mia, Kaylee
    {"xd8j2LFPw16XKmJ5qeBK", 1, true}, {"g2ojWlDmz1i80BHVnl6v", 1, true}, {"uTwFpJfcJ2BPrjaTIqlc", 1, true},
    {"GbDIo39THauInuigCmPM", 1, true}, {"qjuLAJDfQb9pT33FphKb", 1, true}, {"Mq1xODcoHXXzYXUO0ImV", 1, true},
    // middle-aged: Jill (the dispatcher), Christine (you, as a woman), Aj, Michelle, Sabrina, Lovelorne, Jessie, Kayes
    {"coGBjiDSBfC2iRSxO4Nx", 2, true}, {"u8qCcf2br17RVf03Ffdn", 2, true}, {"BymAx8YD81wvIkXnlwc8", 2, true},
    {"U7bLNB06JclWztyVpCkJ", 2, true}, {"mHPpgPSVrgsh61IlrDeD", 2, true}, {"2SDOyAIb28ML65WVyDZe", 2, true},
    {"0lyV68Aacjmcsjj9LO1q", 2, true}, {"bzC1wbZuXc4kn5vmuQgN", 2, true},
    // old: Jane, Carol, Empress
    {"aIu5oHglU5AHNc2x0AZu", 3, true}, {"5u41aNhyCU6hXOcjPPv0", 3, true}, {"MHPwHxLx0nmGIb5Jnbly", 3, true}};
// ElevenLabs' own American voices, on every account till the end of 2026: for one whose list has none.
const std::vector<Voice> kAmericanMen = {{"CwhRBWXzGAHq8TQ4Fs17", 2}, {"TX3LPaxmHKxFdv7VOQHJ", 1}, {"bIHbv24MWmeRgasZH58o", 1},
                                         {"cjVigY5qzO86Huf0OWal", 2}, {"iP95p4xoKVk53GoZ742B", 2}, {"nPczCjzI2devNBz1zQrb", 2},
                                         {"pqHfZKP75CvOlQylNhV4", 3}};
const std::vector<Voice> kAmericanWomen = {{"EXAVITQu4vr4xnSDxMaL", 1}, {"FGY2WhTYpPnrIDTdsKH5", 1}, {"XrExE9yKIg1WjnnlVkGX", 2},
                                           {"cgSgspJ2msm6clMCkdW9", 1}, {"hpp4J3VqNfWAUOO0d1Us", 2}};
// The dispatcher's: the flattest of them, first one there is.
const char* const kDispatchers[] = {"coGBjiDSBfC2iRSxO4Nx", "U7bLNB06JclWztyVpCkJ", "u8qCcf2br17RVf03Ffdn",
                                    "EXAVITQu4vr4xnSDxMaL", "hpp4J3VqNfWAUOO0d1Us", "XrExE9yKIg1WjnnlVkGX"};
// Yours: low and down to earth, with the South in it.
const std::vector<const char*> kOfficerMen = {"EZtNqKTCcOKSfk3p96zM", "MLmBbCIDVDZvIlWwWvFk", "hpWfoXefHghbDNXYhcjN",
                                               "iP95p4xoKVk53GoZ742B", "nPczCjzI2devNBz1zQrb", "pNInz6obpgDQGcFmaJgB", "CwhRBWXzGAHq8TQ4Fs17"};
const std::vector<const char*> kOfficerWomen = {"u8qCcf2br17RVf03Ffdn", "0lyV68Aacjmcsjj9LO1q",
                                                 "hpp4J3VqNfWAUOO0d1Us", "XrExE9yKIg1WjnnlVkGX", "EXAVITQu4vr4xnSDxMaL"};

bool fromLibrary(const std::string& id)
{
  for (const auto* list : {&kRealMen, &kRealWomen})
    for (const Voice& v : *list)
      if (v.id == id)
        return true;
  return false;
}

// The American voices in your account, by the gender ElevenLabs labels them with.
void listVoices()
{
  struct Turn
  {
    Turn() { AcquireSRWLockExclusive(&g_listLock); }
    ~Turn() { ReleaseSRWLockExclusive(&g_listLock); }
  } turn;
  unsigned settings = 0;
  {
    Locked l(false);
    if (g_listed || GetTickCount64() < g_listAgainAt)
      return;
    settings = g_settings;
  }
  std::string json;
  const int status = request(L"GET", L"/v1/voices", "", &json);
  std::vector<Voice> male, female, cartoonMen, cartoonWomen;
  int all = 0, foreign = 0;
  if (status == 200)
  {
    const std::string idKey = "\"voice_id\":";
    size_t at = json.find(idKey);
    while (at != std::string::npos)
    {
      const size_t q1 = json.find('"', at + idKey.size());
      const size_t q2 = q1 == std::string::npos ? q1 : json.find('"', q1 + 1);
      if (q2 == std::string::npos)
        break;
      const std::string id = json.substr(q1 + 1, q2 - q1 - 1);
      const size_t next = json.find(idKey, q2);
      const std::string rest = json.substr(q2, (next == std::string::npos ? json.size() : next) - q2);
      ++all;
      at = next;
      size_t l1 = rest.find("\"labels\"");
      l1 = l1 == std::string::npos ? l1 : rest.find('{', l1);
      const size_t l2 = l1 == std::string::npos ? l1 : rest.find('}', l1);
      const std::string labels = l2 == std::string::npos ? std::string() : rest.substr(l1, l2 - l1);
      if (!american(labelOf(labels, "accent")))
      {
        ++foreign;
        continue;
      }
      const std::string gender = labelOf(labels, "gender"), age = labelOf(labels, "age");
      const std::string use = labelOf(labels, "use_case");
      const Voice v{id, age == "young" ? 1 : age.rfind("middle", 0) == 0 ? 2 : age == "old" ? 3 : 0,
                    use.find("conversation") != std::string::npos || use.find("social") != std::string::npos};
      // Voices made for cartoon characters (a warrior, a trickster) don't sound like people on the street.
      const bool cartoon = use.find("character") != std::string::npos;
      // "Neutral" (River, on every account, speaks at a woman's pitch: 216 Hz measured) is never a man's voice.
      if (gender == "female" || gender == "neutral")
        (cartoon ? cartoonWomen : female).push_back(v);
      if (gender == "male")
        (cartoon ? cartoonMen : male).push_back(v);
    }
  }
  if (male.size() < 3)
    male.insert(male.end(), cartoonMen.begin(), cartoonMen.end());
  if (female.size() < 3)
    female.insert(female.end(), cartoonWomen.begin(), cartoonWomen.end());
  if (male.empty())
    male = kAmericanMen;
  if (female.empty())
    female = kAmericanWomen;
  core::log("elevenlabs: voices %d, American ones used: %d for men, %d for women (%d with another accent left out)%s", all,
            int(male.size()), int(female.size()), foreign,
            status == 200 ? "" : core::fmt(", the list failed: HTTP %d; asked for again in %d min", status,
                                            refused(status) ? 30 : 1).c_str());
  Locked l(true);
  if (settings != g_settings)
    return;
  if (status != 200)
  {
    g_listAgainAt = GetTickCount64() + (refused(status) ? kRestRefusedMs : 60 * 1000);
    return;
  }
  g_listed = true;
  g_accountMen = male;
  g_accountWomen = female;
}

// The voices to choose from: those named in lpdfr.ini, else the library's, else the account's.
std::vector<Voice> poolOf(bool male)
{
  bool ask = false;
  {
    Locked l(false);
    ask = !g_library && (male ? g_male : g_female).empty();
  }
  if (ask)
    listVoices();
  Locked l(false);
  const std::vector<Voice>& own = male ? g_male : g_female;
  const std::vector<Voice>& from = !own.empty() ? own : g_library ? (male ? kRealMen : kRealWomen) : male ? g_accountMen : g_accountWomen;
  std::vector<Voice> out;
  for (const Voice& v : from)
    if (!g_gone.count(v.id))
      out.push_back(v);
  return out;
}

// ElevenLabs won't speak with this one. The second from the library: the plan doesn't have it, the account's own then.
void lose(const std::string& id, int status)
{
  Locked l(true);
  g_gone.insert(id);
  int library = 0;
  for (const std::string& g : g_gone)
    library += fromLibrary(g);
  core::log("elevenlabs: voice %s can't be used (HTTP %d)%s", id.c_str(), status,
            library >= 2 && g_library && !g_libraryWorks ? ": the library isn't for this account, its own voices from now on" : ", another one instead");
  if (library >= 2 && !g_libraryWorks)
    g_library = false;
}

std::wstring cachePath(const std::string& voiceId, const std::string& model, const std::string& text)
{
  uint64_t h = 1469598103934665603ull;
  for (unsigned char c : voiceId + "|" + model + "|" + text)
    h = (h ^ c) * 1099511628211ull;
  wchar_t name[40];
  swprintf(name, 40, L"%016llx.pcm", static_cast<unsigned long long>(h));
  const std::wstring dir = core::dataDir() + L"\\voices";
  CreateDirectoryW(dir.c_str(), nullptr);
  return dir + L"\\" + name;
}

bool readFile(const std::wstring& path, std::string* out)
{
  FILE* f = _wfopen(path.c_str(), L"rb");
  if (!f)
    return false;
  char buf[16384];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
    out->append(buf, n);
  fclose(f);
  return !out->empty();
}

// Written to a file of its own first, then moved into place in one step: two threads fetching the same line at
// once (or one reading it while the other writes) never see half a clip.
void writeFile(const std::wstring& path, const std::string& data)
{
  wchar_t suffix[32];
  swprintf(suffix, 32, L".%lu.tmp", static_cast<unsigned long>(GetCurrentThreadId()));
  const std::wstring tmp = path + suffix;
  FILE* f = _wfopen(tmp.c_str(), L"wb");
  if (!f)
    return;
  const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
  if (fclose(f) != 0 || !ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
    DeleteFileW(tmp.c_str());
}

// Marks a saved line as used now, so the ones cleared away first are those not heard for longest.
void touch(const std::wstring& path)
{
  HANDLE h = CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE)
    return;
  FILETIME now;
  GetSystemTimeAsFileTime(&now);
  SetFileTime(h, nullptr, nullptr, &now);
  CloseHandle(h);
}

std::vector<float> toSamples(const std::string& pcm)
{
  std::vector<float> out(pcm.size() / 2);
  for (size_t i = 0; i < out.size(); ++i)
  {
    const int16_t v = int16_t(uint8_t(pcm[i * 2]) | (uint16_t(uint8_t(pcm[i * 2 + 1])) << 8));
    out[i] = float(v) / 32768.f;
  }
  return out;
}
}

void load(const core::Ini& ini)
{
  Locked l(true);
  const std::string key = ini.get("elevenlabs_key");
  // (The settings read again with the same key: the voices that have spoken on it still have, and a unit keeps its own.)
  if (key != g_key)
    g_ready.clear();
  g_key = key;
  g_on = ini.geti("elevenlabs", 1) != 0;
  g_model = ini.get("elevenlabs_model", kModel);
  g_dispatcher = ini.get("elevenlabs_dispatcher_voice");
  g_mine = ini.get("elevenlabs_my_voice");
  g_male = splitList(ini.get("elevenlabs_male_voices"));
  g_female = splitList(ini.get("elevenlabs_female_voices"));
  g_listed = false;
  g_accountMen.clear();
  g_accountWomen.clear();
  g_gone.clear();
  g_libraryWorks = false;
  g_library = ini.geti("elevenlabs_library", 1) != 0;
  g_cacheMb = std::max(0, ini.geti("voice_cache_mb", 300));
  g_takes = std::max(1, std::min(5, ini.geti("voice_takes", 3)));
  ++g_settings;
  retry();
}

void retry()
{
  InterlockedExchange(&g_fails, 0);
  g_restUntil = 0;
  g_listAgainAt = 0;
}

void prune()
{
  uint64_t cap = 0;
  {
    Locked l(false);
    cap = uint64_t(g_cacheMb) << 20;
  }
  if (!cap)
    return;
  struct Saved
  {
    uint64_t used, size;
    std::wstring name;
  };
  std::vector<Saved> files;
  uint64_t total = 0;
  const std::wstring dir = core::dataDir() + L"\\voices\\";
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + L"*.pcm").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE)
    return;
  do
  {
    const uint64_t size = uint64_t(fd.nFileSizeHigh) << 32 | fd.nFileSizeLow;
    files.push_back({uint64_t(fd.ftLastWriteTime.dwHighDateTime) << 32 | fd.ftLastWriteTime.dwLowDateTime, size,
                     fd.cFileName});
    total += size;
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  if (total <= cap)
    return;
  std::sort(files.begin(), files.end(), [](const Saved& a, const Saved& b) { return a.used < b.used; });
  int gone = 0;
  const uint64_t before = total;
  for (const Saved& f : files)
  {
    if (total <= cap - cap / 10) // some room, or every start would clear a few
      break;
    if (DeleteFileW((dir + f.name).c_str()))
      total -= f.size, ++gone;
  }
  core::log("elevenlabs: saved lines %.0f MB, over the %.0f MB kept (voice_cache_mb): the %d not heard for longest deleted",
            double(before) / 1048576.0, double(cap) / 1048576.0, gone);
}

bool known()
{
  Locked l(false);
  return g_on && !g_key.empty();
}

bool enabled()
{
  Locked l(false);
  return g_on && !g_key.empty() && GetTickCount64() >= g_restUntil;
}

namespace
{
bool takesDirection(const std::string& model)
{
  return model.rfind("eleven_v3", 0) == 0 || model.rfind("eleven_v4", 0) == 0;
}

// The line as the model gets it: how to say it in front, a hiccup as a hiccup.
std::string directed(std::string text, Mood mood, const std::string& model)
{
  const bool can = takesDirection(model);
  const std::string hic = "*hic*";
  for (size_t at = text.find(hic); at != std::string::npos; at = text.find(hic, at + 1))
    text.replace(at, hic.size(), can ? "[hiccups]" : "");
  if (!can)
    return text;
  switch (mood)
  {
  case Mood::Drunk: return "[drunk, slurring] " + text;
  // Nobody else gets directions: told to be nervous, annoyed, urgent or out of breath these voices act it, like in a
  // cartoon (measured: a man at 190 Hz goes to 230 annoyed and 310 shouting). The words, the pace and more or less room
  // to move (stability) do it.
  default: return text;
  }
}
} // namespace

namespace
{
bool there(const std::wstring& path)
{
  return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

// The line as earlier versions had it recorded: still better than the Windows voice.
std::vector<float> before(const std::string& line, const std::string& voiceId, Mood mood, const std::string& model)
{
  if (mood < Mood::Urgent && mood != Mood::Radio)
    return {};
  // (The dispatcher and you had other voices then.)
  const char* const then = mood == Mood::Radio || mood == Mood::Urgent ? "EXAVITQu4vr4xnSDxMaL" : mood == Mood::Mine ? "cjVigY5qzO86Huf0OWal" : "";
  for (const std::string& id : {voiceId, std::string(then)})
    if (std::string pcm; !id.empty() && readFile(cachePath(id, model + "@0.65", line), &pcm))
      return toSamples(pcm);
  return {};
}
} // namespace

std::vector<float> speak(const std::string& line, const std::string& voiceId, Mood mood)
{
  if (line.empty() || voiceId.empty() || !known())
    return {};
  std::string model;
  int takes = 1;
  {
    Locked l(false);
    model = g_model;
    takes = g_takes;
  }
  const std::string text = directed(line, mood, model);
  // People are given room to sound like they feel, and never the same twice.
  const bool settings = takesDirection(model);
  const char* const stability = mood == Mood::Mine || mood == Mood::Officer || mood == Mood::Radio ? "0.6"
                                : mood == Mood::Hurried || mood == Mood::Urgent ? "0.5" : mood == Mood::Plain ? "0.45" : "0.3";
  const std::string kind = settings ? model + "@" + stability : model;
  // Nobody says "show me ten eight" the same way every time: a line that comes up again is recorded again now and then,
  // up to voice_takes of them, and it's never the one heard last.
  std::vector<int> have;
  int next = -1;
  auto fileOf = [&](int take) { return cachePath(voiceId, take ? core::fmt("%s#%d", kind.c_str(), take) : kind, text); };
  for (int i = 0; i < takes; ++i)
    if (there(fileOf(i)))
      have.push_back(i);
    else if (next < 0)
      next = i;
  uint64_t key = 1469598103934665603ull;
  for (unsigned char c : voiceId + kind + text)
    key = (key ^ c) * 1099511628211ull;
  const uint64_t dice = core::mix64(key ^ GetTickCount64());
  auto saved = [&]() -> std::vector<float> {
    int last = -1;
    {
      Locked l(false);
      const auto it = g_lastTake.find(key);
      last = it == g_lastTake.end() ? -1 : it->second;
    }
    if (have.size() > 1)
      have.erase(std::remove(have.begin(), have.end(), last), have.end());
    if (have.empty())
      return before(line, voiceId, mood, model);
    const int take = have[size_t((dice >> 8) % have.size())];
    std::string got;
    if (!readFile(fileOf(take), &got))
      return {};
    touch(fileOf(take));
    Locked l(true);
    g_lastTake[key] = take;
    return toSamples(got);
  };
  if (!enabled() || (!have.empty() && (next < 0 || dice % 100 >= 35)))
    return saved();
  const std::wstring file = fileOf(std::max(0, next));
  std::string pcm;
  const std::string body = "{\"text\":\"" + jsonEscape(text) + "\",\"model_id\":\"" + jsonEscape(model) + "\"" +
                           (settings ? std::string(",\"language_code\":\"en\",\"voice_settings\":{\"stability\":") + stability +
                                           ",\"similarity_boost\":0.8}"
                                     : std::string()) +
                           "}";
  const std::wstring where = L"/v1/text-to-speech/" + widen(voiceId) + L"?output_format=pcm_22050";
  int status = request(L"POST", where, body, &pcm);
  // Two lines at once are one too many on a small plan: this one waits its turn.
  if (status == 429 && pcm.find("concurrent") != std::string::npos)
  {
    Sleep(700);
    pcm.clear();
    status = request(L"POST", where, body, &pcm);
  }
  // This account can't use the model: the plain one from now on.
  if (model == kModel && (status == 400 || status == 403 || status == 404 || status == 422) &&
      pcm.find("model") != std::string::npos)
  {
    core::log("elevenlabs: %s isn't available (HTTP %d): %s instead", kModel, status, kPlainModel);
    {
      Locked l(true);
      if (g_model == kModel)
        g_model = kPlainModel;
    }
    return speak(line, voiceId, mood);
  }
  const bool money = pcm.size() < 4096 && (pcm.find("quota") != std::string::npos || pcm.find("credit") != std::string::npos);
  if (!money && (status == 404 || ((status == 400 || status == 402 || status == 403) && fromLibrary(voiceId))))
  {
    lose(voiceId, status);
    return saved();
  }
  if (status != 200 || pcm.size() < 64)
  {
    const LONG n = InterlockedIncrement(&g_fails);
    if (n >= 3)
      g_restUntil = GetTickCount64() + (refused(status) ? kRestRefusedMs : kRestMs);
    core::log("elevenlabs: speech failed (HTTP %d%s)%s", status,
              money ? ": out of credits" : status == 401 ? ": check elevenlabs_key" : status == 429 ? ": too many requests or out of credits" : "",
              n < 3 ? "" : refused(status) ? "; only saved lines and Windows voices for 30 min" : "; only saved lines and Windows voices for 5 min");
    return saved();
  }
  InterlockedExchange(&g_fails, 0);
  writeFile(file, pcm);
  Locked l(true);
  if (fromLibrary(voiceId))
    g_libraryWorks = true, g_ready.insert(voiceId);
  g_lastTake[key] = std::max(0, next);
  return toSamples(pcm);
}

bool lost(const std::string& voiceId)
{
  Locked l(false);
  return g_gone.count(voiceId) != 0;
}

std::string voiceFor(uint64_t seed, bool male, int age, bool met)
{
  const std::vector<Voice> all = poolOf(male);
  const std::string dispatcher = dispatcherVoice(), mine = officerVoice(male);
  // Nobody on the street sounds like the dispatcher or you, and they sound about their age, while there are voices enough.
  std::vector<Voice> pool;
  auto only = [&](auto fits) {
    std::vector<Voice> out;
    for (const Voice& v : pool)
      if (fits(v))
        out.push_back(v);
    if (out.size() >= 3)
      pool = out;
  };
  for (const Voice& v : all)
    if (v.id != dispatcher && v.id != mine)
      pool.push_back(v);
  if (pool.size() < 3)
    pool = all;
  // Those who were recorded talking first: an advertisement's voice doesn't work the night shift.
  only([](const Voice& v) { return v.plain; });
  only([&](const Voice& v) { return v.age == 0 || (age < 33 ? v.age == 1 : age < 50 ? v.age == 2 : age < 60 ? v.age >= 2 : v.age == 3); });
  if (pool.empty())
    return {};
  Locked l(true);
  if (!met)
  {
    only([](const Voice& v) { return !fromLibrary(v.id) || g_ready.count(v.id) != 0; });
    return pool[size_t(seed % pool.size())].id;
  }
  // Somebody you've heard before keeps their voice. Anybody new gets the one you haven't heard for longest: it takes
  // everybody their age till you hear one again.
  const auto known = g_met.find(seed);
  if (known != g_met.end() && !g_gone.count(known->second.voice))
  {
    known->second.when = g_heardAt[known->second.voice] = ++g_turn;
    return known->second.voice;
  }
  // (One that never spoke on this account takes ElevenLabs 5 s to fetch the first time: only when there's no other.)
  only([](const Voice& v) { return !fromLibrary(v.id) || g_ready.count(v.id) != 0; });
  const Voice* best = nullptr;
  uint64_t bestAt = 0, bestDice = 0;
  for (const Voice& v : pool)
  {
    const auto it = g_heardAt.find(v.id);
    const uint64_t at = it == g_heardAt.end() ? 0 : it->second;
    uint64_t dice = seed;
    for (unsigned char c : v.id)
      dice = core::mix64(dice ^ c);
    if (!best || at < bestAt || (at == bestAt && dice < bestDice))
      best = &v, bestAt = at, bestDice = dice;
  }
  if (g_met.size() >= 400)
  {
    auto oldest = g_met.begin();
    for (auto it = g_met.begin(); it != g_met.end(); ++it)
      if (it->second.when < oldest->second.when)
        oldest = it;
    g_met.erase(oldest);
  }
  g_met[seed] = {best->id, ++g_turn};
  g_heardAt[best->id] = g_turn;
  return best->id;
}

// A voice's first words on an account take ElevenLabs 5 s, later ones half a second. So each says something people do say
// before you need it, one after the other; it's saved, and it's done once.
void wake(const volatile long& stop)
{
  const char* const kLine = "Okay. How can I help you?";
  std::string kind;
  {
    Locked l(false);
    if (!g_library || !g_male.empty() || !g_female.empty())
      return;
    kind = takesDirection(g_model) ? g_model + "@0.45" : g_model;
  }
  std::vector<std::string> asleep;
  size_t most = std::max(kRealWomen.size(), kRealMen.size());
  for (size_t i = 0; i < most; ++i)
    for (const auto* list : {&kRealWomen, &kRealMen})
      if (i < list->size())
      {
        const std::string& id = (*list)[i].id;
        const std::wstring file = cachePath(id, kind, kLine);
        if (there(file))
        {
          touch(file); // (nobody ever says it: it would be the first one cleared away, and paid for again)
          Locked l(true);
          g_ready.insert(id);
        }
        else
          asleep.push_back(id);
      }
  int woken = 0;
  for (const std::string& id : asleep)
  {
    {
      Locked l(false);
      if (stop || !g_library)
        break;
    }
    if (!enabled())
      break;
    woken += !speak(kLine, id, Mood::Plain).empty();
    for (int i = 0; i < 10 && !stop; ++i)
      Sleep(100);
  }
  Locked l(false);
  core::log("elevenlabs: %d voices for the people you meet%s", int(g_ready.size()),
            woken ? core::fmt(", %d of them new", woken).c_str() : "");
}

std::string officerVoice(bool male)
{
  {
    Locked l(false);
    if (!g_mine.empty() && !g_gone.count(g_mine))
      return g_mine;
  }
  const std::string dispatcher = dispatcherVoice();
  const std::vector<Voice> all = poolOf(male);
  for (const char* id : male ? kOfficerMen : kOfficerWomen)
    for (const Voice& v : all)
      if (v.id == id && v.id != dispatcher)
        return v.id;
  for (const Voice& v : all)
    if (v.id != dispatcher)
      return v.id;
  return all.empty() ? std::string() : all.front().id;
}

std::string dispatcherVoice()
{
  {
    Locked l(false);
    if (!g_dispatcher.empty() && !g_gone.count(g_dispatcher))
      return g_dispatcher;
  }
  const std::vector<Voice> women = poolOf(false);
  for (const char* id : kDispatchers)
    for (const Voice& v : women)
      if (v.id == id)
        return v.id;
  return women.empty() ? std::string() : women.front().id;
}
}
