#include "core.h"

#include <cmath>
#include <mutex>
#include <random>

namespace core
{
namespace
{
std::string vformat(const char* f, va_list ap)
{
  // Most texts fit the buffer; a longer one (a plugin event with many charges) is written again at its own length.
  char buf[1024];
  va_list again;
  va_copy(again, ap);
  const int n = vsnprintf(buf, sizeof(buf), f, ap);
  std::string out;
  if (n >= int(sizeof(buf)))
  {
    out.resize(size_t(n) + 1);
    vsnprintf(&out[0], out.size(), f, again);
    out.resize(size_t(n));
  }
  else if (n >= 0)
    out.assign(buf, size_t(n));
  va_end(again);
  return out;
}

std::mt19937& rng()
{
  static std::mt19937 r(GetTickCount() ^ GetCurrentProcessId());
  return r;
}
}

std::string fmt(const char* f, ...)
{
  va_list ap;
  va_start(ap, f);
  std::string s = vformat(f, ap);
  va_end(ap);
  return s;
}

namespace
{
// The log file stays open (opening and closing it for every line cost the game thread a file open each time), and
// worker threads log too: one lock around it. Lines are buffered and written out every 250 ms at most (flushLog
// from the game's frame and at shutdown), so a crash loses a quarter of a second of log at worst.
std::mutex g_logMx;
FILE* g_logFile = nullptr;
bool g_logClosed = false;
double g_logFlushed = 0;

void flushLocked()
{
  if (g_logFile)
    fflush(g_logFile);
  g_logFlushed = now();
}

// Opens the log. One past 5 MB is kept as lpdfr.log.old first (one old log only; if another copy of LPDFR has the
// file open, it just goes on). The lines carry the time only, so the date goes in once here.
void openLocked(const SYSTEMTIME& t)
{
  const std::wstring path = dataDir() + L"lpdfr.log";
  WIN32_FILE_ATTRIBUTE_DATA info{};
  if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) &&
      (info.nFileSizeHigh || info.nFileSizeLow > 5u * 1024u * 1024u))
    MoveFileExW(path.c_str(), (path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
  g_logFile = _wfopen(path.c_str(), L"a");
  if (!g_logFile)
    return;
  setvbuf(g_logFile, nullptr, _IOFBF, 16384);
  fprintf(g_logFile, "---- %04d-%02d-%02d, " MOD_NAME " v" MOD_VERSION " ----\n", t.wYear, t.wMonth, t.wDay);
}

// Closes the file when the plugin is unloaded (static objects go after every thread holding the module is done).
struct LogCloser
{
  ~LogCloser()
  {
    std::lock_guard<std::mutex> lock(g_logMx);
    if (g_logFile)
      fclose(g_logFile);
    g_logFile = nullptr;
    g_logClosed = true;
  }
} g_logCloser;
}

void log(const char* f, ...)
{
  va_list ap;
  va_start(ap, f);
  const std::string s = vformat(f, ap);
  va_end(ap);
  logLine(("[" MOD_NAME "] " + s).c_str());
  SYSTEMTIME t;
  GetLocalTime(&t);
  dataDir(); // before the lock: the first time it's asked for it may write settings, and that can log a line itself
  std::lock_guard<std::mutex> lock(g_logMx);
  if (!g_logFile && !g_logClosed)
    openLocked(t);
  if (!g_logFile)
    return;
  fprintf(g_logFile, "[%02d:%02d:%02d.%03d] %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, s.c_str());
  if (now() - g_logFlushed > 0.25)
    flushLocked();
}

void flushLog(bool force)
{
  std::lock_guard<std::mutex> lock(g_logMx);
  if (force || now() - g_logFlushed > 0.25)
    flushLocked();
}

namespace
{
void (*g_notifySink)(const std::string&) = nullptr;
}

void setNotifySink(void (*sink)(const std::string&))
{
  g_notifySink = sink;
}

void notify(const char* f, ...)
{
  va_list ap;
  va_start(ap, f);
  const std::string s = vformat(f, ap);
  va_end(ap);
  if (g_notifySink)
    g_notifySink(s);
  else
    showNotification(s.c_str());
  log("notify: %s", s.c_str());
}

double now()
{
  static LARGE_INTEGER freq = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return f;
  }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return double(c.QuadPart) / double(freq.QuadPart);
}

int randInt(int lo, int hi)
{
  if (hi <= lo)
    return lo;
  return std::uniform_int_distribution<int>(lo, hi)(rng());
}

namespace
{
int g_metric = -1; // -1 not read yet
}

bool metric()
{
  if (g_metric < 0)
  {
    Ini ini;
    ini.load(iniPath());
    std::string u = ini.get("units", "");
    if (u.empty()) // before the setting: the radar's own
      u = ini.get("radar_units", "mph") == "kmh" ? "metric" : "imperial";
    g_metric = u == "metric" ? 1 : 0;
  }
  return g_metric == 1;
}

void setMetric(bool on)
{
  g_metric = on ? 1 : 0;
  Ini ini;
  ini.load(iniPath());
  ini.set("units", on ? "metric" : "imperial");
  ini.save(iniPath());
}

void reloadUnits()
{
  g_metric = -1;
}

std::string distance(float m)
{
  if (metric())
    return m < 1000.f ? fmt("%.0f m", m) : fmt("%.1f km", m / 1000.f);
  const float ft = m * 3.28084f;
  if (ft < 528.f) // under a tenth of a mile
    return fmt("%.0f ft", ft < 100.f ? ft : std::round(ft / 10.f) * 10.f);
  return fmt("%.1f mi", m / 1609.344f);
}

std::string spokenDistance(float m)
{
  if (metric())
    return m < 1000.f ? fmt("about %.0f meters", std::round(m / 50.f) * 50.f) : fmt("about %.1f kilometers", m / 1000.f);
  const float mi = m / 1609.344f;
  if (mi < 0.2f)
    return fmt("about %.0f feet", std::round(m * 3.28084f / 50.f) * 50.f);
  if (mi < 0.35f)
    return "about a quarter mile";
  if (mi < 0.65f)
    return "about half a mile";
  return fmt("about %.1f miles", mi);
}

float speedValue(float ms)
{
  return ms * (metric() ? 3.6f : 2.23694f);
}

const char* speedUnit()
{
  return metric() ? "km/h" : "mph";
}

std::string speed(float ms)
{
  return fmt("%.0f %s", speedValue(ms), speedUnit());
}

float randFloat(float lo, float hi)
{
  if (hi <= lo)
    return lo;
  return std::uniform_real_distribution<float>(lo, hi)(rng());
}

bool chance(float p)
{
  return randFloat(0.f, 1.f) < p;
}

uint32_t joaat(const char* s)
{
  uint32_t h = 0;
  for (; *s; ++s)
  {
    char c = *s;
    if (c >= 'A' && c <= 'Z')
      c = char(c + 32);
    h += uint8_t(c);
    h += h << 10;
    h ^= h >> 6;
  }
  h += h << 3;
  h ^= h >> 11;
  h += h << 15;
  return h;
}

uint64_t mix64(uint64_t x)
{
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdull;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ull;
  x ^= x >> 33;
  return x;
}

std::string toUtf8(const std::wstring& w)
{
  if (w.empty())
    return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
  std::string out(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), &out[0], n, nullptr, nullptr);
  return out;
}

