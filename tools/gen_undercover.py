#!/usr/bin/env python3
# Writes src/undercover_cars.inc: the game's own unmarked police cars, as whole part lists LPDFR hands to the game, and
# the paints the game rolls for them. Read from the same XML as tools/gen_agency_recipes.py (see there for how).
#
#   python tools/gen_undercover.py <xml dir> > src/undercover_cars.inc
#
# What the data says:
#   * Every patrol model has an unmarked police record beside its marked one: it asks for the same tags (6e2b96df
#     "patrol", 79fbb0c5 "police") and gives the car no "police" tag. It includes the shared record cb8a390b, which rolls
#     the paint: 11 factory paints alike, in one of two finishes, and in the second one 13 more now and then.
#   * It puts on the light set eceabcd5: flash patterns for every light a police car can carry but the roof bar's (the
#     departments' sets have 24 lights more, on two channels of their own). On a car with a roof bar it lights nothing
#     you'd see; on one without it is the right one.
#   * The lights themselves come with other parts: a police interior brings the bars behind the windscreen and the rear
#     window (rule type 0: a part that brings another; both patrol cars the game built that are on file have them, no
#     record or preset names them), and a part in the grille, rear bumper or skirt slot brings the bars there and opens
#     their slot. The list names them too, so a car that misses one is seen to.
#   * What marks a car sits outside: livery, unit number and its font, roof bar and its mount's lights, searchlight, push
#     bar, police aerials, plate readers on the boot. All of it comes off.
import glob, os, sys
import gen_agency_recipes as g

# model -> (name in the menu, police preset to start from: one LPDFR already builds that model's marked cars on, its
# police interior: with the laptop, and without the cage where the game has one, a part for the grille and one for the
# rear bumper where the preset has none: neither has a shape of its own, they only bring the lights)
CARS = [
    ('stanierg2', 'Stanier', 0x2CA274DE, 0x6714C937, []),
    ('lowline', 'Lowline', 0x25A217E7, 0xFD9BDB81, []),
    ('montagne', 'Montagne', 0xB6213FB3, 0x7D00ED42, [0x16C01131]),
    ('buffalo6', 'Buffalo', 0x6FCFC207, 0xBF5402F8, [0x052B8193, 0xDE0BB16D]),
    ('landstalker2', 'Landstalker', 0x82D4A58C, 0x57B089AF, [0x77604731]),
    ('granger', 'Granger', 0xF6263CCA, 0xAD3EAEB5, []),
    ('bison1800', 'Bison 1800', 0x272B583F, 0xDE380193, []),
    ('gauntlet4', 'Gauntlet', 0x087D0BC4, 0x7F85275C, []),
]
# The slots of everything outside that marks a police car.
OUTSIDE = {0x805D8F10, 0x31168094, 0x3B15E7E2, 0x3DAFD9EE, 0xA3F3538A, 0x7057084C, 0xEE6777A4, 0x3932473B, 0x578DE5E6,
           0x635872AA, 0x673756C7, 0x6B7CD98D, 0xFCC27E2B, 0xF1EA1F74}
LIGHT_SET = 0xECEABCD5
# What the marked cars get from the base and department records, and a preset may lack: the radio and the siren's sound.
RADIO, SIREN = 0x4FD248B1, 0xE98F6CA0
# The plate the unmarked records put on (the departments' own is another).
PLATE_SLOT, PLATE = 0xA239AC32, 0x8B99F1D5
# The parts that hold the hidden lights, by what brings them (rule type 0).
HIDDEN = {0x5497BF7D: 'windows', 0xA8B17BE4: 'grille', 0xF9678BE7: 'front bumper', 0x17B64888: 'rear bumper',
          0xD114C808: 'skirts', 0xC3700961: 'body'}
LAPTOP = 0x9CCD770E
FINISH_SLOTS = {0x1FD596CB, 0xC22B0BD3, 0xDD9E4400}
# The paints offered, from the shared record's own two lists: factory paint, name, and the game's colour of it.
PLAIN, SECOND = 0x7B31961F, 0xB4E88FD5  # the finish of the first list and of the second
PAINTS = [(0x4002B3C3, 'Black', PLAIN), (0x44B6C2AF, 'Graphite', PLAIN), (0xA9256C46, 'Gray', PLAIN),
          (0xBD1097EF, 'Silver', PLAIN), (0x72650815, 'White', PLAIN), (0xE521267A, 'Slate blue', PLAIN),
          (0x997369CD, 'Navy', SECOND), (0x629D3612, 'Dark red', SECOND)]
SHARED = 0xCB8A390B
MAX_PARTS = 192


def rules(path):
    """A part's rule: feature name -> [(type, part or slot)] (51aab7c1)."""
    out, cur = {}, None
    for line in open(path, encoding='utf-8'):
        if line.startswith('    <Item type="'):
            cur = {} if '_0x51AAB7C1' in line else None
        elif cur is not None:
            t = line.strip()
            if t.startswith('<name>'):
                cur['n'] = g.h(t[6:-7])
            elif t.startswith('<type>'):
                cur['t'] = int(t[6:-7])
            elif t.startswith('<_0x5EB5E655>'):
                out.setdefault(cur.get('n', 0), []).append((cur.get('t', -1), g.h(t[13:-14])))
    return out


