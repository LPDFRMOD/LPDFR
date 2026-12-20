#!/usr/bin/env python3
# Writes src/agency_recipes.inc: how the game itself dresses each police model for each department, read from the game's
# own vehicle data (packs.rpf/packs/base/data/vehicles/vehicle_metadata.rpf: each model's vehicleinfo and
# common_vehicle), converted to XML with vicerpf (github.com/0x000NULL/vicerpf, MIT) from the player's copy of the game.
#
#   python tools/gen_agency_recipes.py <xml dir> [--check]      (<xml dir>/<model>/.../vehicleinfo.zmt.xml and
#                                                                <xml dir>/common_vehicle/.../common_vehicle.zmt.xml)
#
# What the data says (struct names are hashes; Save Garage's notes, tools/gen_policekit.py, name the first ones):
#   * A department is a variation record (fc1c7000) of the model's police spec whose required tags are 6e2b96df and
#     the department's tag. It fills slots (59a59c3e: slot, options with a probability); each option may list the names
#     of more variation records to apply after it (47b64a77). The police livery chains feee5072 (the police kit: roof bar,
#     searchlight, scanner, siren sound, ...) and the department's own records (its sign colour, its factory paint).
#   * A factory paint part (slot 45080836, "Powder", "Oil") has a feature (0caef606 -> f5e9d7df) that lists a premix per
#     layer, and each premix's feature lists the layer's paint part and its finish part: the paint parts a preset holds.
#   * A preset (51019114) is a whole part list. The game has police presets for a few departments only (Port Gellhorn has
#     none on any model); for the others the department record is the car. With no factory paint in its records a
#     police car keeps the paint its preset has (the Vice City and Hamlet Stanier presets: Powder's paint parts).
# Each department's car is: the model's police preset (chassis, interior, trim), then every slot of its record and the
# records it chains, the most likely option of each (later ones replace earlier ones, as the record's own light set
# replaces the police kit's), then its factory paint's paint parts. --check compares that with every police preset the
# game has for a department and prints where they differ.
import glob, os, sys
import xml.etree.ElementTree as ET

DEPTS = {  # department tag -> LPDFR's department key (tags: Save Garage's DEPARTMENTS, read off the livery stickers)
    0xE298A491: 'Vice_City_PD', 0xB9A589A2: 'Vice_Beach_PD', 0x83D1D892: 'Vice_Dale_PD', 0xB9159714: 'Belville_PD',
    0xB59FD30E: 'Capri_PD', 0xA87CA51F: 'Waning_Sands_PD', 0x390D1FC2: 'Ambrosia_PD', 0x48AA3D7A: 'Watson_Bay_PD',
    0x5D68B994: 'Key_Lento_PD', 0xF56A6022: 'Port_Gellhorn_PD', 0xF6DA2BF9: 'Hamlet_PD', 0x3ADC1C3A: 'Highway_Patrol',
    0x472BC42B: 'Leonard_Co__Sheriff', 0x515ABE0B: 'Lummox_Co__Sheriff', 0x9FD04582: 'Mariana_Co__Sheriff',
    0xFE7A0A50: 'Kelly_Co__Sheriff'}
DEPT_BASES = (0x6E2B96DF, 0x7D0E5BA6)  # a patrol department; a tactical one (the Riot's records)
FACTORY_PAINT, LIVERY, LIGHTS = 0x45080836, 0x805D8F10, 0x2964C66A
POWDER = 0x72650815
PAINT_SLOTS = {0xFDB508CB, 0x96853611, 0x5A3D8325, 0xE2A9482F, 0xCA4430C4, 0xACE68306, 0x7F520968, 0x05271C29}
MODELS = ['stanierg2', 'buffalo6', 'lowline', 'bison1800', 'blast', 'gauntlet4', 'landstalker2', 'riot', 'granger',
          'montagne', 'bison900']


def h(t):
    return int(t, 16) if t and t.startswith('0x') else 0


def records(path):
    recs, presets = {}, []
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
                'spec': h(e.findtext('_0x954DEE30')), 'model': h(e.findtext('_0xFB1F80FF')),
                'req': [h(i.text) for i in e.findall('_0xB6B97572/_0x3CB87F34/Item')], 'slots': slots})
        elif t == '_0x51019114':
            presets.append((h(e.findtext('name')), h(e.findtext('_0x7204A391')),
                            [h(i.text) for i in e.findall('_0xE89B8540/Item') if i.text]))
    return recs, presets


def common(path):
    recs, feats, parts = {}, {}, {}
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
            recs.setdefault(h(e.findtext('name')), {'req': [], 'slots': slots, 'spec': 0, 'model': 0})
            e.clear()
        elif t == '_0xF5E9D7DF':
            feats[h(e.findtext('name'))] = [h(i.text) for i in e.findall('_0xBF340AAB/Item')]
            e.clear()
        elif t == '_0x0CAEF606':
            parts[h(e.findtext('name'))] = (h(e.findtext('slot')), [h(i.text) for i in e.findall('_0x61E1E572/Item')])
            e.clear()
    return recs, feats, parts