std::wstring dataDir()
{
  static std::wstring dir;
  if (dir.empty())
  {
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(g_module, buf, MAX_PATH);
    std::wstring path(buf, n < MAX_PATH ? n : 0);
    const size_t slash = path.find_last_of(L"\\/");
    const std::wstring base = slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1);
    dir = base + MOD_DIR L"\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    // First run after VCPDFR: carry the career over (settings and keys start fresh, the old menu key
    // F5 is VODKA's on-foot mode key).
    const std::wstring ini = dir + L"lpdfr.ini", old = base + L"vcpdfr\\vcpdfr.ini";
    if (GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES &&
        GetFileAttributesW(old.c_str()) != INVALID_FILE_ATTRIBUTES)
    {
      Ini from, to;
      from.load(old);
      for (const char* k : {"career_arrests", "career_citations", "career_callouts", "career_shifts",
                            "career_stops", "patrol_car_models"})
        if (!from.get(k).empty())
          to.set(k, from.get(k));
      to.save(ini);
    }
  }
  return dir;
}

std::wstring iniPath()
{
  return dataDir() + L"lpdfr.ini";
}

bool readable(uint64_t p, size_t n)
{
  if (p < 0x10000 || p + n < p)
    return false;
  // One byte of each page, read through the system (a bad address fails, it doesn't fault). VirtualQuery was used
  // here: it measures the whole region an address is in, and on the game's heap (gigabytes) one call took 9 ms.
  const HANDLE self = GetCurrentProcess();
  for (uint64_t q = p; q < p + n; q = (q & ~uint64_t(0xFFF)) + 0x1000)
  {
    char byte = 0;
    SIZE_T got = 0;
    if (!ReadProcessMemory(self, reinterpret_cast<const void*>(q), &byte, 1, &got) || got != 1)
      return false;
  }
  return true;
}

namespace
{
// The settings as last read from disk. Dozens of places read lpdfr.ini: the file is only opened again when its time or
// size changed.
struct IniCache
{
  std::mutex mx; // the update check reads the settings on its own thread
  bool valid = false;
  std::wstring path;
  FILETIME written{};
  uint64_t size = 0;
  std::vector<std::pair<std::string, std::string>> kv;
} g_ini;

bool stampOf(const std::wstring& path, FILETIME* written, uint64_t* size)
{
  WIN32_FILE_ATTRIBUTE_DATA info{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info))
    return false;
  *written = info.ftLastWriteTime;
  *size = uint64_t(info.nFileSizeHigh) << 32 | info.nFileSizeLow;
  return true;
}

