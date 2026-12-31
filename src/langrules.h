#pragma once

// Translations of what's on the screen (lang.cpp reads the files): how a line of a translation file is read, and how a
// text finds its translation. Nothing here needs the game, so it can be tried without it.
//
// A line is ENGLISH <tab> TRANSLATION. The English is the text as the source has it, with its gaps: %s, %d, {place}.
// The screen has the finished text ("Copy 3 Adam 12, K9 unit en route to your location."): it's looked up whole first,
// then against the lines with gaps, and a text of several sentences or parts is done part by part. What's in a gap is
// looked up as well ("armed"), or kept as it is (a name). A translation never goes through printf: a gap too many in a
// file can't crash anything, the line is left out and reported.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace langrules
{
inline bool letter(char c)
{
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
inline bool digit(char c)
{
  return c >= '0' && c <= '9';
}
inline bool wordChar(char c)
{
  return letter(c) || digit(c) || c == '\'';
}
inline char low(char c)
{
  return c >= 'A' && c <= 'Z' ? char(c + 32) : c;
}
inline std::string lower(std::string s)
{
  for (char& c : s)
    c = low(c);
  return s;
}
// Two English letters in a row: something to translate (a plate, a time or a number isn't).
inline bool hasWords(const std::string& s)
{
  for (size_t i = 0; i + 1 < s.size(); ++i)
    if (letter(s[i]) && letter(s[i + 1]))
      return true;
  return false;
}

// ---- Gaps ----
struct Piece
{
  enum Kind : uint8_t
  {
    kText,   // TEXT is what it says
    kAny,    // %s
    kNumber, // %d, %.1f
    kChar,   // %c
    kNamed   // {place}: TEXT is its name; {2}: INDEX
  } kind = kText;
  std::string text;
  int index = 0; // %2$s, {2}: that gap of the English (1 the first); 0 the next one of its kind
};

inline std::vector<Piece> pieces(const std::string& s)
{
  std::vector<Piece> out;
  auto text = [&](const std::string& t) {
    if (t.empty())
      return;
    if (out.empty() || out.back().kind != Piece::kText)
      out.push_back({});
    out.back().text += t;
  };
  for (size_t i = 0; i < s.size();)
  {
    if (s[i] == '%')
    {
      size_t j = i + 1;
      if (j < s.size() && s[j] == '%')
      {
        text("%");
        i = j + 1;
        continue;
      }
      int number = 0, index = 0;
      size_t k = j;
      while (k < s.size() && digit(s[k]) && k - j < 3)
        number = number * 10 + (s[k++] - '0');
      if (k > j && k < s.size() && s[k] == '$')
        index = number, j = k + 1;
      while (j < s.size() && strchr("-+#0", s[j]))
        ++j;
      while (j < s.size() && (digit(s[j]) || s[j] == '*' || s[j] == '.'))
        ++j;
      while (j < s.size() && strchr("hlz", s[j]))
        ++j;
      if (j < s.size() && strchr("diuxXfFgGeEsc", s[j]))
      {
        Piece p;
        p.kind = s[j] == 's' ? Piece::kAny : s[j] == 'c' ? Piece::kChar : Piece::kNumber;
        p.index = index;
        out.push_back(p);
        i = j + 1;
        continue;
      }
    }
    else if (s[i] == '{')
    {
      size_t j = i + 1;
      while (j < s.size() && (letter(s[j]) || digit(s[j]) || s[j] == '_'))
        ++j;
      if (j > i + 1 && j < s.size() && s[j] == '}')
      {
        Piece p;
        p.kind = Piece::kNamed;
        p.text = s.substr(i + 1, j - i - 1);
        if (std::all_of(p.text.begin(), p.text.end(), digit) && p.text.size() < 4)
          p.index = std::stoi(p.text);
        out.push_back(p);
        i = j + 1;
        continue;
      }
    }
    text(std::string(1, s[i]));
    ++i;
  }
  return out;
}

struct Pattern
{
  std::vector<Piece> english;           // text and gaps in turn
  std::vector<Piece> out;               // the translation: a gap's INDEX is the English gap it takes (0 the first)
  int gaps = 0;
  size_t weight = 0;                    // letters of the English outside its gaps
};

// Which gap of the English each gap of the translation is. FALSE: it has one the English hasn't got.
inline bool pair(Pattern* p, std::string* why)
{
  std::vector<const Piece*> gaps;
  for (const Piece& e : p->english)
    if (e.kind != Piece::kText)
      gaps.push_back(&e);
  p->gaps = int(gaps.size());
  int nth[5] = {};
  int unnamed = 0;
  for (Piece& o : p->out)
  {
    if (o.kind == Piece::kText)
      continue;
    int found = -1;
    if (o.index > 0)
      found = o.index <= p->gaps ? o.index - 1 : -1;
    else if (o.kind == Piece::kNamed)
    {
      for (int i = 0; i < p->gaps && found < 0; ++i)
        if (gaps[size_t(i)]->kind == Piece::kNamed && gaps[size_t(i)]->text == o.text)
          found = i;
    }
    else
    {
      // The same one of its kind (so "%s ... %d" may come round as "%d ... %s"), else simply the next one.
      int seen = 0, plain = 0, byPlace = -1;
      for (int i = 0; i < p->gaps; ++i)
      {
        const Piece::Kind k = gaps[size_t(i)]->kind;
        if (k == Piece::kNamed)
          continue;
        if (plain++ == unnamed)
          byPlace = i;
        if (k == o.kind && seen++ == nth[o.kind] && found < 0)
          found = i;
      }
      ++nth[o.kind], ++unnamed;
      if (found < 0)
        found = byPlace;
    }
    if (found < 0)
    {
      *why = "the translation has a gap (" + (o.kind == Piece::kNamed ? "{" + o.text + "}" : std::string(o.kind == Piece::kNumber ? "%d" : "%s")) +
             ") the English hasn't got";
      return false;
    }
    o.index = found;
  }
  return true;
}

// Every way T is that English with its gaps filled: GIVE gets what's in each gap, and says when it has seen enough. (With
// two gaps side by side, "%s %s", there are several.)
using Caught = std::vector<std::string>;
inline bool match(const std::vector<Piece>& e, size_t at, const std::string& t, size_t i, Caught* caps, int* work,
                  const std::function<bool(const Caught&)>& give)
{
  if (++*work > 3000)
    return true;
  if (at == e.size())
    return i == t.size() && give(*caps);
  const Piece& p = e[at];
  if (p.kind == Piece::kText)
    return t.compare(i, p.text.size(), p.text) == 0 && match(e, at + 1, t, i + p.text.size(), caps, work, give);
  auto take = [&](size_t end) {
    caps->push_back(t.substr(i, end - i));
    const bool enough = match(e, at + 1, t, end, caps, work, give);
    caps->pop_back();
    return enough;
  };
  if (p.kind == Piece::kNumber)
  {
    size_t j = i;
    if (j < t.size() && (t[j] == '-' || t[j] == '+'))
      ++j;
    const size_t from = j;
    while (j < t.size() && (digit(t[j]) || ((t[j] == '.' || t[j] == ',') && j + 1 < t.size() && digit(t[j + 1]) && j > from)))
      ++j;
    return j > from && take(j);
  }
  if (p.kind == Piece::kChar)
    return i < t.size() && take(i + 1);
  if (at + 1 == e.size()) // the last gap: the rest
    return take(t.size());
  const Piece& next = e[at + 1];
  for (size_t j = i; j <= t.size(); ++j)
  {
    if (next.kind == Piece::kText)
    {
      j = t.find(next.text, j);
      if (j == std::string::npos)
        return false;
    }
    if (take(j))
      return true;
  }
  return false;
}

// ---- The file ----
// \n, \t and \\ in a field.
inline std::string unescaped(const std::string& s)
{
  std::string out;
  for (size_t i = 0; i < s.size(); ++i)
    if (s[i] == '\\' && i + 1 < s.size() && (s[i + 1] == 'n' || s[i + 1] == 't' || s[i + 1] == '\\'))
      out += s[i + 1] == 'n' ? '\n' : s[i + 1] == 't' ? '\t' : '\\', ++i;
    else
      out += s[i];
  return out;
}
inline std::string escaped(const std::string& s)
{
  std::string out;
  for (char c : s)
    if (c == '\\')
      out += "\\\\";
    else if (c == '\n')
      out += "\\n";
    else if (c == '\t')
      out += "\\t";
    else
      out += c;
  if (out.size() > 1 && out.front() == '"' && out.back() == '"') // or it would be read as a spreadsheet's (unquoted)
  {
    std::string q = "\"";
    for (char c : out)
      q += c == '"' ? "\"\"" : std::string(1, c);
    return q + "\"";
  }
  return out;
}
inline std::string trimmed(const std::string& s)
{
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n'))
    ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
    --b;
  return s.substr(a, b - a);
}
// A spreadsheet saves a cell with a quote or a comma in it as "He said ""no""".
inline std::string unquoted(const std::string& s)
{
  if (s.size() < 2 || s.front() != '"' || s.back() != '"')
    return s;
  std::string out;
  for (size_t i = 1; i + 1 < s.size(); ++i)
  {
    if (s[i] == '"')
    {
      if (i + 2 >= s.size() || s[i + 1] != '"')
        return s; // the quotes are the text's own
      ++i;
    }
    out += s[i];
  }
  return out;
}

struct Line
{
  std::string english, translation;
  int number = 0; // in the file, from 1
};
struct File
{
  std::string language, by; // @language, @by
  std::vector<Line> lines;  // the ones with a tab, translated or not
  std::vector<std::pair<int, std::string>> problems;
};

inline File parse(const std::string& text)
{
  File f;
  size_t at = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
  int number = 0;
  while (at < text.size())
  {
    size_t end = text.find('\n', at);
    if (end == std::string::npos)
      end = text.size();
    std::string line = text.substr(at, end - at);
    at = end + 1;
    ++number;
    while (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#' || trimmed(line).empty())
      continue;
    const size_t tab = line.find('\t');
    if (tab == std::string::npos)
    {
      f.problems.push_back({number, "no tab between the English and the translation"});
      continue;
    }
    // Anything after a second tab (a note of the translator's, a spreadsheet's empty columns) isn't part of it.
    const size_t second = line.find('\t', tab + 1);
    const std::string a = line.substr(0, tab), b = line.substr(tab + 1, second == std::string::npos ? second : second - tab - 1);
    if (a == "@language")
      f.language = trimmed(b);
    else if (a == "@by")
      f.by = trimmed(b);
    else if (!a.empty() && a[0] != '@')
    {
      const std::string english = unquoted(a);
      if (english.empty())
        continue;
      std::string said = unquoted(trimmed(b));
      if (english.front() == '"' && english.back() == '"' && (said.empty() || said.front() != '"'))
        said = trimmed(b); // quotes for quotes: they're the translator's own
      f.lines.push_back({trimmed(unescaped(english)), trimmed(unescaped(said)), number});
    }
  }
  return f;
}

// ---- Widths and line breaks of other scripts ----
inline uint32_t codepoint(const std::string& s, size_t i, size_t* next)
{
  const unsigned char c = static_cast<unsigned char>(s[i]);
  size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
  uint32_t v = n == 1 ? c : n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
  size_t k = 1;
  for (; k < n && i + k < s.size() && (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80; ++k)
    v = (v << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
  *next = i + k;
  return v;
}
// Chinese, Japanese, Korean: as wide as it's high.
inline bool wide(uint32_t c)
{
  return (c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0xA4CF) || (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF) ||
         (c >= 0xFE30 && c <= 0xFE4F) || (c >= 0xFF00 && c <= 0xFF60) || (c >= 0xFFE0 && c <= 0xFFE6) || (c >= 0x20000 && c <= 0x3FFFD);
}
inline size_t letters(const std::string& s) // whole characters
{
  size_t n = 0;
  for (char c : s)
    n += (static_cast<unsigned char>(c) & 0xC0) != 0x80;
  return n;
}
// Roughly how wide a text is, in Latin letters.
inline float width(const std::string& s)
{
  float w = 0.f;
  for (size_t i = 0; i < s.size();)
    w += wide(codepoint(s, i, &i)) ? 1.8f : 1.f;
  return w;
}
// How long a text of ours stays up to be read, in seconds: three words a second and a moment to see it. Chinese and the
// like have no spaces between the words: five characters a second there.
inline double readingTime(const std::string& s)
{
  int words = 0, signs = 0;
  bool in = false;
  for (size_t i = 0; i < s.size();)
  {
    const uint32_t c = codepoint(s, i, &i);
    if (wide(c))
      ++signs, in = false;
    else if (c == ' ' || c == '\n')
      in = false;
    else if (!in)
      ++words, in = true;
  }
  return std::max(4.5, std::min(10.0, double(words) / 3.0 + double(signs) / 5.0 + 1.5));
}
// How long the voices take over it (a dispatcher says ten to twelve letters a second), with a moment after. S: the
// English, since that's what they speak whatever is on the screen.
inline double speakingTime(const std::string& s)
{
  return double(letters(s)) / 11.5 + 2.0;
}
inline bool endsWide(const std::string& s)
{
  size_t i = s.size();
  while (i > 0 && (static_cast<unsigned char>(s[i - 1]) & 0xC0) == 0x80)
    --i;
  size_t next;
  return i > 0 && wide(codepoint(s, i - 1, &next));
}

// ---- The translation ----
class Book
{
public:
  std::string (*upper)(const std::string&) = nullptr; // for a heading in capitals; none: ASCII only
  std::vector<std::pair<int, std::string>> problems;

  void add(const std::string& english, const std::string& translation, int number)
  {
    if (english.empty() || translation.empty())
      return;
    Pattern p;
    p.english = pieces(english);
    p.out = pieces(translation);
    std::string why;
    if (!pair(&p, &why))
    {
      problems.push_back({number, why});
      return;
    }
    if (p.gaps == 0)
    {
      const std::string key = p.english.empty() ? english : p.english[0].text;
      const std::string value = p.out.empty() ? translation : p.out[0].text;
      if (plain_.emplace(key, value).second)
      {
        anyCase_.emplace(lower(key), key);
        slurred_.emplace(sober(key), key);
        const std::vector<std::string> a = sentences(key, true), b = sentencesOf(value);
        if (a.size() > 1 && a.size() == b.size())
          for (size_t i = 0; i < a.size(); ++i)
            sentence_.emplace(a[i], b[i]);
      }
      return;
    }
    for (const Piece& e : p.english)
      if (e.kind == Piece::kText)
        p.weight += size_t(std::count_if(e.text.begin(), e.text.end(), letter));
    if (p.weight >= 2)
      patterns_.push_back(std::move(p));
  }

  // After the last add: the lines with gaps, found by a word of theirs.
  void ready()
  {
    std::vector<std::vector<std::string>> words(patterns_.size());
    std::unordered_map<std::string, int> often;
    for (size_t i = 0; i < patterns_.size(); ++i)
    {
      words[i] = sureWords(patterns_[i].english);
      for (const std::string& w : words[i])
        ++often[w];
    }
    for (size_t i = 0; i < patterns_.size(); ++i)
    {
      const std::string* best = nullptr;
      for (const std::string& w : words[i])
        if (!best || often[w] < often[*best])
          best = &w;
      if (best)
        byWord_[*best].push_back(int(i));
      else
        wordless_.push_back(int(i));
    }
  }

  bool empty() const { return plain_.empty() && patterns_.empty(); }

  // S in the other language, as far as the file has it. FOUND: any of it was there (or there was nothing to translate).
  // Where it can be taken apart in several ways, the one that leaves the least in English.
  std::string translate(const std::string& s, bool* found) const
  {
    Work w;
    const Result r = look(s, 0, &w);
    *found = r.found;
    return r.found ? r.text : s;
  }

private:
  std::unordered_map<std::string, std::string> plain_, anyCase_, slurred_;
  std::unordered_map<std::string, std::string> sentence_; // of a text of several, when the translation has as many
  std::vector<Pattern> patterns_;
  std::unordered_map<std::string, std::vector<int>> byWord_;
  std::vector<int> wordless_;

  static std::vector<std::string> wordsOf(const std::string& s)
  {
    std::vector<std::string> out;
    std::string w;
    for (size_t i = 0; i <= s.size(); ++i)
      if (i < s.size() && wordChar(s[i]))
        w += s[i];
      else if (!w.empty())
        out.push_back(w), w.clear();
    return out;
  }

  // The words every text of that shape has whole: not the ones that touch a gap ("%ss").
  static std::vector<std::string> sureWords(const std::vector<Piece>& e)
  {
    std::vector<std::string> out;
    for (size_t k = 0; k < e.size(); ++k)
    {
      if (e[k].kind != Piece::kText)
        continue;
      const std::string& t = e[k].text;
      size_t i = 0;
      while (i < t.size())
      {
        if (!wordChar(t[i]))
        {
          ++i;
          continue;
        }
        const size_t from = i;
        while (i < t.size() && wordChar(t[i]))
          ++i;
        if ((from > 0 || k == 0) && (i < t.size() || k + 1 == e.size()) && i - from >= 2)
          out.push_back(t.substr(from, i - from));
      }
    }
    return out;
  }

  // What a drunk makes of it ("jusht a couple of beersh") and what they meant come out the same.
  static std::string sober(const std::string& s)
  {
    std::string out;
    for (char c : s)
      if (low(c) != 'h' || out.empty() || out.back() != 's')
        out += low(c);
    return out;
  }

  std::string caps(const std::string& s) const
  {
    if (upper)
      return upper(s);
    std::string out = s;
    for (char& c : out)
      if (c >= 'a' && c <= 'z')
        c = char(c - 32);
    return out;
  }

  bool plain(const std::string& s, std::string* out) const
  {
    auto it = plain_.find(s);
    if (it != plain_.end())
    {
      *out = it->second;
      return true;
    }
    // The same text in capitals (a heading), or with its first letter the other way.
    const auto any = anyCase_.find(lower(s));
    if (any == anyCase_.end())
      return false;
    const std::string& key = any->second;
    const bool shout = std::none_of(s.begin(), s.end(), [](char c) { return c >= 'a' && c <= 'z'; });
    if (!shout && s.compare(1, std::string::npos, key, 1, std::string::npos) != 0)
      return false;
    it = plain_.find(key);
    *out = shout ? caps(it->second) : it->second;
    return true;
  }

  // . : , ! ? as the translation's script writes them.
  static std::string mark(char c, const std::string& after)
  {
    if (endsWide(after))
      switch (c)
      {
      case '.': return "\xE3\x80\x82";
      case ':': return "\xEF\xBC\x9A";
      case ',': return "\xEF\xBC\x8C";
      case '!': return "\xEF\xBC\x81";
      case '?': return "\xEF\xBC\x9F";
      }
    return std::string(1, c);
  }

  bool exact(const std::string& s, std::string* out) const
  {
    if (plain(s, out))
      return true;
    if (s.size() > 3 && strchr(".:,!?", s.back()) && s[s.size() - 2] != '.' && plain(s.substr(0, s.size() - 1), out))
    {
      *out += mark(s.back(), *out);
      return true;
    }
    const auto one = sentence_.find(s);
    if (one != sentence_.end())
    {
      *out = one->second;
      return true;
    }
    if (s.size() > 4 && s[1] == '-' && low(s[0]) == low(s[2]) && letter(s[0])) // "N-No, nothing."
      return exact(s.substr(2), out);
    if (s.find("sh") != std::string::npos)
    {
      const auto it = slurred_.find(sober(s));
      if (it != slurred_.end())
      {
        *out = plain_.find(it->second)->second;
        return true;
      }
    }
    return false;
  }

  const Pattern* best(const std::string& s) const
  {
    const Pattern* found = nullptr;
    auto tryIt = [&](int i) {
      const Pattern& p = patterns_[size_t(i)];
      if (found && (p.weight < found->weight || (p.weight == found->weight && p.gaps >= found->gaps)))
        return;
      Caught c;
      int work = 0;
      bool fits = false;
      match(p.english, 0, s, 0, &c, &work, [&](const Caught&) { return fits = true; });
      if (fits)
        found = &p;
    };
    std::vector<std::string> words = wordsOf(s);
    std::sort(words.begin(), words.end());
    words.erase(std::unique(words.begin(), words.end()), words.end());
    for (const std::string& w : words)
    {
      const auto it = byWord_.find(w);
      if (it != byWord_.end())
        for (int i : it->second)
          tryIt(i);
    }
    for (int i : wordless_)
      tryIt(i);
    return found;
  }

  struct Result
  {
    bool found = false;
    std::string text;
    int left = 0; // letters still in English (names too)
  };
  struct Work
  {
    int steps = 0;
    std::unordered_map<std::string, Result> done;
  };

  static int count(const std::string& s)
  {
    return int(std::count_if(s.begin(), s.end(), letter));
  }

  Result filled(const Pattern& p, const std::string& s, int depth, Work* w) const
  {
    Result r;
    Caught c;
    int work = 0, ways = 0;
    match(p.english, 0, s, 0, &c, &work, [&](const Caught& caps) {
      Result now;
      now.found = true;
      std::vector<Result> in;
      for (const std::string& cap : caps)
      {
        in.push_back(look(cap, depth + 1, w));
        now.left += in.back().left;
      }
      for (const Piece& o : p.out)
        if (o.kind == Piece::kText)
          now.text += o.text;
        else if (size_t(o.index) < caps.size())
          now.text += in[size_t(o.index)].found ? in[size_t(o.index)].text : caps[size_t(o.index)];
      better(&r, now);
      return r.left == 0 || ++ways >= 24;
    });
    return r;
  }

  static void better(Result* r, const Result& now)
  {
    if (now.found && (!r->found || now.left < r->left))
      *r = now;
  }

  // Where one sentence ends and the next begins: after ". ", "! ", "? ". SMALL: also where the next one starts in
  // lowercase ("Great question. my sister's house."), which may be an abbreviation.
  static std::vector<std::string> sentences(const std::string& s, bool small = false)
  {
    std::vector<std::string> out;
    size_t from = 0;
    for (size_t i = 0; i + 2 < s.size(); ++i)
      if ((s[i] == '.' || s[i] == '!' || s[i] == '?') && s[i + 1] == ' ' && i > from + 1)
      {
        size_t next = i + 2;
        while (next < s.size() && s[next] == ' ')
          ++next;
        if (next < s.size() && (small || !(s[next] >= 'a' && s[next] <= 'z')))
        {
          out.push_back(s.substr(from, i + 1 - from));
          from = next;
          i = next;
        }
      }
    out.push_back(s.substr(from));
    return out;
  }

  // The same of a translation, in its own script.
  static std::vector<std::string> sentencesOf(const std::string& s)
  {
    std::vector<std::string> out;
    std::string now;
    for (size_t i = 0; i < s.size();)
    {
      size_t next;
      const uint32_t c = codepoint(s, i, &next);
      now += s.substr(i, next - i);
      i = next;
      const bool full = c == 0x3002 || c == 0xFF01 || c == 0xFF1F;
      if (i < s.size() && (full || ((c == '.' || c == '!' || c == '?') && s[i] == ' ')) && now.size() > 2)
      {
        out.push_back(trimmed(now));
        now.clear();
      }
    }
    if (!trimmed(now).empty())
      out.push_back(trimmed(now));
    return out;
  }

  static std::vector<std::string> cut(const std::string& s, const std::string& at, size_t most)
  {
    std::vector<std::string> out;
    size_t from = 0;
    while (out.size() + 1 < most)
    {
      const size_t i = s.find(at, from);
      if (i == std::string::npos)
        break;
      out.push_back(s.substr(from, i - from));
      from = i + at.size();
    }
    out.push_back(s.substr(from));
    return out;
  }

  // Each part on its own, put back together with BETWEEN. Not found: fewer than LEAST of them were there.
  Result parts(const std::vector<std::string>& p, const std::string& between, size_t least, int depth, Work* w) const
  {
    Result r;
    size_t done = 0;
    for (size_t i = 0; i < p.size(); ++i)
    {
      const Result in = look(p[i], depth + 1, w);
      done += in.found && hasWords(p[i]) ? 1 : 0;
      r.left += in.left;
      if (i > 0) // (no space after a full-width mark)
        r.text += between[0] == ' ' && wideMark(r.text) ? between.substr(1) : between;
      r.text += in.found ? in.text : p[i];
    }
    r.found = done >= std::max<size_t>(1, least);
    return r;
  }
  static bool wideMark(const std::string& s)
  {
    if (s.size() < 3)
      return false;
    const std::string e = s.substr(s.size() - 3);
    return e == "\xE3\x80\x82" || e == "\xEF\xBC\x9A" || e == "\xEF\xBC\x8C" || e == "\xEF\xBC\x81" || e == "\xEF\xBC\x9F";
  }

  Result look(const std::string& whole, int depth, Work* w) const
  {
    Result r;
    if (!hasWords(whole))
    {
      r.found = true;
      r.text = whole;
      return r;
    }
    size_t a = 0, b = whole.size();
    while (a < b && whole[a] == ' ')
      ++a;
    while (b > a && whole[b - 1] == ' ')
      --b;
    const std::string s = whole.substr(a, b - a);
    const auto it = w->done.find(s);
    if (it != w->done.end())
      r = it->second;
    else
    {
      r = core(s, depth, w);
      if (!r.found)
        r.left = count(s);
      w->done[s] = r;
    }
    if (r.found)
      r.text = whole.substr(0, a) + r.text + whole.substr(b);
    return r;
  }

  // Put together piece by piece in the code ("... comes back" and " clear, no wants or warrants."): the longest known
  // end, and what's before it on its own.
  Result ending(const std::string& s, int depth, Work* w) const
  {
    Result r;
    int tries = 0;
    for (size_t i = s.find(' '); i != std::string::npos && ++tries < 60; i = s.find(' ', i + 1))
    {
      const std::string rest = s.substr(i + 1);
      if (rest.size() < 8)
        break;
      Result end;
      end.found = exact(rest, &end.text);
      if (!end.found)
      {
        const Pattern* p = best(rest);
        if (!p || p->weight < 8 || p->english.front().kind != Piece::kText)
          continue;
        end = filled(*p, rest, depth, w);
      }
      std::string before = s.substr(0, i);
      if (before.back() == ',') // the comma starts the piece in the code
      {
        before.pop_back();
        end.text = mark(',', end.text) + (endsWide(end.text) ? "" : " ") + end.text;
      }
      else
        end.text = " " + end.text;
      const Result start = look(before, depth + 1, w);
      end.text = (start.found ? start.text : before) + end.text;
      end.left += start.left;
      better(&r, end);
      if (r.left == 0)
        break;
    }
    return r;
  }

  Result core(const std::string& given, int depth, Work* w) const
  {
    Result r;
    std::string s = given;
    for (size_t hic; (hic = s.find("*hic*")) != std::string::npos;)
      s.erase(hic > 0 ? hic - 1 : 0, hic > 0 ? 6 : 5);
    if (s.empty())
      return r;
    if (exact(s, &r.text))
    {
      r.found = true;
      return r;
    }
    if (depth > 6 || s.size() > 1200 || ++w->steps > 400)
      return r;
    // Lines and parts set apart: each is its own.
    if (s.find('\n') != std::string::npos && (r = parts(cut(s, "\n", 200), "\n", 1, depth, w)).found)
      return r;
    r = {};
    if (const Pattern* p = best(s))
      r = filled(*p, s, depth, w);
    if (r.found && r.left == 0)
      return r;
    for (const char* bar : {"  \xC2\xB7  ", " \xC2\xB7 ", "  \xE2\x80\xBA  ", "   "})
      if (s.find(bar) != std::string::npos)
      {
        better(&r, parts(cut(s, bar, 40), bar, 1, depth, w));
        break;
      }
    const std::vector<std::string> said = sentences(s);
    if (said.size() > 1)
      better(&r, parts(said, " ", 1, depth, w));
    if (r.found && r.left == 0)
      return r;
    auto inside = [&](const std::string& head, const std::string& in, const std::string& tail) {
      Result now = look(in, depth + 1, w);
      now.text = head + now.text + tail;
      better(&r, now);
    };
    if (s.size() > 2 && s[0] == '-' && s[1] == ' ') // a list's line
      inside("- ", s.substr(2), "");
    if (s.size() > 2 && s.front() == '(' && s.back() == ')')
      inside("(", s.substr(1, s.size() - 2), ")");
    if (s.size() > 2 && s.front() == '"' && s.back() == '"')
      inside("\"", s.substr(1, s.size() - 2), "\"");
    const size_t colon = s.find(": ");
    if (colon != std::string::npos)
      better(&r, parts({s.substr(0, colon + 1), s.substr(colon + 2)}, " ", 1, depth, w));
    if (s.back() == ')')
    {
      const size_t open = s.rfind(" (");
      if (open != std::string::npos && open > 0)
        better(&r, parts({s.substr(0, open), s.substr(open + 1)}, " ", 1, depth, w));
    }
    if (s.find(", ") != std::string::npos)
    {
      const std::vector<std::string> list = cut(s, ", ", 40);
      better(&r, parts(list, ", ", (list.size() + 1) / 2, depth, w));
    }
    // Longer shots, for what's still in English.
    if (!r.found || r.left * 3 > count(s))
    {
      const std::vector<std::string> loose = sentences(s, true);
      if (loose.size() > said.size())
        better(&r, parts(loose, " ", 1, depth, w));
      better(&r, ending(s, depth, w));
    }
    return r;
  }
};
}