def resolve(start, recs, out, seen):
    """Applies a record: each slot's most likely option (NULL: the slot left as it is), then the records it chains."""
    if start in seen or start not in recs:
        return
    seen.add(start)
    for slot, opts, chains in recs[start]['slots']:
        if not opts:
            continue
        best = max(range(len(opts)), key=lambda i: (opts[i][1], -i))
        part = opts[best][0]
        if part:
            out[slot] = part
        for group in chains:
            if best < len(group) and group[best]:
                resolve(group[best], recs, out, seen)


def paint_parts(fp, feats, parts):
    """A factory paint's paint parts: its premixes' features' parts, by slot."""
    out = {}
    for f in parts.get(fp, (0, []))[1]:
        for premix in feats.get(f, []):
            for g in parts.get(premix, (0, []))[1]:
                for p in feats.get(g, []):
                    if p in parts:
                        out[parts[p][0]] = p
    return out


def main():
    root, check = sys.argv[1], '--check' in sys.argv
    cpath = glob.glob(os.path.join(root, 'common_vehicle', '**', 'common_vehicle.zmt.xml'), recursive=True)[0]
    crecs, feats, parts = common(cpath)
    result = []  # (dept key, model name, [(slot, part)])
    problems = 0
    for model in MODELS:
        paths = glob.glob(os.path.join(root, model, '**', 'vehicleinfo.zmt.xml'), recursive=True)
        if not paths:
            print(f"// {model}: no vehicleinfo", file=sys.stderr)
            continue
        recs, presets = records(paths[0])
        allrecs = dict(crecs)
        allrecs.update(recs)
        for name, r in recs.items():
            tags = [t for t in r['req'] if t in DEPTS]
            if not any(b in r['req'] for b in DEPT_BASES) or len(tags) != 1:
                continue
            dept = DEPTS[tags[0]]
            if any(d == dept and m == model for d, m, _, _, _ in result):
                continue  # the patrol record first (a model with both)
            got = {}
            resolve(name, allrecs, got, set())
            # Its factory paint's paint parts; with none in its records, the base preset's own paint stays (the model's
            # standard police paint: Powder on the Stanier, as the Vice City and Hamlet presets have; the Riot's own).
            fp = got.get(FACTORY_PAINT)
            if fp:
                got.update(paint_parts(fp, feats, parts))
            # The factory paint part stays too: it's what the department record puts on, and what colours a model
            # whose own kit has none of the paint parts (the Bison 1800 refuses Powder's: it came out black).
            got.pop(0, None)  # slots named in text (CHASSIS, CARGO...): the preset's own internals
            # The preset to build it on: of the model's police presets (this spec), the one with the fewest parts in
            # slots the recipe leaves alone that a department's look shows (Livery Control, the fourth and fifth
            # premix): the Stanier's Leonard preset keeps a livery control and a premix of its own.
            LOOK = (0x673756C7, 0x6B7CD98D, 0xFCC27E2B)
            cands = [(sum(1 for q in pl if parts.get(q, (0,))[0] in LOOK and parts[q][0] not in got), pn)
                     for pn, ps, pl in presets if ps == r['spec']]
            base = min(cands)[1] if cands else 0
            result.append((dept, model, r['spec'], base, sorted(got.items())))
            if check:
                liv = got.get(LIVERY)  # (the base preset is chosen above)
                for pname, pspec, plist in presets:
                    if pspec != r['spec'] or liv not in plist:
                        continue
                    have = {parts[p][0]: p for p in plist if p in parts}
                    diff = [(s, p, have.get(s)) for s, p in got.items() if have.get(s) != p and s in have]
                    print(f"{model} {dept}: preset {pname:08X} " + ("matches" if not diff else "differs: " + ', '.join(
                        f"slot {s:08X} recipe {p:08X} preset {q or 0:08X}" for s, p, q in diff)), file=sys.stderr)
                    problems += bool(diff)
    print('// Generated by tools/gen_agency_recipes.py from the game\'s own vehicle data (vehicle_metadata.rpf, build')
    print('// 1.0.2.1, read with vicerpf); do not edit by hand. {department key, model name, police spec, {slot, part}...}')
    print('struct AgencyRecipe { const char* dept; const char* model; uint32_t spec; uint32_t preset; int count; uint32_t pairs[96]; };')
    print('const AgencyRecipe kAgencyRecipes[] = {')
    for dept, model, spec, base, pairs in sorted(result):
        flat = ', '.join(f"0x{s:08X}u, 0x{p:08X}u" for s, p in pairs)
        print(f'    {{"{dept}", "{model}", 0x{spec:08X}u, 0x{base:08X}u, {len(pairs)}, {{{flat}}}}},')
    print('};')
    print(f"{len(result)} recipes, {problems} preset mismatches", file=sys.stderr)


main()
