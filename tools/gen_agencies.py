"""Builds src/agencies.inc: every police agency's patrol cars as the game builds them.

    python -I tools/gen_agencies.py <garagepolicekit.py> <garagepolicevariants.py> > src/agencies.inc

Inputs: two data tables of Save Garage by NotHGM (https://github.com/NotHGM/save-garage, GPL-3.0), engine/garagepolicekit.py
and engine/garagepolicevariants.py, which it reads from the game's own vehicle data (Xbox build 1.0.2.1):
  * garagepolicekit MODELS: per police model, each department's livery part (slot 805D8F10, named from the text on its
    stickers: "VICE CITY POLICE", "SHERIFF LUMMOX COUNTY"...) and light set part (slot 2964C66A);
  * garagepolicevariants VARIANTS: the game's police configurations, each a full part list (paint, rims, light bar,
    sirens, livery...).
Per agency and model one car: the agency's own configuration when the game has one (its livery is in it), else a
configuration of the same model with its livery and light set swapped for the agency's. Slicktop templates get the
roof light bar (slot 3B15E7E2, part B7EC0DD7, the bar the police Stanier and Buffalo carry).
"""
import ast
import sys

LIVERY_SLOT, LIGHTS_SLOT, ROOF_SLOT, ROOF_BAR = 0x805D8F10, 0x2964C66A, 0x3B15E7E2, 0xB7EC0DD7

# Save Garage's department keys -> LPDFR's department keys (duty.cpp keyOf(shortName)).
DEPTS = {
    'vcpd': 'Vice_City_PD', 'vbpd': 'Vice_Beach_PD', 'vdpd': 'Vice_Dale_PD', 'belville': 'Belville_PD',
    'capri': 'Capri_PD', 'waning': 'Waning_Sands_PD', 'ambrosia': 'Ambrosia_PD', 'watson': 'Watson_Bay_PD',
    'keylento': 'Key_Lento_PD', 'gellhorn': 'Port_Gellhorn_PD', 'hamlet': 'Hamlet_PD', 'lhp': 'Highway_Patrol',
    'leonard': 'Leonard_Co__Sheriff', 'lummox': 'Lummox_Co__Sheriff', 'mariana': 'Mariana_Co__Sheriff',
    'kelly': 'Kelly_Co__Sheriff',
}
# Models LPDFR spawns (64-bit keys and names as in Kerosene's vehicles.txt). The Police Stockade is left out: its
# police look has no body in this build (Kerosene's notes).
MODELS = {
    'buffalo6': (0x006FB8715D528CAE, 'Police Buffalo'),
    'stanierg2': (0xBF0A70C52349C98F, 'Police Stanier'),
    'lowline': (0xE72C86983FEF4C16, 'Police Lowline'),
    'bison1800': (0x090032E09079F6FE, 'Police Bison 1800'),
    'montagne': (0xAB8A9425D879B1C4, 'Police Montagne'),
    'granger': (0x1226EFAFEE3CCE80, 'Police Granger'),
    'landstalker2': (0x0969E976D376E60B, 'Police Landstalker'),
    'gauntlet4': (0x1E4C5B339626C217, 'Police Gauntlet'),
    'blast': (0xFDA9BEA1D416F987, 'Police Blast'),
    'riot': (0x0BB9FDEFC4BDE3DB, 'Police Riot'),
}
NAME_BY_JOAAT = {0x36f2d2cf: 'buffalo6', 0x57a536c6: 'lowline', 0x17b17bf8: 'bison1800', 0x33f2dea5: 'stanierg2',
                 0x194c4397: 'blast', 0x734c5e50: 'gauntlet4', 0x9628879c: 'granger', 0xe1b7c320: 'montagne',
                 0xb822a1aa: 'riot', 0xce0b9f22: 'landstalker2'}


# The police modules every patrol car carries (siren speaker, scanner, radio, light set...), as Leonida Patrol by
# Zockernext (https://github.com/Zockernext/leonida-patrol, GPL-3.0) found them in game and fits them, with the roof
# light bar, to make a working police car of a model the game has no police build for.
SERVICE = (
    0x5497BF7D, 0xFA62E35F, 0x3BB5C845, 0x4FD248B1, 0xC59A03AB, 0xC90F0651, 0x18B078D1, 0x8C8BC67F,
    0xA47C7007, 0x86DC1A2A, 0x0D4B6F95, 0x547568B0, 0x8F6C99F0, 0xA86B1720, 0xB0CE883C, 0x3A5E7F0C,
    0xF1CF0D89, 0x42F9FBFD, 0xF3DD47EF, 0xB652A0BB, 0x81C0C69B, 0x7062DED2, 0xD8F61C7F, 0x683F9392,
    0xFDC9D78A, 0x1C06D296, 0xD2A86560, 0xCBA0E700, 0x39C92275, 0xFDDE2F44, 0x670F8D4C, 0x4B253772,
    0x5DBE22D4, 0x6E48E7FB, 0x99F16C5D, 0x0EAC3BE5, 0x0180C1FB, 0x9F2C2BE3, 0x2E64F7B5, 0x2C6F452A,
    0x172CC303, 0x1179BC01, 0xC387ADFC, 0x4F1B49CC, 0xEBF8B742, 0xC5AC62AA, 0xBC61F4C6, 0xE3CE7611,
    0x119237E7, 0x708876EB, 0xEBCA8308, 0x67D53B08, 0x6EA87D37, 0x9DBF0777, 0x80A306CF, 0x785D7AF9,
    0x78A686BB, 0xB5B05FD4, 0x19E54102, 0x2A99048E, 0xBCF151CD, 0x674D1AA8, 0x89F88AB3, 0x5ECF4C3F,
    0x1771567A, 0x13DFA405, 0x4B52FC69, 0x09AD1256, 0x2798DA69, 0x05F50F71, 0x5AA7D621, 0x74151025,
    0x5131CA5F, 0x866734BD, 0x46564C08, 0x951D9C0C, 0x3D6B5B2B, 0xDE6C6DB6, 0x83F17461, 0x19F49B7B,
    0x876F6D18, 0xC7962957, 0x3A402C7E, 0x1A0723F2, 0xB2BFA7A8, 0x232BE68A, 0xE98F6CA0, 0xFB968D63,
    0x7E6C0562, 0xBBDE1E93, 0x9AEAD1E9,
)
# Agencies' cars the game data has a livery for but no police build: the model, its livery and the agency's light
# set, then the roof light bar and the service modules. Watson Bay's livery is on the Bison 900 pickup (Save Garage's
# sticker evidence: bison900 AB2794B9 "WATSON BAY POLICE"); its only other car is the Blast, a small off-roader.
BUILT = (
    ('Watson_Bay_PD', 0x9F29DF31FB88898F, 'Police Bison 900', 0xAB2794B9, 0x7E6C0562),
)


