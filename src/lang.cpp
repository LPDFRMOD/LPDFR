// The translation files: finding, reading and writing them, and the Language page. How a text finds its translation is
// in langrules.h; every text there is to translate is in lang_texts.inc (tools/gen_lang.py collects them).

#include "lang.h"

#include "core.h"

#include <shellapi.h>

#include <atomic>
#include <mutex>
#include <set>
#include <unordered_map>
#include <unordered_set>

#include "langrules.h"
#include "ui.h"

namespace lang
{
namespace
{
#include "lang_texts.inc"

struct Loaded
{
  langrules::Book book;
  std::string name, by;
  std::vector<std::pair<int, std::string>> problems;
  int done = 0;   // of the counted texts
  int absent = 0; // texts of this version the file has no line for
};

std::mutex g_mx; // the book, the cache and what's missing
std::atomic<bool> g_on{false};
Loaded g_now;
std::unordered_map<std::string, std::string> g_cache;
std::string g_code = "en"; // the file's name without .tsv
FILETIME g_stamp{};
double g_nextLook = 0;

bool g_noting = false; // texts with no line go to CODE.missing.tsv
std::set<std::string> g_missing;
size_t g_missingWritten = 0;
double g_nextWrite = 0;

struct Found
{
  std::string code, name;
};
std::vector<Found> g_files; // for the page: the languages there are

int total()
{
  static const int n = [] {
    int sum = 0;
    for (const Section& s : kSections)
      sum += s.counted ? s.count : 0;
    return sum;
  }();
  return n;
}

std::wstring dir()
{
  return core::dataDir() + L"lang\\";
}

std::wstring wideOf(const std::string& s)
{
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(std::max(0, n)), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n);
  return w;
}

std::wstring pathOf(const std::string& code)
{
  return dir() + wideOf(code) + L".tsv";
}

bool stampOf(const std::wstring& path, FILETIME* t)
{
  WIN32_FILE_ATTRIBUTE_DATA d;
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d))
    return false;
  *t = d.ftLastWriteTime;
  return true;
}

// The file as UTF-8, however it was saved: Notepad and most editors write that; a spreadsheet may write UTF-16 or the
// PC's own code page.
bool readFile(const std::wstring& path, std::string* out)
{
  FILE* f = _wfopen(path.c_str(), L"rb");
  if (!f)
    return false;
  std::string s;
  char buf[65536];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && s.size() < (16u << 20))
    s.append(buf, n);
  fclose(f);
  if (s.size() >= 2 && s[0] == '\xFF' && s[1] == '\xFE')
  {
    std::wstring w((s.size() - 2) / 2, L'\0');
    memcpy(&w[0], s.data() + 2, w.size() * 2);
    *out = core::toUtf8(w);
    return true;
  }
  if (!s.empty() && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0))
  {
    const int len = MultiByteToWideChar(CP_ACP, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(std::max(0, len)), L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.data(), int(s.size()), &w[0], len);
    core::log("language: %s isn't saved as UTF-8: read in this PC's own code page", core::toUtf8(path).c_str());
    *out = core::toUtf8(w);
    return true;
  }
  *out = std::move(s);
  return true;
}

