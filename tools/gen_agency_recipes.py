#!/usr/bin/env python3
# Writes src/agency_recipes.inc: how the game itself dresses each police model for each department, read from the game's
# own vehicle data (packs.rpf/packs/base/data/vehicles/vehicle_metadata.rpf: each model's vehicleinfo and
# common_vehicle), converted to XML with vicerpf (github.com/0x000NULL/vicerpf, MIT) from the player's copy of the game.
#
#   python tools/gen_agency_recipes.py <xml dir> [--check] [--real <Save Garage's engine/garagepolice.py>]
#       (<xml dir>/<model>/.../vehicleinfo.zmt.xml and <xml dir>/common_vehicle/.../common_vehicle.zmt.xml)
#
# What the data says (struct names are hashes; Save Garage's notes, tools/gen_policekit.py, name the first ones):
#   * A police car on the street is not a preset: the game rolls it from variation records (fc1c7000) of the model's
#     police spec. The base police record (required tags 6e2b96df "patrol" and 79fbb0c5 "police") is the car: chassis,
#     interior, wheels, trim, its default paint. A department's record (required tags 6e2b96df and the department's tag,
#     one of the game's entity tags: "policeportgellhorn", "policevicecitypd", ...) is its look. Three cars the game
#     itself built (part lists read from game-written saves by Neon Tide and Save Garage: a Vice Beach Buffalo, a
#     Mariana Lowline, a Vice Beach Tempesta) are these records part for part: 156 of the Buffalo's 157 parts are an
#     option of its base or department record, or a child of one.
#   * A record includes other records (03ae1cb0: the department's plate) and fills slots in order (59a59c3e: a slot,
#     its options with a probability); an option may name more records to apply right after it (47b64a77). The police
#     livery chains feee5072 (the police kit: roof bar, searchlight, scanner, siren sound, the light set eceabcd5) and
#     the department's own records (its sign colour, its factory paint). A later slot replaces an earlier one: the
#     department's own light set comes after the kit's (the Buffalo above holds 5603ac09 and no eceabcd5, the Lowline
#     7e6c0562).
#   * Some parts only stand for others: a part's features (0caef606 -> f5e9d7df) list child parts, and the car holds the
#     children, not the part. A factory paint ("Phantom", slot 45080836) is three premixes, one a paint layer, and each
#     premix is that layer's two paint parts; a paint type ("Gloss") is three finish parts. A record that names a
#     premix slot itself (Vice Beach: the second premix, white) replaces that layer only: the black and white Buffalo
#     above has Phantom's first and third layer and that white second one.
#   * A preset (51019114) is a whole part list, one roll of those records kept by the game. The game has police presets
#     for a few departments only (Port Gellhorn has none on any model).
# Each department's car is written two ways. The slots of its look: every slot of its record and the records it
# includes and chains, the most likely option of each (none, where leaving the slot empty is the most likely), later
# ones replacing earlier ones, stand-in parts replaced by their children; and the paint the base record and the
# department's leave the car with. And a whole part list: the model's police preset (its own department's where the
# game has one) with those slots replaced, and without what other departments' records put on and neither this
# department's nor the base record does. LPDFR hands the whole list to the game as a preset of its own (the game's
# scripts do the same with stored cars), and falls back to fitting the slots one by one.
# --check compares the slots with every police preset the game has for a department; --real with the game-built cars.
import glob, os, sys
import xml.etree.ElementTree as ET

DEPTS = {  # department tag -> LPDFR's department key (tags: Save Garage's DEPARTMENTS, read off the livery stickers)
    0xE298A491: 'Vice_City_PD', 0xB9A589A2: 'Vice_Beach_PD', 0x83D1D892: 'Vice_Dale_PD', 0xB9159714: 'Belville_PD',
    0xB59FD30E: 'Capri_PD', 0xA87CA51F: 'Waning_Sands_PD', 0x390D1FC2: 'Ambrosia_PD', 0x48AA3D7A: 'Watson_Bay_PD',
    0x5D68B994: 'Key_Lento_PD', 0xF56A6022: 'Port_Gellhorn_PD', 0xF6DA2BF9: 'Hamlet_PD', 0x3ADC1C3A: 'Highway_Patrol',
    0x472BC42B: 'Leonard_Co__Sheriff', 0x515ABE0B: 'Lummox_Co__Sheriff', 0x9FD04582: 'Mariana_Co__Sheriff',
    0xFE7A0A50: 'Kelly_Co__Sheriff'}