def load(path, name):
    tree = ast.parse(open(path, encoding='utf-8').read())
    for n in tree.body:
        if isinstance(n, ast.Assign) and getattr(n.targets[0], 'id', '') == name:
            return ast.literal_eval(n.value)
    raise SystemExit(f'{name} not found in {path}')


NOOSE_LIGHTS = 0xECEABCD5  # the NOOSE light set: some of the game's own agency configurations carry it


def main(kit_path, var_path):
    kit = load(kit_path, 'MODELS')
    variants = load(var_path, 'VARIANTS')
    all_lights = {x[0] for d in kit.values() for x in d['lights']}
    out = []
    for joaat, model in NAME_BY_JOAAT.items():
        k = kit.get(joaat)
        if not k:
            continue
        key, label = MODELS[model]
        liveries = {w for w, _ in k['liveries']}
        configs = [v for v in variants if v['model'] == joaat and v['kind'] == 'police' and not v['unmarked']]
        if not configs:
            continue
        # The template: a regular configuration (not a one-off standout) with a roof bar, tested ones first.
        template = sorted(configs, key=lambda v: (bool(v['preset_name']), v['slicktop'], v['experimental']))[0]
        for livery, depts in k['liveries']:
            for dept in depts:
                if dept not in DEPTS:
                    continue
                own = [v for v in configs if livery in v['parts']]
                own.sort(key=lambda v: (bool(v['preset_name']), v['slicktop'], v['experimental']))
                base = own[0] if own else template
                lights = next((x[0] for x in k['lights'] if dept in x[3]), 0)
                parts = list(base['parts'])
                exact = bool(own)
                if not exact:
                    # No configuration of the game's own carries this livery (a mod shop livery: Port Gellhorn's,
                    # say). Another agency's whole configuration with the livery swapped kept that agency's paint and
                    # trim ("very wrong"): the car is the model's factory police preset with the agency's livery and
                    # light set on it, as the game's own police builds are (ItsMK1/florinida-fr, ViceNET).
                    parts = [livery] + ([lights] if lights else [])
                elif lights and NOOSE_LIGHTS in parts:
                    # The game's own configuration carries another light set (Lummox's Stanier has the NOOSE set, which
                    # lights nothing on it): the agency's own set from the kit goes in its place.
                    parts = [p for p in parts if p not in all_lights] + [lights]
                else:
                    lights = 0
                slick = base['slicktop']
                if slick and ROOF_BAR not in parts:
                    parts.append(ROOF_BAR)
                out.append((DEPTS[dept], key, label, livery, lights, exact, slick, base['config'],
                            parts))
    for dept, key, label, livery, lights in BUILT:
        parts = [livery, lights, ROOF_BAR] + [p for p in SERVICE if p not in (lights,)]
        out.append((dept, key, label, livery, lights, False, True, -1, parts))
    out.sort(key=lambda r: (r[0], r[2]))
    print('// Generated by tools/gen_agencies.py from Save Garage\'s police tables (the game\'s own vehicle data); do not')
    print('// edit by hand. Based on Save Garage by NotHGM (https://github.com/NotHGM/save-garage), GPL-3.0.')
    print('// {department key, model key, name, livery part, light set part (0: the configuration\'s own), exact (the')
    print('//  game\'s own configuration for this department), roof bar added, configuration, parts}')
    for i, r in enumerate(out):
        words = ', '.join(f'0x{p:08X}u' for p in r[8])
        print(f'static const uint32_t kAgencyParts{i}[] = {{{words}}};')
    print('const AgencyCar kAgencyCars[] = {')
    for i, r in enumerate(out):
        print(f'    {{"{r[0]}", 0x{r[1]:016X}ull, "{r[2]}", 0x{r[3]:08X}u, 0x{r[4]:08X}u, {str(r[5]).lower()}, '
              f'{str(bool(r[6])).lower()}, {r[7]}, kAgencyParts{i}, {len(r[8])}}},')
    print('};')
    sys.stderr.write(f'{len(out)} agency cars\n')
    for d in sorted(set(r[0] for r in out)):
        cars = [f"{r[2]}{'' if r[5] else '*'}" for r in out if r[0] == d]
        sys.stderr.write(f'  {d}: {", ".join(cars)}\n')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