bool writeFile(const std::wstring& path, const std::string& text)
{
  CreateDirectoryW(dir().c_str(), nullptr);
  const std::wstring temp = path + L".tmp";
  FILE* f = _wfopen(temp.c_str(), L"wb");
  if (!f)
    return false;
  const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
  if (fclose(f) != 0 || !ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
  {
    DeleteFileW(temp.c_str());
    return false;
  }
  return true;
}

// FALSE: there's no such file.
bool read(const std::string& code, Loaded* out)
{
  std::string text;
  if (!readFile(pathOf(code), &text))
    return false;
  const langrules::File f = langrules::parse(text);
  Loaded l;
  l.name = f.language.empty() ? code : f.language;
  l.by = f.by;
  l.book.upper = &upper;
  std::unordered_map<std::string, bool> lines; // English: whether it's translated
  for (const langrules::Line& i : f.lines)
  {
    l.book.add(i.english, i.translation, i.number);
    bool& has = lines[i.english];
    has = has || !i.translation.empty();
  }
  l.book.ready();
  l.problems = f.problems;
  l.problems.insert(l.problems.end(), l.book.problems.begin(), l.book.problems.end());
  std::sort(l.problems.begin(), l.problems.end());
  size_t at = 0;
  for (const Section& s : kSections)
    for (int i = 0; i < s.count; ++i, ++at)
    {
      const auto it = lines.find(kTexts[at]);
      if (it == lines.end())
        ++l.absent;
      else if (s.counted && it->second)
        ++l.done;
    }
  *out = std::move(l);
  return true;
}

void use(Loaded&& l, bool on)
{
  std::lock_guard<std::mutex> lock(g_mx);
  g_now = std::move(l);
  g_cache.clear();
  g_on = on;
}

void readNow()
{
  if (g_code == "en")
  {
    use({}, false);
    return;
  }
  FILETIME stamp{};
  stampOf(pathOf(g_code), &stamp);
  Loaded l;
  if (!read(g_code, &l))
  {
    core::log("language: there's no lang\\%s.tsv: English", g_code.c_str());
    use({}, false);
    return;
  }
  g_stamp = stamp;
  core::log("language: %s (%s.tsv): %d of %d texts, %d new ones not in it, %d line(s) with a problem", l.name.c_str(), g_code.c_str(),
            l.done, total(), l.absent, int(l.problems.size()));
  for (size_t i = 0; i < l.problems.size() && i < 20; ++i)
    core::log("language: %s.tsv line %d: %s", g_code.c_str(), l.problems[i].first, l.problems[i].second.c_str());
  use(std::move(l), true);
}

void save()
{
  core::Ini ini;
  ini.load(core::iniPath());
  ini.set("language", g_code);
  ini.seti("language_missing", g_noting ? 1 : 0);
  ini.save(core::iniPath());
}

void writeMissing();

// Another file from here on: what the one before it had no line for goes into that one's own list, not into the new one's.
void changeTo(const std::string& code)
{
  if (code == g_code)
    return;
  if (g_noting && g_code != "en")
    writeMissing();
  g_code = code;
  std::lock_guard<std::mutex> lock(g_mx);
  g_missing.clear();
  g_missingWritten = 0;
}

void choose(const std::string& code)
{
  changeTo(code);
  save();
  readNow();
}

// What there is in lang\: every .tsv but the empty one of the source and the lists of what's missing.
void look()
{
  g_files = {{"en", "English"}};
  WIN32_FIND_DATAW fd;
  const HANDLE h = FindFirstFileW((dir() + L"*.tsv").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE)
    return;
  do
  {
    std::string code = core::toUtf8(fd.cFileName);
    code.resize(code.size() - 4);
    if (code == "en" || code == "template" || (code.size() > 8 && code.compare(code.size() - 8, 8, ".missing") == 0))
      continue;
    std::string text;
    if (!readFile(dir() + fd.cFileName, &text))
      continue;
    const std::string name = langrules::parse(text.substr(0, 4000)).language;
    g_files.push_back({code, name.empty() ? code : name});
  } while (FindNextFileW(h, &fd));
  FindClose(h);
}

const char* const kHead =
    "# LPDFR's texts. Type your translation after the tab on each line and save: the game shows it within two seconds.\r\n"
    "# A line you leave empty stays English. Save the file as UTF-8. A line that starts with # is a note.\r\n"
    "# %s %d %.1f {place} are gaps the game fills in (a name, a number). Keep them. To change their order, number them:\r\n"
    "# %1$s is the first gap, %2$s the second. One that makes no sense in your language (the s of \"call%s\") may go.\r\n"
    "# To share it: https://github.com/LPDFRMOD/LPDFR/blob/master/docs/wiki/Translating.md\r\n";

// A whole file: every text of this version with what OLD has for it, then the lines OLD has that it doesn't know.
std::string fileText(const std::string& name, const std::string& by, const std::vector<langrules::Line>& old)
{
  std::unordered_map<std::string, std::string> has;
  for (const langrules::Line& l : old)
  {
    std::string& t = has[l.english];
    if (t.empty())
      t = l.translation;
  }
  std::string out = std::string("\xEF\xBB\xBF") + kHead + "@language\t" + name + "\r\n@by\t" + by + "\r\n";
  std::unordered_set<std::string> known;
  size_t at = 0;
  for (const Section& s : kSections)
  {
    out += std::string("\r\n# ---- ") + s.title + " ----\r\n";
    for (int i = 0; i < s.count; ++i, ++at)
    {
      const std::string e = kTexts[at];
      known.insert(e);
      const auto it = has.find(e);
      out += langrules::escaped(e) + "\t" + (it == has.end() ? std::string() : langrules::escaped(it->second)) + "\r\n";
    }
  }
  bool first = true;
  for (const langrules::Line& l : old)
  {
    if (!known.insert(l.english).second)
      continue;
    if (first)
      out += "\r\n# ---- Lines this version of LPDFR has none of: your own, or an older version's ----\r\n";
    first = false;
    out += langrules::escaped(l.english) + "\t" + langrules::escaped(has[l.english]) + "\r\n";
  }
  return out;
}

// A new file with every text in it and no translations, named after the language Windows is in.
void start()
{
  wchar_t locale[LOCALE_NAME_MAX_LENGTH] = {}, native[128] = {};
  std::string code = "my-language", name;
  if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), locale, LOCALE_NAME_MAX_LENGTH, 0) > 0 && wcsncmp(locale, L"en", 2) != 0)
  {
    code = core::toUtf8(locale);
    if (GetLocaleInfoEx(locale, LOCALE_SNATIVELANGUAGENAME, native, 128) > 0)
      name = core::toUtf8(native);
  }
  std::string free = code;
  for (int i = 2; GetFileAttributesW(pathOf(free).c_str()) != INVALID_FILE_ATTRIBUTES; ++i)
    free = code + "-" + std::to_string(i);
  if (!writeFile(pathOf(free), fileText(name, "", {})))
  {
    core::log("language: lang\\%s.tsv couldn't be written (error %lu)", free.c_str(), GetLastError());
    ui::toast("Language", {"The file couldn't be written. See lpdfr.log."});
    return;
  }
  choose(free);
  look();
  ui::toast("Language", {core::fmt("Your new file is mods\\lpdfr\\lang\\%s.tsv.", free.c_str()),
                         "Open it in a text editor or a spreadsheet and type after the English.",
                         "Save it, and the game shows it within two seconds."},
            12.0);
}

