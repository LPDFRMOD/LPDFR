#include "eleven.h"

#include <winhttp.h>

#include <atomic>
#include <cstdio>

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
  int age = 0; // 1 young, 2 middle-aged, 3 old, 0 not said
};
std::vector<Voice> g_male, g_female;
bool g_on = true, g_listed = false;
volatile LONG g_fails = 0; // in a row; from 3 on ElevenLabs rests for a while after each
std::atomic<ULONGLONG> g_restUntil{0};     // GetTickCount64: no speech asked for before this
std::atomic<ULONGLONG> g_listAgainAt{0};   // nor the account's voices, after that failed
constexpr ULONGLONG kRestMs = 5 * 60 * 1000, kRestRefusedMs = 30 * 60 * 1000; // the longer: a wrong key, no credits
SRWLOCK g_listLock = SRWLOCK_INIT;         // one thread at a time asks for the list, the other waits for it
unsigned g_settings = 0;                   // counts load(): a list asked for with the old key isn't kept
int g_cacheMb = 300;                       // voice_cache_mb: the saved lines kept on disk (0: no limit)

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
        out.push_back({cur, 0});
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
      for (;;)
      {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(r, &avail) || avail == 0)
          break;
        const size_t at = out->size();
        out->resize(at + avail);
        DWORD got = 0;
        if (!WinHttpReadData(r, &(*out)[at], avail, &got))
          break;
        out->resize(at + got);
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

// ElevenLabs' own American voices, on every account: for one whose list has none.
const std::vector<Voice> kAmericanMen = {{"CwhRBWXzGAHq8TQ4Fs17", 2}, {"TX3LPaxmHKxFdv7VOQHJ", 1}, {"bIHbv24MWmeRgasZH58o", 1},
                                         {"cjVigY5qzO86Huf0OWal", 2}, {"iP95p4xoKVk53GoZ742B", 2}, {"nPczCjzI2devNBz1zQrb", 2},
                                         {"pqHfZKP75CvOlQylNhV4", 3}};
const std::vector<Voice> kAmericanWomen = {{"EXAVITQu4vr4xnSDxMaL", 1}, {"FGY2WhTYpPnrIDTdsKH5", 1}, {"XrExE9yKIg1WjnnlVkGX", 2},
                                           {"cgSgspJ2msm6clMCkdW9", 1}, {"hpp4J3VqNfWAUOO0d1Us", 2}};
// Calm and clear: the dispatcher's, first one there is.
const char* const kDispatchers[] = {"EXAVITQu4vr4xnSDxMaL", "hpp4J3VqNfWAUOO0d1Us", "XrExE9yKIg1WjnnlVkGX"};

// Yours: steady, down to earth.
const char* const kOfficerMen[] = {"cjVigY5qzO86Huf0OWal", "iP95p4xoKVk53GoZ742B", "CwhRBWXzGAHq8TQ4Fs17"};
const char* const kOfficerWomen[] = {"hpp4J3VqNfWAUOO0d1Us", "XrExE9yKIg1WjnnlVkGX", "EXAVITQu4vr4xnSDxMaL"};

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
      const Voice v{id, age == "young" ? 1 : age.rfind("middle", 0) == 0 ? 2 : age == "old" ? 3 : 0};
      // Voices made for cartoon characters (a warrior, a trickster) don't sound like people on the street.
      const bool cartoon = labelOf(labels, "use_case").find("character") != std::string::npos;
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
  if (g_male.empty())
    g_male = male;
  if (g_female.empty())
    g_female = female;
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
  g_key = ini.get("elevenlabs_key");
  g_on = ini.geti("elevenlabs", 1) != 0;
  g_model = ini.get("elevenlabs_model", kModel);
  g_dispatcher = ini.get("elevenlabs_dispatcher_voice");
  g_mine = ini.get("elevenlabs_my_voice");
  g_male = splitList(ini.get("elevenlabs_male_voices"));
  g_female = splitList(ini.get("elevenlabs_female_voices"));
  g_listed = false;
  g_cacheMb = std::max(0, ini.geti("voice_cache_mb", 300));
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
  case Mood::Nervous: return "[nervous] " + text;
  case Mood::Angry: return "[annoyed] " + text;
  case Mood::Shouting: return "[shouting angrily] " + text;
  case Mood::Drunk: return "[drunk, slurring] " + text;
  default: return text;
  }
}
} // namespace