// With g_ini.mx held.
bool cachedLocked(const std::wstring& path, const FILETIME& written, uint64_t size)
{
  return g_ini.valid && g_ini.size == size && CompareFileTime(&g_ini.written, &written) == 0 && g_ini.path == path;
}
} // namespace

bool Ini::load(const std::wstring& path)
{
  kv.clear();
  unread = false;
  // The stamp is taken before the file is read: a change made meanwhile shows as another stamp the next time.
  FILETIME written{};
  uint64_t size = 0;
  const bool stamped = stampOf(path, &written, &size);
  if (stamped)
  {
    std::lock_guard<std::mutex> lock(g_ini.mx);
    if (cachedLocked(path, written, size))
    {
      kv = g_ini.kv;
      return true;
    }
  }
  FILE* fp = _wfopen(path.c_str(), L"r");
  if (!fp)
  {
    // There, but another program has it: what it holds isn't known, so save() must not write over it.
    unread = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    return false;
  }
  // Lines of any length (a saved police car's full part list runs past 2,000 characters: a 1,024-byte buffer cut it
  // and turned the rest into junk lines).
  std::string s;
  char chunk[1024];
  auto takeLine = [&](std::string& out) {
    out.clear();
    bool any = false;
    while (fgets(chunk, sizeof(chunk), fp))
    {
      any = true;
      out += chunk;
      if (!out.empty() && out.back() == '\n')
        break;
    }
    return any;
  };
  while (takeLine(s))
  {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
      s.pop_back();
    if (s.empty() || s[0] == '#' || s[0] == ';')
      continue;
    const size_t eq = s.find('=');
    if (eq == std::string::npos)
      continue;
    // The pieces of a line an older version cut: their "key" holds part-list characters. Dropped.
    const std::string key = s.substr(0, eq);
    if (key.find_first_of(",:;|") != std::string::npos)
      continue;
    auto trim = [](std::string v) {
      const size_t a = v.find_first_not_of(" \t");
      const size_t b = v.find_last_not_of(" \t");
      return a == std::string::npos ? std::string() : v.substr(a, b - a + 1);
    };
    kv.emplace_back(trim(s.substr(0, eq)), trim(s.substr(eq + 1)));
  }
  unread = ferror(fp) != 0;
  fclose(fp);
  if (stamped && !unread)
  {
    std::lock_guard<std::mutex> lock(g_ini.mx);
    g_ini.path = path, g_ini.written = written, g_ini.size = size, g_ini.kv = kv;
    g_ini.valid = true;
  }
  return !unread;
}

bool Ini::save(const std::wstring& path) const
{
  if (unread)
  {
    log("settings: lpdfr.ini could not be read, so it is left as it is (this change is not saved)");
    return false;
  }
  {
    // Nothing changed since it was read: nothing to write.
    FILETIME written{};
    uint64_t size = 0;
    const bool stamped = stampOf(path, &written, &size);
    std::lock_guard<std::mutex> lock(g_ini.mx);
    if (stamped && cachedLocked(path, written, size) && g_ini.kv == kv)
      return true;
    g_ini.valid = false; // read again from the new file
  }
  // Written beside the file and then put in its place: a crash half way leaves the old settings whole.
  const std::wstring temp = path + L".tmp";
  FILE* fp = _wfopen(temp.c_str(), L"w");
  if (!fp)
  {
    log("settings: could not write lpdfr.ini.tmp (this change is not saved)");
    return false;
  }
  fprintf(fp, "# " MOD_NAME " settings, key bindings and career stats. Edit while the game is closed.\n");
  for (const auto& p : kv)
    fprintf(fp, "%s=%s\n", p.first.c_str(), p.second.c_str());
  const bool failed = ferror(fp) != 0;
  if (fclose(fp) != 0 || failed || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
  {
    log("settings: lpdfr.ini could not be replaced (error %lu; this change is not saved)", GetLastError());
    DeleteFileW(temp.c_str());
    return false;
  }
  return true;
}

std::string Ini::get(const std::string& k, const std::string& def) const
{
  for (const auto& p : kv)
    if (p.first == k)
      return p.second;
  return def;
}

int Ini::geti(const std::string& k, int def) const
{
  const std::string v = get(k);
  return v.empty() ? def : atoi(v.c_str());
}

float Ini::getf(const std::string& k, float def) const
{
  const std::string v = get(k);
  return v.empty() ? def : float(atof(v.c_str()));
}

void Ini::set(const std::string& k, const std::string& v)
{
  for (auto& p : kv)
    if (p.first == k)
    {
      p.second = v;
      return;
    }
  kv.emplace_back(k, v);
}

void Ini::seti(const std::string& k, int v)
{
  set(k, std::to_string(v));
}

void Ini::setf(const std::string& k, float v)
{
  set(k, fmt("%.3f", v));
}
}