PATROL, TACTICAL, POLICE = 0x6E2B96DF, 0x7D0E5BA6, 0x79FBB0C5
DEPT_BASES = (PATROL, TACTICAL)  # a patrol department; a tactical one (the Riot's records)
FACTORY_PAINT, PAINT_TYPE, LIVERY, LIGHTS = 0x45080836, 0x1B060A0C, 0x805D8F10, 0x2964C66A
PREMIX_SLOTS = (0x6111A819, 0x0EE0D415, 0xAF7C31EC)
PAINT_SLOTS = {0xFDB508CB, 0x96853611, 0x5A3D8325, 0xE2A9482F, 0xCA4430C4, 0xACE68306, 0x7F520968, 0x05271C29}
PAINT_ROOTS = (FACTORY_PAINT, PAINT_TYPE) + PREMIX_SLOTS
MODELS = ['stanierg2', 'buffalo6', 'lowline', 'bison1800', 'blast', 'gauntlet4', 'landstalker2', 'riot', 'granger',
          'montagne', 'bison900']
# Slots a record rolls between several options, or that a preset may hold another valid roll of: not what tells a
# department's own preset from a special car's (the kit's bull bar, interior set, plate reader and aerial, the number
# font, the plate, the light set: presets keep the kit's where a street car has its department's).
ROLLED = {0x635872AA, 0x08C08BC7, 0x3932473B, 0x3DAFD9EE, 0xEE6777A4, 0x0DE015EA, 0xA239AC32, LIGHTS}
MAX_PAIRS, MAX_WHOLE = 64, 256


def h(t):
    return int(t, 16) if t and t.startswith('0x') else 0


def read(path, with_presets):
    """A vehicle data file's variation records, part definitions, feature lists and (a model's) presets."""
    recs, presets, feats, parts = {}, [], {}, {}
    for _, e in ET.iterparse(path, events=('end',)):
        if e.tag != 'Item':
            continue
        t = e.get('type')
        if t == '_0xFC1C7000':
            slots = []
            for s in e.findall('_0x59A59C3E/Item'):
                opts = [(h(o.findtext('_0x8E6612BF')), float(o.findtext('probability') or 0)) for o in s.findall('_0xA12FF3A2/Item')]
                chains = [[h(i.text) for i in g.findall('Item')] for g in s.findall('_0x47B64A77/Item')]
                slots.append((h(s.findtext('slot')), opts, chains))
            recs.setdefault(h(e.findtext('name')), {
                'spec': h(e.findtext('_0x954DEE30')), 'slots': slots,
                'req': [h(i.text) for i in e.findall('_0xB6B97572/_0x3CB87F34/Item')],
                'inc': [h(i.text) for i in e.findall('_0x03AE1CB0/Item')],
                'tags': [h(i.text) for i in e.findall('_0x78BFFE24/Item')]})
            e.clear()
        elif t == '_0x51019114' and with_presets:
            presets.append((h(e.findtext('name')), h(e.findtext('_0x7204A391')),
                            [h(i.text) for i in e.findall('_0xE89B8540/Item') if i.text]))
        elif t == '_0xF5E9D7DF':
            feats[h(e.findtext('name'))] = [h(i.text) for i in e.findall('_0xBF340AAB/Item')]
            e.clear()
        elif t == '_0x0CAEF606':
            parts[h(e.findtext('name'))] = (h(e.findtext('slot')), [h(i.text) for i in e.findall('_0x61E1E572/Item')])
            e.clear()
    return recs, presets, feats, parts


class Car:
    """The slots of a car as records fill them: a stand-in part's children go on with it and come off with it."""

    def __init__(self, recs, feats, parts):
        self.recs, self.feats, self.parts = recs, feats, parts
        self.slot = {}  # slot -> part (0: left empty on purpose)
        self.root = {}  # slot -> the slot of the stand-in part that put its part there

    def children(self, part):
        return [c for f in self.parts.get(part, (0, []))[1] for c in self.feats.get(f, []) if c in self.parts]

    def take_off(self, slot):
        old = self.slot.pop(slot, 0)
        self.root.pop(slot, None)
        for c in self.children(old) if old else []:
            if self.slot.get(self.parts[c][0]) == c:
                self.take_off(self.parts[c][0])

    def put(self, slot, part, root=None):
        self.take_off(slot)
        self.slot[slot] = part
        if root is not None:
            self.root[slot] = root
        for c in self.children(part) if part else []:
            if self.parts[c][0]:
                self.put(self.parts[c][0], c, slot if root is None else root)

    def apply(self, name, seen):
        """A record: the records it includes, then each slot's most likely option and the records that chains."""
        if name in seen or name not in self.recs:
            return
        seen.add(name)
        r = self.recs[name]
        for inc in r['inc']:
            self.apply(inc, seen)
        for slot, opts, chains in r['slots']:
            if not opts:
                continue
            best = max(range(len(opts)), key=lambda i: (opts[i][1], -i))
            # (Slots named in text, CHASSIS, CARGO...: the preset's own internals. A slot rolled between many
            # options with no likely one, the number font, 50 at 2%: whatever the preset has.)
            if slot and opts[best][1] >= 10:
                self.put(slot, opts[best][0])
            for group in chains:
                if best < len(group) and group[best]:
                    self.apply(group[best], seen)

    def reach(self, name, seen, out):
        """Every slot a record could fill, whatever its options roll."""
        if name in seen or name not in self.recs:
            return
        seen.add(name)
        r = self.recs[name]
        for inc in r['inc']:
            self.reach(inc, seen, out)
        for slot, opts, chains in r['slots']:
            out.add(slot)
            todo = [o for o, _ in opts if o]
            while todo:
                for c in self.children(todo.pop()):
                    out.add(self.parts[c][0])
                    todo.append(c)
            for group in chains:
                for c in group:
                    if c:
                        self.reach(c, seen, out)

    def stand_in(self, part):
        return bool(self.children(part))

    def is_paint(self, slot):
        return slot in PAINT_SLOTS or slot in PAINT_ROOTS or self.root.get(slot) in PAINT_ROOTS