std::vector<float> speak(const std::string& line, const std::string& voiceId, Mood mood)
{
  if (line.empty() || voiceId.empty() || !enabled())
    return {};
  std::string model;
  {
    Locked l(false);
    model = g_model;
  }
  const std::string text = directed(line, mood, model);
  // The dispatcher keeps an even tone; people are given room to sound like they feel.
  const bool settings = takesDirection(model);
  const char* const stability = mood == Mood::Radio ? "0.65" : mood == Mood::Plain ? "0.45" : "0.35";
  const std::wstring file = cachePath(voiceId, settings ? model + "@" + stability : model, text);
  std::string pcm;
  if (readFile(file, &pcm))
  {
    touch(file);
    return toSamples(pcm);
  }
  const std::string body = "{\"text\":\"" + jsonEscape(text) + "\",\"model_id\":\"" + jsonEscape(model) + "\"" +
                           (settings ? std::string(",\"language_code\":\"en\",\"voice_settings\":{\"stability\":") + stability +
                                           ",\"similarity_boost\":0.8}"
                                     : std::string()) +
                           "}";
  const int status =
      request(L"POST", L"/v1/text-to-speech/" + widen(voiceId) + L"?output_format=pcm_22050", body, &pcm);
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
  if (status != 200 || pcm.size() < 64)
  {
    const LONG n = InterlockedIncrement(&g_fails);
    if (n >= 3)
      g_restUntil = GetTickCount64() + (refused(status) ? kRestRefusedMs : kRestMs);
    core::log("elevenlabs: speech failed (HTTP %d%s)%s", status,
              status == 401 ? ": check elevenlabs_key" : status == 429 ? ": too many requests or out of credits" : "",
              n < 3 ? "" : refused(status) ? "; Windows voices for 30 min" : "; Windows voices for 5 min");
    return {};
  }
  InterlockedExchange(&g_fails, 0);
  writeFile(file, pcm);
  return toSamples(pcm);
}

std::string voiceFor(uint64_t seed, bool male, int age)
{
  bool chosen = false; // voices picked in lpdfr.ini: the account's list isn't needed
  {
    Locked l(false);
    chosen = !(male ? g_male : g_female).empty();
  }
  if (!chosen)
    listVoices();
  const std::string dispatcher = dispatcherVoice(), mine = officerVoice(male);
  Locked l(false);
  const std::vector<Voice>& all = male ? g_male : g_female;
  // Nobody on the street sounds like the dispatcher or you, and they sound about their age, while there are voices enough.
  std::vector<Voice> pool, fits;
  for (const Voice& v : all)
    if (v.id != dispatcher && v.id != mine)
      pool.push_back(v);
  if (pool.size() < 3)
    pool = all;
  for (const Voice& v : pool)
    if (v.age == 0 || (age < 33 ? v.age == 1 : age < 55 ? v.age == 2 : v.age >= 2))
      fits.push_back(v);
  if (fits.size() >= 3)
    pool = fits;
  return pool.empty() ? std::string() : pool[size_t(seed % pool.size())].id;
}

std::string officerVoice(bool male)
{
  {
    Locked l(false);
    if (!g_mine.empty())
      return g_mine;
  }
  const std::string dispatcher = dispatcherVoice(); // reads the account's voices the first time
  bool listed = false;
  {
    Locked l(false);
    listed = !(male ? g_male : g_female).empty();
  }
  if (!listed)
    listVoices();
  Locked l(false);
  const std::vector<Voice>& all = male ? g_male : g_female;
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
    if (!g_dispatcher.empty())
      return g_dispatcher;
  }
  listVoices();
  Locked l(false);
  for (const char* id : kDispatchers)
    for (const Voice& v : g_female)
      if (v.id == id)
        return v.id;
  return g_female.empty() ? std::string() : g_female.front().id;
}
}
