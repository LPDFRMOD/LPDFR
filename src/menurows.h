#pragma once

// How the menu's rows are laid out: a label or a value too long for one line goes on over the next ones and the row
// grows with it (nothing is cut off), and the page scrolls by the rows' real heights. Text is measured by whoever
// calls (a function from a text to its width), so it can be tried without the game.

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "langrules.h"

namespace menurows
{
using Measure = std::function<float(const std::string&)>;

inline size_t nextChar(const std::string& s, size_t i) // the start of the next whole UTF-8 character
{
  ++i;
  while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80)
    ++i;
  return i;
}

// Chinese and Japanese have no spaces: a line may end after any character, but not before a closing mark or after an
// opening one.
inline bool closes(uint32_t c)
{
  switch (c)
  {
  case 0x3001: case 0x3002: case 0x3009: case 0x300B: case 0x300D: case 0x300F: case 0x3011: case 0x30FC:
  case 0xFF01: case 0xFF05: case 0xFF09: case 0xFF0C: case 0xFF0E: case 0xFF1A: case 0xFF1B: case 0xFF1F:
  case 0x2019: case 0x201D: case 0x2026: case 0x00B7:
  case '.': case ',': case '!': case '?': case ':': case ';': case ')': case '%':
    return true;
  }
  return false;
}
inline bool opens(uint32_t c)
{
  switch (c)
  {
  case 0x3008: case 0x300A: case 0x300C: case 0x300E: case 0x3010: case 0xFF08: case 0x2018: case 0x201C: case '(':
    return true;
  }
  return false;
}

// Costly: a press on it can't be taken back.
enum class Kind { Heading, Text, Action, Costly };

// The rows that are, by their labels as the code has them (the English): the highlight never comes to one of these by
// itself.
inline bool costly(const std::string& label)
{
  for (const char* t : {"10-99", "Code 4", "Call off", "Call it off", "Cancel t", "Decline the call", "Delete it", "End my shift",
                        "Forget patrol cars", "Go off duty", "Let go with a warning", "Release"})
    if (label.rfind(t, 0) == 0)
      return true;
  return label.rfind("Send ", 0) == 0 && label.size() > 10 && label.compare(label.size() - 5, 5, " home") == 0; // (a partner)
}

// The row a page opens on: the first one that does something, past the few lines above it that are only there to read. A
// page that begins with more of those, or with a costly row under them, opens at its top.
constexpr int kTextsAbove = 3;
inline int firstRow(const std::vector<Kind>& rows)
{
  int texts = 0, first = -1;
  for (int i = 0; i < int(rows.size()) && texts <= kTextsAbove; ++i)
  {
    if (rows[size_t(i)] == Kind::Action)
      return i;
    if (rows[size_t(i)] == Kind::Costly && first >= 0)
      return first;
    if (rows[size_t(i)] == Kind::Text)
      ++texts, first = first < 0 ? i : first;
  }
  return std::max(0, first);
}

// The row under the highlight went and another one stands there now (AT): a costly one makes way for the nearest above it
// that isn't, or else below.
inline int landOn(const std::vector<Kind>& rows, int at)
{
  const int n = int(rows.size());
  if (at < 0 || at >= n || rows[size_t(at)] != Kind::Costly)
    return at;
  for (int step : {-1, 1})
    for (int i = at + step; i >= 0 && i < n; i += step)
      if (rows[size_t(i)] == Kind::Action || rows[size_t(i)] == Kind::Text)
        return i;
  return at;
}