// The texts this version of LPDFR brought, put into the file you use. The file as it was is kept beside it (.bak).
void addNew()
{
  std::string text;
  if (!readFile(pathOf(g_code), &text))
    return;
  const langrules::File f = langrules::parse(text);
  const int n = g_now.absent;
  const std::wstring path = pathOf(g_code);
  if (!CopyFileW(path.c_str(), (path + L".bak").c_str(), FALSE) || !writeFile(path, fileText(f.language, f.by, f.lines)))
  {
    core::log("language: %s.tsv couldn't be brought up to date (error %lu)", g_code.c_str(), GetLastError());
    ui::toast("Language", {"The file couldn't be written. See lpdfr.log."});
    return;
  }
  readNow();
  ui::toast("Language", {core::fmt("%d new texts are in %s.tsv, without a translation yet.", n, g_code.c_str()),
                         core::fmt("Your file as it was is %s.tsv.bak.", g_code.c_str())});
}

// Numbers as a gap, so "3 units" and "4 units" are one line.
std::string gapped(const std::string& s)
{
  std::string out;
  for (size_t i = 0; i < s.size(); ++i)
    if (langrules::digit(s[i]))
    {
      while (i + 1 < s.size() && (langrules::digit(s[i + 1]) || (s[i + 1] == '.' && i + 2 < s.size() && langrules::digit(s[i + 2]))))
        ++i;
      out += "%d";
    }
    else
      out += s[i] == '%' ? "%%" : std::string(1, s[i]);
  return out;
}

// Three letters in a row: a word, not a plate or a unit's number.
bool worded(const std::string& s)
{
  int run = 0;
  for (char c : s)
    if ((run = langrules::letter(c) ? run + 1 : 0) == 3)
      return true;
  return false;
}

// Whether the file already has a line for that text (it's only not filled in).
bool listed(const std::string& s)
{
  static const langrules::Book* const all = [] {
    auto* b = new langrules::Book;
    for (const char* t : kTexts)
      b->add(t, t, 0);
    b->ready();
    return b;
  }();
  bool found = false;
  all->translate(s, &found);
  return found;
}

void writeMissing()
{
  std::string out = "\xEF\xBB\xBF# Texts seen in the game that the language file has no line for. Copy the ones to translate into it.\r\n";
  {
    std::lock_guard<std::mutex> lock(g_mx);
    if (g_missing.size() == g_missingWritten)
      return;
    for (const std::string& s : g_missing)
      out += langrules::escaped(s) + "\t\r\n";
    g_missingWritten = g_missing.size();
  }
  writeFile(dir() + wideOf(g_code) + L".missing.tsv", out);
}

int index()
{
  for (size_t i = 0; i < g_files.size(); ++i)
    if (g_files[i].code == g_code)
      return int(i);
  return 0;
}

