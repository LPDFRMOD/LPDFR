#!/usr/bin/env python3
"""Every text LPDFR shows, collected from the source: what a translation can translate.

  python tools/gen_lang.py            writes src/lang_texts.inc (built into the mod: the game writes a player's new
                                      translation file from it) and lang/template.tsv (the same, for GitHub)
  python tools/gen_lang.py --check    says whether those two are up to date (and changes nothing)
  python tools/gen_lang.py --list     prints the texts, with their section

A text put together in the code comes out as one line with its gaps: "Booked " + name + " at " + place is
"Booked %s at %s", and core::fmt("%d calls", n) stays "%d calls". The pieces inside a gap ("s" or "", "armed" or
"unarmed") are lines of their own. What's only logged, compared, looked up or stored is left out.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "src")

# What a translator sees as the sections of the file, in this order: the ones on screen the most come first.
SECTIONS = [
    ("Menus and settings", ["main.cpp", "mainmenu.cpp", "ui.cpp", "input.cpp", "lang.cpp", "langrules.h", "careerrules.h", "career.cpp", "duty.cpp", "armory.cpp",
                            "fleet.cpp", "undercover_cars.inc", "agencies.inc", "agencies.cpp", "uniform.cpp", "uniforms.cpp",
                            "shiftscreen.cpp", "shiftpanel.cpp", "repair.cpp"]),
    ("On the screen: status bar, cards, radar, plate reader", ["hud.cpp", "bare.cpp", "bare.h", "barerules.h", "radar.cpp", "platereader.cpp", "core.cpp", "tow.cpp",
                                                              "street.cpp", "clearway.cpp", "carlooks.inc", "xprules.h", "xpbar.cpp"]),
    ("The laptop (MDT)", ["mdt.cpp", "mdtpages.cpp", "mdtcam.h"]),
    ("Charges and court", ["chargelist.h", "charges.cpp", "charges.h", "court.cpp", "judge.cpp", "chargerules.h",
                           "evidence.cpp", "evidencerules.h", "evidencescene.cpp", "scenerules.h", "evidencepages.cpp", "evidencewords.h"]),
    ("People: stops, arrests, searches", ["contacts.cpp", "persona.cpp", "arrestscene.cpp", "cuffing.h"]),
    ("Units, pursuits and other services", ["backup.cpp", "pursuit.cpp", "partner.cpp", "tactics.cpp", "coroner.cpp", "ems.cpp",
                                            "air.cpp", "chaseroute.h", "transport.cpp", "codefive.cpp", "codefiverules.h"]),
    ("Dispatch and the radio", ["dispatch.cpp", "radio.cpp", "ambient.cpp", "town.cpp", "voice.cpp"]),
    ("Calls", ["callouts.cpp"]),
    ("Everything else", None),
    ("What people say (subtitles: the voices stay English)", ["lines.cpp", "questions.cpp", "talk.cpp"]),
    ("The stories behind calls (subtitles and notes: the voices stay English)", ["cases.cpp", "stories.inc"]),
]
# The last section: texts that start in lowercase, mostly pieces of a longer one ("on foot", "heading %s"). Some are only
# ever in the log; which ones can't be told from the source, so they're optional and not counted in "how much is done".
PIECES = "Pieces of longer texts: optional, do the ones you see on the screen in English"

# No text of these is on the screen (what the microphone listens for, the voice service, names of places and people).
SKIP_FILES = {"lang_texts.inc", "places.inc", "agency_recipes.inc", "eleven.cpp", "crash.cpp", "natives.cpp", "natives.h",
              "discord.cpp", "counter.cpp", "elights.cpp", "vparts.cpp", "weaponparts.cpp", "wash.cpp", "anim.cpp", "game.cpp",
              "offroad.cpp", "offroad.h", "approach.cpp", "approach.h", "pathdrive.h", "slot_locks.inc", "slots.inc",
              "paint_candidates.inc", "paints.inc", "radiofx.h", "wayin.h", "safespot.h", "gurney.h", "lightbar.cpp",
              "airlight.cpp", "wraith_art.inc", "wraithart.h", "wraithstate.h", "threats.cpp", "cards.cpp", "cards.h", "platestyles.inc"}
# Of this file, only what's given to these is shown: the rest is what the microphone listens for.
ONLY = {"voice.cpp": {"notify", "say", "pick"}}
# Lowercase words on their own are nearly always ids ("dui", "roadrage"): only these are on the screen.
KEEP = set("""ahead behind left right front rear north south east west northwest northeast southwest southeast select close done pointer
pages tabs search type back male female heavy light mph vehicle patients running heading searching""".split())
# Only in the log, put together before it gets there.
LOG_ONLY = {"still in a lane there", "nothing nearer", "nowhere good", "held up on the road", "AH3 76Y", "K42 9TB",
            "it wasn't your driving", "it was %s who killed them", "they died of what you did when they were a danger",
            "LPDFR stops", "everybody is out, and no backup here", "nobody free to look into the car", "nothing on the driver",
            "somebody is running", "the car is clear", "the driver isn't the wanted owner", "you called it off", "code five",
            "nothing on them", "your backup's guns are on them"}
# Tables of people's names, streets and the like: names stay as they are.
SKIP_TABLES = re.compile(r"^(kLog\w*|kFirst\w*|kLast\w*|kStreets?|kCities|kPhonetic|kUnits|kChatterUnits|kBoard|kCarNames|kKeep|kPatrolling|kWidest|letters)$")
# The radio's alphabet, in callsigns (3 Adam 12): names, the same in every language.
PHONETIC = set("""Adam Boy Charles David Edward Frank George Henry Ida John King Lincoln Mary Nora Ocean Paul Queen Robert Sam Tom Union
Victor William X-ray Young Zebra""".split())
# What's given to these is looked up, compared, logged or stored, not shown.
SKIP_CALLS = {"log", "logOnly", "unplayed", "riseOver", "riseForced", "get", "geti", "getf", "set", "seti", "setf", "joaat", "rfind", "find", "compare", "strcmp", "strncmp", "strstr",
              "_stricmp", "_wfopen", "fopen", "fprintf", "is", "GetProcAddress", "GetModuleHandleA", "LoadLibraryA", "getBool",
              "drawImage", "regex", "find_first_of", "find_last_of", "find_first_not_of", "find_last_not_of", "erase", "sfx", "strtok",
              "static_assert", "hash", "H", "J", "clip", "bone", "sscanf", "strchr", "substr", "starts", "startsWith", "emit", "publish",
              "subscribe", "registerCommand", "jsonText", "jsonGet"}

TOKEN = re.compile(r"""
    (?P<comment>//[^\n]*|/\*.*?\*/)
  | (?P<raw>(?:u8|L|u|U)?R"(?P<d>[^()\s\\]{0,16})\((?P<rawtext>.*?)\)(?P=d)")
  | (?P<wide>(?:L|u|U)"(?:\\.|[^"\\\n])*")
  | (?P<str>(?:u8)?"(?:\\.|[^"\\\n])*")
  | (?P<chr>L?'(?:\\.|[^'\\\n])+')
  | (?P<num>\.?\d(?:[eEpP][+-]|[\w.'])*)
  | (?P<id>[A-Za-z_]\w*(?:\s*::\s*~?[A-Za-z_]\w*)*)
  | (?P<op>->|\+\+|--|<<=|>>=|<=|>=|==|!=|&&|\|\||\+=|-=|\*=|/=|<<|>>|::|[-+*/%&|^~!<>=?:;,.(){}\[\]\#\\])
  | (?P<ws>\s+)
  | (?P<other>.)
""", re.X | re.S)

ESC = {"n": "\n", "t": "\t", "r": "\r", "0": "\0", "a": "\a", "b": "\b", "f": "\f", "v": "\v", "e": "\x1b"}


def unescape(s):
    out = bytearray()
    i = 0
    while i < len(s):
        c = s[i]
        if c != "\\":
            out += c.encode("utf-8")
            i += 1
            continue
        n = s[i + 1]
        if n == "x":
            m = re.match(r"[0-9a-fA-F]+", s[i + 2:])
            out.append(int(m.group(0), 16) & 0xFF)
            i += 2 + len(m.group(0))
        elif n in "01234567":
            m = re.match(r"[0-7]{1,3}", s[i + 1:])
            out.append(int(m.group(0), 8) & 0xFF)
            i += 1 + len(m.group(0))
        elif n in "uU":
            k = 4 if n == "u" else 8
            out += chr(int(s[i + 2:i + 2 + k], 16)).encode("utf-8")
            i += 2 + k
        else:
            out += ESC.get(n, n).encode("utf-8")
            i += 2
    return out.decode("utf-8", "replace")


def tokens(text):
    text = re.sub(r"^[ \t]*#(?:[^\n\\]|\\.|\\\n)*", "", text, flags=re.M)  # preprocessor lines
    out = []
    for m in TOKEN.finditer(text):
        k = m.lastgroup
        if k == "rawtext" or m.group("raw"):
            out.append(("raw", m.group("rawtext")))
        elif m.group("str"):
            s = m.group("str")
            v = unescape(s[s.index('"') + 1:-1])
            if out and out[-1][0] == "str":
                out[-1] = ("str", out[-1][1] + v)  # "a" "b": one text
            else:
                out.append(("str", v))
        elif m.group("chr"):
            out.append(("chr", unescape(m.group("chr").lstrip("L")[1:-1])))
        elif m.group("num"):
            out.append(("num", m.group("num")))
        elif m.group("id"):
            out.append(("id", re.sub(r"\s", "", m.group("id"))))
        elif m.group("op"):
            out.append(("op", m.group("op")))
    return out


def percent(text):
    """A % that isn't a gap (100% sure) is %% in the list, as in a printf text."""
    return re.sub(GAP.pattern + "|%", lambda m: "%%" if m.group(0) == "%" else m.group(0), text)


CLOSE = {"(": ")", "[": "]", "{": "}"}


def tree(toks):
    """Brackets as nested lists: ("group", "(", [...])."""
    root = []
    stack = [(None, root)]
    for t in toks:
        if t[0] == "op" and t[1] in CLOSE:
            g = []
            stack[-1][1].append(("group", t[1], g))
            stack.append((t[1], g))
        elif t[0] == "op" and t[1] in ")]}":
            if len(stack) > 1:
                stack.pop()
        else:
            stack[-1][1].append(t)
    return root


SPLIT = {",", ";", "?", ":", "=", "==", "!=", "&&", "||", "+=", "<<", "<", ">", "<=", ">=", "-="}


class Collector:
    def __init__(self):
        self.found = []  # (text, the call it was given to)

    def add(self, text, callee):
        self.found.append((text, callee))

    def walk(self, node, callee, table):
        """node: a token list. Splits it into expressions, and each expression at its +."""
        part = []
        before = None
        named = False  # NAME[] = {...} of a table to skip
        for t in node + [("op", ";")]:
            if t[0] == "op" and t[1] in SPLIT:
                if not named:
                    self.expression(part, callee, table, before, t[1])
                named = t[1] == "=" and any(x[0] == "id" and SKIP_TABLES.match(x[1].split("::")[-1]) for x in part)
                before = t[1]
                part = []
            else:
                part.append(t)

    def expression(self, part, callee, table, before, after):
        if not part:
            return
        operands = [[]]
        for t in part:
            if t == ("op", "+"):
                operands.append([])
            else:
                operands[-1].append(t)
        compared = before in ("==", "!=") or after in ("==", "!=")
        out = ""
        words = False
        for o in operands:
            text = self.operand(o, callee, table)
            if text is None:
                out += "%s"
            else:
                out += text
                words = True
        if words and not compared:
            self.add(out, callee)

    def operand(self, o, callee, table):
        """The text of one operand, or None for a gap. Texts inside a gap are collected on their own."""
        while o and o[0][0] == "id" and o[0][1] in ("return", "const", "else", "case", "throw", "co_return"):
            o = o[1:]
        if len(o) == 1:
            t = o[0]
            if t[0] in ("str", "chr"):
                return percent(t[1])
            if t[0] == "raw":
                self.raw(t[1])
                return None
            if t[0] == "group":
                if t[1] == "(" and not any(x[0] == "op" and x[1] in SPLIT for x in t[2]):
                    return self.joined(t[2], callee, table)
                self.walk(t[2], callee, table)
                return None
            return None
        # std::string("..."), core::fmt("...", ...)
        if len(o) == 2 and o[0][0] == "id" and o[1][0] == "group" and o[1][1] in "({":
            name = o[0][1].split("::")[-1]
            args = o[1][2]
            if name == "string" and args and not any(x[0] == "op" and x[1] in SPLIT for x in args):
                return self.joined(args, name, table)
            if name == "fmt" and args and args[0][0] == "str":
                self.walk(args[1:], name, table)
                return args[0][1] if words_in(args[0][1]) else None
        self.scan(o, callee, table)
        return None

    def joined(self, toks, callee, table):
        operands = [[]]
        for t in toks:
            if t == ("op", "+"):
                operands.append([])
            else:
                operands[-1].append(t)
        out, words = "", False
        for o in operands:
            text = self.operand(o, callee, table)
            out += "%s" if text is None else text
            words = words or text is not None
        return out if words else None

    def scan(self, o, callee, table):
        """Calls, initialisers, lambdas: into each bracket, with the name of what it belongs to."""
        name = callee
        for i, t in enumerate(o):
            if t[0] == "id":
                name = t[1].split("::")[-1]
                if name in ("if", "while", "for", "switch"):
                    name = callee
            elif t[0] == "group":
                inside = table
                for back in o[:i]:
                    if back[0] == "id" and SKIP_TABLES.match(back[1].split("::")[-1]):
                        inside = True
                if name in SKIP_CALLS and t[1] in "([":
                    # looked up or logged; a lambda or a call further in may still show something
                    self.inner(t[2], table)
                elif not inside:
                    self.walk(t[2], name if t[1] == "(" else callee, table)
            elif t[0] == "str" and len(o) > 1:
                # beside something this doesn't know ("x"[i], a macro): on its own
                self.add(percent(t[1]), callee)
            elif t[0] == "raw":
                self.raw(t[1])

    def inner(self, toks, table):
        for t in toks:
            if t[0] == "group" and t[1] == "{":
                self.walk(t[2], "", table)

    def raw(self, text):
        """callouts.ini as it ships: titles, details and what's said."""
        for line in text.split("\n"):
            m = re.match(r"\s*(title|details|on_scene)\s*=\s*(.+)$", line)
            e = re.match(r"\s*event\s*=.*?->\s*(?:say|radio|notify)\s*:\s*(.+)$", line)
            for v in (m.group(2) if m else e.group(1) if e else "").split("|"):
                if v.strip():
                    self.add(v.strip(), "callouts.ini")


# Keys, as lpdfr.ini and the key caps have them.
KEYS = set("""NONE LB RB LT RT LS RS RMB LMB VIEW MENU NUMPAD NUM ENTER RETURN BACK BACKSPACE TAB SPACE INSERT DELETE HOME END PAGEUP
PAGEDOWN UP DOWN LEFT RIGHT NUM* NUM+ NUM- NUM. PAUSE SCROLLLOCK Num Num* Num+ Num- Num. Esc""".split()) - {"SPACE"}

GAP = re.compile(r"%(?:\d+\$)?[-+#0]*(?:\d+|\*)?(?:\.(?:\d+|\*))?(?:hh|h|ll|l|z|I64)?[diufFgGeExXscp]|%%|\{[A-Za-z_]\w*\}")


def words_in(s):
    return re.findall(r"[A-Za-z]{2,}", GAP.sub(" ", s))


UNITS = {"ft", "mi", "km", "mph", "min", "mg", "lb", "sec", "am", "pm"}


def shown(text, callee):
    """Whether that looks like something on the screen."""
    if callee in SKIP_CALLS or text in LOG_ONLY:
        return False
    t = text.strip().lstrip("\ufeff")
    if t.startswith(("#", "@")):  # the notes at the top of a translation file (lang.cpp)
        return False
    w = words_in(t)
    if not w:
        return False
    bare = GAP.sub("", t)
    if "\0" in t or "\x1b" in t or "\ufffd" in t:
        return False
    if re.search(r"https?://|\\\\|\.(?:dll|asi|lua|png|wav|mp3|log|exe|ytd|rpf|json|txt)\b(?!\w)", bare) and " " not in t:
        return False
    if re.search(r"</?[a-z]+[ >]|xml|\{\"|\":|\[(?:laughs|sighs|shout)", t):
        return False
    if " " not in t:
        if re.search(r"[_/\\=<>|@#]", bare) or re.search(r"[a-z][A-Z]", bare) or re.search(r"\w\.\w", bare):
            return False
        if re.search(r"[a-zA-Z]\d|\d[a-zA-Z]", bare) and not re.search(r"[A-Z]{2}", bare):
            return False
        if bare.islower() and len(w) == 1 and w[0] not in UNITS and len(w[0]) < 3:
            return False
        if re.fullmatch(r"[a-z]+", t):
            return t in KEEP
        if t in KEYS or t in PHONETIC or re.search(r"&\w+;", t) or (bare.islower() and re.search(r"[:%]", t)):
            return False
    if re.fullmatch(r"[a-z0-9_ ]*[a-z0-9]+_[a-z0-9_]+[a-z0-9_ ]*", bare) or "0x" in bare or "%p" in t or "%08X" in t:
        return False
    if t.startswith(";") or re.fullmatch(r"\*[a-z]+\*?", t):
        return False
    return True


def tidy(text):
    """One text as the screen has it: "< On >" is On, and "A|B" are two."""
    out = []
    for t in text.split("|"):
        t = t.strip()
        m = re.fullmatch(r"< (.+) >", t)
        out.append(m.group(1) if m else t)
    return out


def is_piece(text):
    if text[0] in "(,;.\xb7":
        return True
    if GAP.match(text) and text[0] == "%":
        return len(words_in(text)) < 2 and not re.search(r"[A-Z]", GAP.sub("", text))
    return text[0].islower()


def collect():
    names = sorted(n for n in os.listdir(SRC) if n.endswith((".cpp", ".h", ".inc")) and n not in SKIP_FILES)
    by_file = {}
    for n in names:
        with open(os.path.join(SRC, n), encoding="utf-8", errors="replace") as f:
            text = f.read()
        c = Collector()
        c.walk(tree(tokens(text)), "", False)
        by_file[n] = [s for t, callee in c.found if callee in ONLY.get(n, {callee})
                      for s in tidy(t) if shown(s, callee)]
    listed = {f for _, fs in SECTIONS if fs for f in fs}
    seen = set()
    out, pieces = [], []
    for title, files in SECTIONS:
        files = files if files is not None else [n for n in names if n not in listed]
        rows = []
        for f in files:
            for t in by_file.get(f, []):
                if t not in seen:
                    seen.add(t)
                    (pieces if is_piece(t) else rows).append(t)
        out.append((title, rows))
    out.append((PIECES, pieces))
    return out


def cpp(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t") + '"'


def tsv(text):
    t = text.replace("\\", "\\\\").replace("\n", "\\n").replace("\t", "\\t")
    if len(t) > 1 and t[0] == t[-1] == '"':  # as a spreadsheet writes it: langrules.h takes one pair off
        t = '"' + t.replace('"', '""') + '"'
    return t


def inc(sections):
    out = ["// Generated by tools/gen_lang.py from the source: every text LPDFR shows (don't edit by hand).",
           "// A translation file is written from these (lang.cpp).",
           "struct Section { const char* title; int count; bool counted; };",
           "const Section kSections[] = {"]
    for title, rows in sections:
        out.append("    {%s, %d, %s}," % (cpp(title), len(rows), "false" if title == PIECES else "true"))
    out += ["};", "const char* const kTexts[] = {"]
    for title, rows in sections:
        out.append("    // " + title)
        out += ["    " + cpp(t) + "," for t in rows]
    out += ["};", ""]
    return "\n".join(out)


HEADER = """# LPDFR's texts. Type your translation after the tab on each line; a line left empty stays English.
# How it works, and how to send yours in: docs/wiki/Translating.md
@language\t
@by\t
"""


def template(sections):
    out = [HEADER]
    for title, rows in sections:
        out.append("\n# ---- %s ----" % title)
        out += [tsv(t) + "\t" for t in rows]
    return "\n".join(out) + "\n"


def main():
    sections = collect()
    if "--list" in sys.argv:
        sys.stdout.reconfigure(encoding="utf-8")
        for title, rows in sections:
            print("####", title, len(rows))
            for r in rows:
                print(r.replace("\\", "\\\\").replace("\n", "\\n").replace("\t", "\\t"))
        return 0
    files = {os.path.join(SRC, "lang_texts.inc"): inc(sections), os.path.join(ROOT, "lang", "template.tsv"): template(sections)}
    stale = 0
    for path, text in files.items():
        old = open(path, encoding="utf-8", newline="").read() if os.path.exists(path) else None
        name = os.path.relpath(path, ROOT).replace(os.sep, "/")
        if old == text:
            print(name, "is up to date")
        elif "--check" in sys.argv:
            print(name, "is out of date: run python tools/gen_lang.py")
            stale = 1
        else:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8", newline="") as f:
                f.write(text)
            print("wrote", name)
    print(sum(len(r) for _, r in sections), "texts, of which", len(sections[-1][1]), "pieces")
    return stale


if __name__ == "__main__":
    sys.exit(main())