// Words into lines no wider than WIDTH; a word wider than that is broken. Never empty.
inline std::vector<std::string> wrap(const std::string& text, float width, const Measure& measure)
{
  std::vector<std::string> out;
  std::string line, word;
  float lineW = 0.f;
  const float between = std::max(0.f, measure("a b") - measure("ab"));
  bool glued = false; // the word goes on straight from the one before it
  uint32_t last = 0;  // the word's last character
  auto put = [&] {
    if (word.empty())
      return;
    float w = measure(word);
    const float space = glued ? 0.f : between;
    if (!line.empty() && lineW + space + w > width)
    {
      out.push_back(line);
      line.clear();
      lineW = 0.f;
    }
    while (line.empty() && w > width && nextChar(word, 0) < word.size())
    {
      size_t n = nextChar(word, 0);
      while (n < word.size() && measure(word.substr(0, nextChar(word, n))) <= width)
        n = nextChar(word, n);
      out.push_back(word.substr(0, n));
      word.erase(0, n);
      w = measure(word);
    }
    lineW = line.empty() ? w : lineW + space + w;
    line += (line.empty() || glued ? "" : " ") + word;
    word.clear();
    glued = false;
  };
  for (size_t i = 0; i < text.size();)
  {
    size_t next = i + 1;
    if (text[i] == ' ' || text[i] == '\n')
    {
      put();
      if (text[i] == '\n' && !line.empty())
        out.push_back(line), line.clear(), lineW = 0.f;
    }
    else
    {
      const uint32_t c = langrules::codepoint(text, i, &next);
      if (!word.empty() && (langrules::wide(c) || langrules::wide(last)) && !closes(c) && !opens(last))
      {
        put();
        glued = true;
      }
      word.append(text, i, next - i);
      last = c;
    }
    i = next;
  }
  put();
  if (!line.empty() || out.empty())
    out.push_back(line);
  return out;
}

struct Row
{
  std::vector<std::string> label, value;
  int valueFrom = 0; // the line the value starts on (0: beside the label)
  int lines = 1;
};

// ROOM: the row's width; FIXED: what a switch or an arrow at its right end takes (then there's no VALUE); GAP: between
// the label and the value.
inline Row row(const std::string& label, const std::string& value, float fixed, float room, float gap, const Measure& measure)
{
  Row r;
  if (value.empty())
  {
    r.label = wrap(label, fixed > 0.f ? room - fixed - gap : room, measure);
    r.lines = int(r.label.size());
    return r;
  }
  const float lw = measure(label), vw = measure(value);
  if (lw + gap + vw <= room)
  {
    r.label = {label}, r.value = {value};
    return r;
  }
  // The label over more lines beside the value, the value over more lines beside the label, or the value under the
  // label: whichever takes the fewest lines.
  Row best;
  best.label = wrap(label, room, measure);
  best.value = wrap(value, room, measure);
  best.valueFrom = int(best.label.size());
  best.lines = best.valueFrom + int(best.value.size());
  auto beside = [&](float labelRoom, float valueRoom) {
    if (labelRoom < room * 0.3f || valueRoom <= 0.f)
      return;
    Row b;
    b.label = wrap(label, labelRoom, measure);
    b.value = wrap(value, valueRoom, measure);
    b.lines = int(std::max(b.label.size(), b.value.size()));
    if (b.lines < best.lines)
      best = b;
  };
  beside(room - gap - vw, vw);
  if (room - gap - lw >= room * 0.3f)
    beside(lw, room - gap - lw);
  return best;
}

// Which rows show: from SCROLL (kept as it is while it can be) so that SEL shows whole, with the heading above it when
// there is room, and no empty space at the end while rows are hidden at the start. Returns how many show.
inline int window(const std::vector<float>& h, const std::vector<bool>& heading, int sel, float room, int* scroll)
{
  const int n = int(h.size());
  if (n == 0)
    return *scroll = 0;
  sel = std::max(0, std::min(n - 1, sel));
  auto sum = [&](int a, int b) { // rows a..b
    float s = 0.f;
    for (int i = a; i <= b; ++i)
      s += h[size_t(i)];
    return s;
  };
  constexpr float kSlack = 0.0001f;
  int from = std::max(0, std::min(n - 1, *scroll));
  int want = sel;
  while (want > 0 && heading[size_t(want - 1)] && sum(want - 1, sel) <= room + kSlack)
    --want;
  from = std::min(from, want);
  while (from < sel && sum(from, sel) > room + kSlack)
    ++from;
  while (from > 0 && sum(from - 1, n - 1) <= room + kSlack)
    --from;
  *scroll = from;
  int count = 1;
  while (from + count < n && sum(from, from + count) <= room + kSlack)
    ++count;
  return count;
}
} // namespace menurows