void step(int by)
{
  if (g_files.size() < 2)
  {
    ui::toast("Language", {"English is the only language here so far.", "Put a translation (.tsv) in mods\\lpdfr\\lang, or start one below."});
    return;
  }
  const int n = int(g_files.size());
  choose(g_files[size_t((index() + by + n) % n)].code);
}
} // namespace

std::string upper(const std::string& s)
{
  std::wstring w = wideOf(s);
  if (!w.empty())
    CharUpperBuffW(&w[0], DWORD(w.size()));
  return core::toUtf8(w);
}

std::string tr(const std::string& s, bool note)
{
  if (!g_on || s.empty())
    return s;
  std::lock_guard<std::mutex> lock(g_mx);
  const auto it = g_cache.find(s);
  if (it != g_cache.end())
    return it->second;
  bool found = false;
  std::string out = g_now.book.translate(s, &found);
  if (!found && note && g_noting && g_missing.size() < 3000 && worded(s) && !listed(s))
    g_missing.insert(gapped(s));
  if (g_cache.size() > 4000) // distances and clocks: a new text each time
    g_cache.clear();
  g_cache.emplace(s, out);
  return out;
}

void load()
{
  core::Ini ini;
  ini.load(core::iniPath());
  std::string code = ini.get("language", "en");
  // A file name, nothing else ("..\x" isn't one).
  if (code.empty() || code.find_first_of("\\/:*?\"<>|") != std::string::npos)
    code = "en";
  changeTo(code);
  g_noting = ini.geti("language_missing", 0) != 0;
  readNow();
}

void tick(double now)
{
  if (g_code == "en")
    return;
  if (now >= g_nextLook)
  {
    g_nextLook = now + 1.5;
    FILETIME t{};
    if (stampOf(pathOf(g_code), &t) && CompareFileTime(&t, &g_stamp) != 0)
    {
      readNow();
      if (g_on)
        core::notify("Translation read again: %d of %d texts done, %d line%s with a problem.", g_now.done, total(),
                     int(g_now.problems.size()), g_now.problems.size() == 1 ? "" : "s");
    }
  }
  if (g_noting && now >= g_nextWrite)
  {
    g_nextWrite = now + 10.0;
    writeMissing();
  }
}

std::string current()
{
  return g_on ? g_now.name : "English";
}

void openPage()
{
  look();
  ui::push({"Language", [](ui::Items& items) {
              items.push_back(ui::action("Language", "What LPDFR shows on the screen is in this language, as far as its file goes. "
                                                     "The voices and voice commands stay English.",
                                         [] { step(1); }));
              items.back().value = [] { return "< " + current() + " >"; };
              items.back().adjust = [](int by) { step(by); };
              if (g_on)
              {
                items.push_back(ui::info("Translated", [] {
                  return core::fmt("%d of %d (%d%%)", g_now.done, total(), g_now.done * 100 / std::max(1, total()));
                }, g_now.by.empty() ? "The rest shows in English." : core::fmt("Translated by %s. The rest shows in English.", g_now.by.c_str())));
                if (!g_now.problems.empty())
                  items.push_back(ui::link(core::fmt("Lines with a problem (%d)", int(g_now.problems.size())),
                                           "These lines of the file are left out until they're put right.", [] {
                    ui::push({"Lines with a problem", [](ui::Items& rows) {
                                for (size_t i = 0; i < g_now.problems.size() && i < 100; ++i)
                                  rows.push_back(ui::info(core::fmt("Line %d", g_now.problems[i].first), {}, g_now.problems[i].second));
                              }});
                  }));
              }
              items.push_back(ui::section("Make a translation"));
              items.push_back(ui::action("Start a new translation",
                                         "Writes a file with every text LPDFR shows to mods\\lpdfr\\lang. Type your language after the "
                                         "English on each line; each time you save, the game shows it.",
                                         start));
              if (g_on && g_now.absent > 0)
                items.push_back(ui::action(core::fmt("Add new texts to this file (%d)", g_now.absent),
                                           "This version of LPDFR has texts your file has no line for. They're added to it, and your "
                                           "translations stay.",
                                           addNew));
              if (g_on)
                items.push_back(ui::toggle("Note what the file doesn't have", &g_noting,
                                           "While you play, texts on the screen with no line in your file are listed in a file of "
                                           "their own beside it, ending in .missing.tsv.",
                                           save));
              items.push_back(ui::action("Open the folder", "Opens mods\\lpdfr\\lang in Windows (it leaves the game's window).", [] {
                CreateDirectoryW(dir().c_str(), nullptr);
                ShellExecuteW(nullptr, L"open", dir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
              }));
            }});
}
}