def main():
    root = sys.argv[1]
    cpath = glob.glob(os.path.join(root, 'common_vehicle', '**', 'common_vehicle.zmt.xml'), recursive=True)[0]
    crecs, _, cfeats, cparts = g.read(cpath, False)
    crules = rules(cpath)
    rows = []
    for model, name, preset, cabin, extra in CARS:
        path = glob.glob(os.path.join(root, model, '**', 'vehicleinfo.zmt.xml'), recursive=True)[0]
        recs, presets, mfeats, mparts = g.read(path, True)
        parts, rule = {**cparts, **mparts}, {**crules, **rules(path)}
        spec, base = next((ps, pl) for pn, ps, pl in presets if pn == preset)
        unmarked = [n for n, r in recs.items() if SHARED in r['inc'] and r['spec'] == spec and g.PATROL in r['req']]
        assert len(unmarked) == 1, (model, unmarked)
        slot = lambda q: parts.get(q, (0,))[0]
        # (Slots named in text read as 0: the interior is told by the parts the model has for it.)
        cabins = {q for q in g.LAPTOP_CABINS | {0x53AAEC77, 0xDA065C5D, 0x9B000A38, 0x8DD2C3F7, 0x6B2D499F} if q in mparts}
        assert cabin in mparts and cabin in g.LAPTOP_CABINS, model
        paint = g.PAINT_SLOTS - {0xE2A9482F, 0xCA4430C4}  # (the fourth and fifth layer are trim: the car's own stay)
        gone = OUTSIDE | paint | FINISH_SLOTS | set(g.PAINT_ROOTS) | {g.LIGHTS, PLATE_SLOT}
        whole = [cabin if q in cabins else q for q in base if slot(q) not in gone]
        if cabin not in whole:
            whole.append(cabin)
        for q in extra:
            if not any(slot(w) == slot(q) for w in whole):
                whole.append(q)
        brought = sorted({q for w in whole for f in parts.get(w, (0, []))[1] for t, q in rule.get(f, [])
                          if t == 0 and (q in HIDDEN or q == LAPTOP)})
        for q in [RADIO, SIREN, LIGHT_SET, PLATE, LAPTOP] + brought:
            if q not in whole:
                whole.append(q)
        # No two parts in one slot, nothing put on that the model or the shared data doesn't know (a preset has the odd
        # part of its own that isn't in either: it stays, as on the marked cars), nothing that marks it.
        seen = {}
        for q in whole:
            assert q in parts or q in base, (model, hex(q))
            assert slot(q) == 0 or slot(q) not in seen, (model, hex(q), hex(slot(q)))
            assert slot(q) not in OUTSIDE, (model, hex(q))
            seen[slot(q)] = q
        assert 0x5497BF7D in whole, model  # the window lights
        assert len(whole) <= MAX_PARTS, model
        print(f"{model}: {len(whole)} parts, lights: {', '.join(HIDDEN[q] for q in whole if q in HIDDEN)}", file=sys.stderr)
        rows.append((model, name, spec, whole))
    rolled = {o for inc in [SHARED] for s, _, chains in crecs[inc]['slots'] for c in chains for r in c if r
              for s2, opts, _ in crecs[r]['slots'] for o, _ in opts}
    colours = []
    for factory, name, finish in PAINTS:
        assert factory in rolled, name
        car = g.Car(crecs, cfeats, cparts)
        car.put(g.PAINT_TYPE, finish)
        car.put(g.FACTORY_PAINT, factory)
        leaf = [p for s, p in sorted(car.slot.items()) if p and not car.stand_in(p)]
        assert len(leaf) == 9, (name, len(leaf))
        colours.append((name, leaf))
    print("// Generated by tools/gen_undercover.py from the game's own vehicle data (vehicle_metadata.rpf, build 1.0.2.1, read")
    print("// with vicerpf); do not edit by hand. The game's unmarked police cars: {model, name, police spec, parts}, without")
    print("// their paint; and the paints it gives them: {name, the parts of its three layers and its finish}.")
    print(f'struct UndercoverCar {{ const char* model; const char* name; uint32_t spec; int count; uint32_t parts[{MAX_PARTS}]; }};')
    print('const UndercoverCar kUndercoverCars[] = {')
    for model, name, spec, whole in rows:
        print(f'    {{"{model}", "{name}", 0x{spec:08X}u, {len(whole)}, {{' + ', '.join(f'0x{q:08X}u' for q in whole) + '}},')
    print('};')
    print('struct UndercoverPaint { const char* name; uint32_t parts[9]; };')
    print('const UndercoverPaint kUndercoverPaints[] = {')
    for name, leaf in colours:
        print(f'    {{"{name}", {{' + ', '.join(f'0x{q:08X}u' for q in leaf) + '}},')
    print('};')


if __name__ == '__main__':
    main()