def main():
    root, check = sys.argv[1], '--check' in sys.argv
    real = {}
    if '--real' in sys.argv:  # the cars the game built: model -> part list (Save Garage's engine/garagepolice.py)
        ns = {}
        exec(open(sys.argv[sys.argv.index('--real') + 1], encoding='utf-8').read(), ns)
        lists = ns['_POLICE_PARTS']
        real = {'buffalo6': ('Vice_Beach_PD', lists[0x36F2D2CF]), 'lowline': ('Mariana_Co__Sheriff', lists[0x57A536C6])}
    cpath = glob.glob(os.path.join(root, 'common_vehicle', '**', 'common_vehicle.zmt.xml'), recursive=True)[0]
    crecs, _, cfeats, cparts = read(cpath, False)
    result = []  # (dept key, model name, spec, base preset, [(slot, part)], [whole part list])
    problems = 0
    for model in MODELS:
        paths = glob.glob(os.path.join(root, model, '**', 'vehicleinfo.zmt.xml'), recursive=True)
        if not paths:
            print(f"// {model}: no vehicleinfo", file=sys.stderr)
            continue
        recs, presets, mfeats, mparts = read(paths[0], True)
        allrecs, feats, parts = dict(crecs), dict(cfeats), dict(cparts)
        allrecs.update(recs)
        feats.update(mfeats)
        parts.update(mparts)
        depts = {}  # department -> its record (the patrol one first, a model with both)
        for name, r in recs.items():
            tags = [t for t in r['req'] if t in DEPTS]
            if any(b in r['req'] for b in DEPT_BASES) and len(tags) == 1:
                depts.setdefault(DEPTS[tags[0]], name)
        for dept, name in depts.items():
            r = recs[name]
            # The base police record of this spec: the same kind (patrol or tactical), "police" among its required
            # tags and among the tags it gives the car (the unmarked car's record asks for the same tags and gives
            # the car no "police" tag: it is another look, not the base).
            kind = PATROL if PATROL in r['req'] else TACTICAL
            bases = [n for n, b in recs.items() if b['spec'] == r['spec'] and kind in b['req'] and POLICE in b['req']
                     and POLICE in b['tags'] and not any(t in DEPTS for t in b['req'])]
            look = Car(allrecs, feats, parts)
            look.apply(name, set())
            both = Car(allrecs, feats, parts)
            for b in bases:
                both.apply(b, set())
            both.apply(name, set())
            got = dict(look.slot)
            own_paint = any(look.is_paint(s) for s in got)
            # The preset to build it on: the department's own where the game has one (its livery, and the same
            # parts as the look outside the rolled slots and the paint: a special car with the department's livery,
            # the Alpha Bison with its tinted roof bar, is not its patrol car), else of the model's police presets
            # the one with the fewest parts in slots the look leaves alone that a department's look shows (Livery
            # Control, the fourth and fifth premix).
            LOOK = (0x673756C7, 0x6B7CD98D, 0xFCC27E2B)
            liv = got.get(LIVERY)

            def agrees(pl):
                have = {parts[q][0]: q for q in pl if q in parts}
                return liv in pl and all(have.get(s) == p for s, p in got.items()
                                         if p and s in have and s not in ROLLED and not look.is_paint(s) and not look.stand_in(p))
            cands = [(0 if agrees(pl) else 1, sum(1 for q in pl if parts.get(q, (0,))[0] in LOOK and parts[q][0] not in got), pn)
                     for pn, ps, pl in presets if ps == r['spec']]
            base = min(cands)[2] if cands else 0
            own_preset = bool(cands) and min(cands)[0] == 0
            # The paint: a department's own (its record's factory paint and premixes, on the base record's layers:
            # Vice Beach's white second layer on black). One with no paint in its record keeps its own preset's, or,
            # with no preset of its own, what the base record leaves the car with (the Mariana Lowline the game
            # built is Powder white), not the paint of another department's preset.
            for s in [s for s in got if look.is_paint(s)]:
                del got[s]
            if own_paint or not own_preset:
                for s, p in both.slot.items():
                    if both.is_paint(s):
                        got[s] = p
            fp = got.get(FACTORY_PAINT, 0)
            leaf = {s: p for s, p in got.items() if not (p and look.stand_in(p))}  # (0: the slot left empty)
            # The whole car: that preset, its parts in the look's slots replaced, and without what only other
            # departments' records put on a car (a slot the base record can fill too stays: it is the car's own).
            others, own = set(), set()
            for d2, n2 in depts.items():
                look.reach(n2, set(), others)
            for b in bases:
                look.reach(b, set(), own)
            whole = []
            for pn, ps, pl in presets:
                if pn != base:
                    continue
                for q in pl:
                    s = parts.get(q, (0,))[0]
                    if s and (s in leaf or s in got or (s in others and s not in own)):
                        continue
                    whole.append(q)
            whole += [p for s, p in sorted(leaf.items()) if p and p not in whole]
            pairs = sorted((s, p) for s, p in leaf.items() if p)
            if fp:  # (the slot fitting keeps the factory paint part too: what the department record puts on)
                pairs = sorted(pairs + [(FACTORY_PAINT, fp)])
            assert len(pairs) <= MAX_PAIRS and len(whole) <= MAX_WHOLE, (dept, model, len(pairs), len(whole))
            result.append((dept, model, r['spec'], base, pairs, whole if base else []))
            if check:
                for pname, pspec, plist in presets:
                    if pspec != r['spec'] or liv not in plist:
                        continue
                    have = {parts[p][0]: p for p in plist if p in parts}
                    diff = [(s, p, have.get(s)) for s, p in leaf.items()
                            if p and have.get(s) != p and s in have and s not in ROLLED and not look.is_paint(s)]
                    print(f"{model} {dept}: preset {pname:08X} " + ("matches" if not diff else "differs: " + ', '.join(
                        f"slot {s:08X} recipe {p:08X} preset {q or 0:08X}" for s, p, q in diff)), file=sys.stderr)
                    problems += bool(diff)
            if model in real and real[model][0] == dept:
                have = {parts[p][0]: p for p in real[model][1] if p in parts}
                diff = [(s, p, have.get(s, 0)) for s, p in sorted(leaf.items()) if have.get(s, 0) != p]
                same = sum(1 for s, p in leaf.items() if p and have.get(s) == p)
                print(f"{model} {dept}: the car the game built has {same} of the look's {sum(1 for p in leaf.values() if p)} parts; "
                      + ("no other" if not diff else "others: " + ', '.join(
                          f"slot {s:08X} look {p:08X} car {q:08X}" for s, p, q in diff)), file=sys.stderr)
                standins = [p for p in real[model][1] if look.stand_in(p)]
                print(f"{model} {dept}: stand-in parts on that car: {len(standins)}; parts of the whole list on it: "
                      f"{sum(1 for p in whole if p in real[model][1])} of {len(whole)} (it has {len(real[model][1])})", file=sys.stderr)
    print('// Generated by tools/gen_agency_recipes.py from the game\'s own vehicle data (vehicle_metadata.rpf, build')
    print('// 1.0.2.1, read with vicerpf); do not edit by hand. {department key, model name, police spec, base preset,')
    print('// {slot, part}..., the whole part list}')
    print(f'struct AgencyRecipe {{ const char* dept; const char* model; uint32_t spec; uint32_t preset; int count; uint32_t pairs[{2 * MAX_PAIRS}]; int whole; uint32_t parts[{MAX_WHOLE}]; }};')
    print('const AgencyRecipe kAgencyRecipes[] = {')
    for dept, model, spec, base, pairs, whole in sorted(result):
        flat = ', '.join(f"0x{s:08X}u, 0x{p:08X}u" for s, p in pairs)
        wl = ', '.join(f"0x{p:08X}u" for p in whole)
        print(f'    {{"{dept}", "{model}", 0x{spec:08X}u, 0x{base:08X}u, {len(pairs)}, {{{flat}}}, {len(whole)}, {{{wl}}}}},')
    print('};')
    print(f"{len(result)} recipes, {problems} preset mismatches", file=sys.stderr)


main()
