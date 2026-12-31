# Credits and licences

LPDFR is licensed under **GPL-3.0-or-later** (see `LICENSE`). It builds on the work of:

- **DignityDC** ([github.com/DignityDC](https://github.com/DignityDC)), who wrote for LPDFR 0.9.6: career mode, repeat
  criminals and BOLOs, other units' incidents, fire calls and the fire department, the neighbourhood and the street
  (flag-downs, accidents, corner deals, rolling backup, crime scenes), the medic for one person and the hospital run,
  backup that comes and goes unit by unit, and 24 of the callouts.
- **CSTG-XiaoAI** ([github.com/CSTG-XiaoAI](https://github.com/CSTG-XiaoAI)), who translated LPDFR into Simplified
  Chinese (`lang/zh-CN.tsv`).
- **VCPDFR**: the police mod LPDFR is forked from (duty, uniforms, armory, motor pool, callouts, stops,
  arrests, backup). GPL-3.0.
- **ViceHook** ([0x000NULL/vicehook](https://github.com/0x000NULL/vicehook), MIT) and its SDK. Its native database
  comes from ScriptHook VI (CC BY 4.0). It isn't in LPDFR's zip: get it from its own
  [releases](https://github.com/0x000NULL/vicehook/releases/latest).
- **MenyooVI**: the way duty weapons are handed over.
- **vicerpf** ([0x000NULL/vicerpf](https://github.com/0x000NULL/vicerpf), MIT): reads the game's archives. It was
  used to read each police model's own vehicle data, which `tools/gen_agency_recipes.py` turns into
  `src/agency_recipes.inc` (how the game dresses each department's cars).
- **VIbrant** by Proper ([properrrr/VIbrant](https://github.com/properrrr/VIbrant), GPL-3.0): the light wash around
  police cars with their lights on and the factory flash pattern for each stage (`src/wash.cpp`).
- **GTADB** ([rolux/gtadb.org](https://github.com/rolux/gtadb.org), data CC BY 4.0): where the Port Gellhorn, Mariana
  and Lummox stations are (`src/duty.cpp`).
- **VISE** ([letilav0/VISE](https://github.com/letilav0/VISE), MIT, `licenses/VISE-LICENSE.txt`): native
  hashes and research on sirens, vehicle presets and parts, paint, speech and peds; its world POI catalog (the game's
  named places) is where calls happen (`src/places.inc`, `tools/gen_places.py`) and where the Highway Patrol,
  Vice-Dale and Key Lento stations are.
- **Kerosene** ([ACDevkit/Kerosene](https://github.com/ACDevkit/Kerosene), MIT,
  `licenses/Kerosene-LICENSE.txt`): research into vehicle part slots, kits and paints; the weapon-part fitting
  behind the K17's light (`src/weaponparts.cpp`); the game's own add-part routine, the full part list and the
  four police siren parts behind rebuilt police cars (`src/vparts.cpp`, from its vehmods and Police Siren
  code, itself from Gamen0ut's pull request #70).
- **ViceNativeELS** by paulohenriquekavasouza
  ([paulohenriquekavasouza/vicenativeels](https://github.com/paulohenriquekavasouza/vicenativeels), MIT,
  `licenses/ViceNativeELS-LICENSE.txt`): reading a car's light set and unlocking the light flags the AI locks
  (`src/elights.cpp`).
- **TenEight** by uknowgreyson23 ([uknowgreyson23/teneight](https://github.com/uknowgreyson23/teneight),
  GPL-3.0): the idea of drawing emergency lights into the world each frame.
- **Lightbar** by keiranross ([keiranross/lightbar](https://github.com/keiranross/lightbar), GPL-3.0): the
  light bar stages, ported from Luau to C++ (`src/lightbar.cpp`).
- **Im2Slothy** ([github.com/Im2Slothy](https://github.com/Im2Slothy)): the driver license and the license plates from pictures,
  with the plate that's really on the car (`src/cards.cpp`, `src/platestyles.inc`), and the menu's words in the middle of
  their rows.
- **CopHolster** by DutchxArms ([dutchxarms/GTA6-Copholster](https://github.com/dutchxarms/GTA6-Copholster)):
  the idea for the duty holster and which animations it uses. LPDFR's version is its own code.
- **GTA VI Rich Presence** by michaelpopi1
  ([michaelpopi1/GTA-VI-Rich-Presence](https://github.com/michaelpopi1/GTA-VI-Rich-Presence), GPL-3.0): the
  idea of a Discord status for GTA VI and how it talks to Discord. LPDFR's version (`src/discord.cpp`) is its
  own code, built into the plugin and about your shift.
- **Save Garage** by NotHGM ([NotHGM/save-garage](https://github.com/NotHGM/save-garage), GPL-3.0 with additional
  terms, `licenses/SaveGarage-NOTICE.txt`): every agency's police cars. Its police tables, read from the game's own
  vehicle data (each department's livery and light set per police model, named from the text on the livery
  stickers, and the game's police configurations with their full part lists), are what `src/agencies.inc` is
  generated from (`tools/gen_agencies.py`, converted for LPDFR). Based on Save Garage by NotHGM
  (https://github.com/NotHGM/save-garage). LPDFR is not Save Garage, and NotHGM doesn't make, check or support it.
- **Leonida Patrol** by Zockernext ([Zockernext/leonida-patrol](https://github.com/Zockernext/leonida-patrol),
  GPL-3.0): the police modules every patrol car carries (siren speaker, scanner, radio, light set), as found in
  game, used with the roof light bar to build a police car of a model the game has no police build for (Watson
  Bay's Bison 900).
- **Wraith ARS 2X** by WolfKnight ([WolfKnight98/wk_wars2x](https://github.com/WolfKnight98/wk_wars2x), MIT,
  `licenses/WraithARS2X-LICENSE.txt`): the second look of the radar and the plate reader. Its layout, colours, panel
  pictures and sounds are the original's, drawn by LPDFR's own code (`src/wraithart.h`). The letters come from **Heebo**,
  **Segment7** and **Barlow Condensed** (SIL Open Font License 1.1, `licenses/Fonts-OFL.txt`). The plates are LPDFR's own
  drawing of a Leonida plate.
- Kerosene's wardrobe research and Viper's NPC list: the Highway Patrol's state troopers, two models the game has
  no name for (CA1803977EEBCB17, B647837703BBC0BB).
- Station positions: the community map at [map.gtadb.org](https://map.gtadb.org) (CC BY 4.0).
