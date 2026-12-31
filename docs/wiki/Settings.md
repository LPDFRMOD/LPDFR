# Settings (`lpdfr.ini`)

`mods\lpdfr\lpdfr.ini` holds LPDFR's settings. Most are in the in-game **Settings** menu; the rest are here.
Edit the file while the game is closed. `1` is on, `0` is off.

`lpdfr reload` in the ViceHook console reads the file again while you play, but not all of it. These are only read when LPDFR
starts: most of `backup_...`, `ems_...` and `units_...`, career mode, criminals, other units' incidents, the street and the
neighborhood, crimes on patrol, `suspects_run`, `smart_pull_over`, `copy_my_car`, `search_areas`, `aim_light`, Discord,
updates and the player count.

## General
| Setting | Default | What it does |
| --- | --- | --- |
| `auto_start` | `1` | Start with the game. `0`: type `lpdfr` in the ViceHook console. |
| `callsign` | | Your radio callsign (e.g. `1 Robert 27`). |
| `officer_gender` | `male` | Who you play on duty: `male`, `female` or `random`. |
| `never_wanted_on_duty` | `1` | Other police leave you alone on duty. |
| `show_prompts` | `1` | Button prompts at the bottom of the screen. |
| `prompts` | `auto` | Prompt buttons: `auto` (the device you used last), `keyboard` or `pad`. |
| `screen_look` | `standard` | How LPDFR looks on the screen: `standard`, or `bare` for only words and more of the street (also *Settings > Screen > Screen look*). |
| `hide_when_paused` | `1` | Everything LPDFR draws is gone while the game is paused or another program is in front. `0` leaves it on the screen. |
| `xp_bar` | `1` | In career mode a bar at the top of the screen shows the XP you've just earned and what's left to the next rank (also *Settings > Screen > XP bar*). `0`: no bar. |
| `units` | `imperial` | Speeds and distances everywhere LPDFR shows or says them: `imperial` (mph, feet, miles) or `metric` (km/h, meters, kilometers). Also *Settings > Screen > Units*. |
| `pad_hold` | `1` | While LPDFR uses the D-pad, A and B (cross, circle), the game doesn't. `1`: on a PlayStation controller the game's own actions on them are switched off too, for launchers that read it directly. `0`: ViceHook's way only. `2`: only by switching the actions off, on any controller (for testing). |
| `language` | `en` | The translation in use: the name of its file in `mods\lpdfr\lang\` without `.tsv` ([Translating](Translating.md)). |
| `language_missing` | `0` | `1`: texts the translation has no line for are listed in a `.missing.tsv` file beside it. |

## Calls
| Setting | Default | What it does |
| --- | --- | --- |
| `auto_callouts` | `1` | Dispatch sends calls by itself. |
| `callout_minutes` | `3` | Minutes between calls. |
| `callout_distance` | `1` | `0` near (300-550 m), `1` medium (550-1100 m), `2` far (1000-1800 m). |

## Backup and the street
| Setting | Default | What it does |
| --- | --- | --- |
| `shots_fired_backup` | `1` | After shots (yours, or at you) you're asked "10-99?". `0`: never asked. `2`: two Code 3 units are sent at once, without asking. |
| `fire_truck_model` | | A fire truck model name to try first, if the usual ones aren't in your game. |
| `pursuit_auto_backup` | `1` | Two Code 3 units join every pursuit. |
| `backup_dynamic` | `1` | Officers get out one by one, check in, spread out to keep watch, and units clear one at a time. `0`: the old behaviour. |
| `backup_local_units` | `1` | A police car already on patrol near you joins before a unit is made. `0`: units are always made. |
| `criminals` | `1` | People you arrested, cited or lost can turn up again. |
| `criminal_minutes` | `8` | About how often one of them may turn up. |
| `bolo_delay_minutes` | `15` | The soonest a suspect who got away is seen again (up to three times this). |
| `dispatch_incidents` | `1` | Other units' incidents on the radio, some of which you can join. `0`: made-up radio chatter instead (`radio_chatter`). |
| `dispatch_minutes` | `4` | About how often a new incident starts. |
| `evidence` | `1` | In career mode a judge goes by the evidence you have: things to find with your flashlight, DNA samples and the lab ([more](Career-and-BOLOs.md#evidence)). `0`: none of it, and charges are judged as before. |
| `career_discipline` | `1` | In career mode, people who see you hurt someone for nothing film you or report you, and it leads to hearings. `0`: nobody does. |
| `bodycam_pictures` | `1` | With a body camera plugin, in career mode: a complaint keeps up to ten pictures of your screen from when it happened, for the hearing. They stay on this PC, in `mods\lpdfr\bodycam`, and are deleted with the complaint. `0`: only the words. |
| `career_dismissal` | `1` | On a final warning the board can end your career, and it starts over. `0`: you're demoted at worst. |
| `career_unlocks` | `1` | In career mode, equipment and special units open up with your record, cars with your rank. `0`: everything from the start. |
| `smart_traffic` | `1` | Pulled-over drivers avoid other cars; traffic slows at your stops. |
| `police_presence` | `1` | Speeders slow for your car; corner deals break up. Not for an undercover car with its lights off. |
| `rolling_backup_chance` | `30` | Percent of traffic stops another car checks on. `0`: never. |
| `code_five_stops` | `1` | A stopped car that comes back stolen or wanted becomes a Code 5 stop: your backup orders everyone out at gunpoint. `0`: they only cover you. |
| `suspects_run` | `1` | Stopped people with a warrant, a stolen car and the like sometimes run, drive off or fight. `0`: they go along with it. |
| `walk_backwards` | `1` | Someone with their hands up who's told *Walk back to me* turns their back to you and walks backwards. `0`: they walk toward you, facing you. |
| `smart_pull_over` | `1` | Drivers look for a place off the lanes to stop, and move over again when they're still in one. `0`: the old way, at the game's own side of the road. |
| `copy_my_car` | `1` | *Copy my car*: a stopped driver does what your patrol car does. `0`: not in the menus. |
| `flagdowns` | `1` | People flag you down. |
| `flagdown_minutes` | `6` | About how often. |
| `accidents` | `1` | Real collisions near you, with 911 calls. |
| `accident_minutes` | `12` | About how often one is tried. |
| `neighbourhood_memory` | `1` | People remember you. |
| `memory_after_minutes` | `20` | How long before they can turn up again. |
| `grudges` | `2` | What people who hold something against you may do: `2` everything, `1` nobody brings a gun, `0` words only. |
| `hotspots` | `1` | Priority patrol areas. |
| `search_areas` | `1` | A circle on the map to look for a wanted person or car in, by their description. `0`: a mark where they were reported. |
| `crime_scenes` | `1` | Scenes to go back to after a shooting. |
| `scene_after_minutes` | `30` | How long before there is a scene to go back to. |
| `pursuit_air_search` | `1` | An air unit searches when you lose sight of a suspect. |
| `air_one_light` | `1` | Air One lights up the suspect in a pursuit with its searchlight. `0`: no light. |
| `air_one_code4` | `1` | When it's over your officer raises four fingers to Air One by themselves: code 4, they fly home. `0`: only by radio. |
| `pursuit_route` | `1` | A route on your map to a suspect only one of your units sees. `0`: the marker without the route. |
| `calm_bystanders` | `1` | Passers-by don't panic at sirens, guns or crashes while you're on duty. |
| `drawn_unit_lights` | `1` | Red and blue light drawn on Code 3 units that have no lights of their own. |
| `booking_range` | `80` | How close to a station you must be to book suspects (m). |

## Duty kit
| Setting | Default | What it does |
| --- | --- | --- |
| `duty_loadout` | (K17, taser, baton, flashlight) | Weapons issued on duty. See [Customising](Customising.md). |
| `duty_weapon_light` | `1` | Fit the weapon light on the duty K17. |
| `aim_light` | `1` | The K17's light comes on while you aim. |
| `duty_holster` | `1` | Police holster animations for your sidearm. |
| `holster_keep` | `1` | Your sidearm can be seen in its holster: after a car ride and some animations the game leaves it there unseen, and LPDFR shows it again. It never draws it, only you do. `0` leaves it to the game. |
| `holster_parts` | `1` | The gun LPDFR hangs in the holster is put together from the pistol's real parts. `0` hangs the game's plain gray block. |
| `radio_animation` | `2` | Your hand goes to your shoulder microphone while you talk on the radio. `1`: on foot only. `0`: never. |
| `patrol_car` | `1` | A patrol car of your own at the start of a shift. |
| `start_screen` | `1` | The start of shift screen, with your officer beside the car. `0`: a page in the police menu instead. |
| `car_parts_<agency>_<model>` | | What you've put on that car or taken off it on the [Customize](Department-Vehicles.md#customize-your-car) page (`car_parts_undercover_<model>` for an unmarked one). Take the line out for the car as it comes. |
| `start_here` | `0` | `1`: the shift starts where you are, not at the station (the screen's *Start* row). |
| `undercover_car` | (empty) | The undercover car you drive instead of a marked one, by name (`Stanier`, `Bison 1800`...). Empty: a marked car. |
| `undercover_paint` | `Black` | Its colour, by the name in the menu. |

## The MDT
| Setting | Default | What it does |
| --- | --- | --- |
| `mdt_key` | `I` | Key that opens the MDT, parked in a police car (`none` for no key: it's in the police menu too). |
| `mdt_pad` | `B` | The pad button that opens it, held with the modifier (LT): `A`, `X`, `Y`, `RB`, `LS`... or `none`. |
| `mdt_camera` | `1` | The camera goes to the laptop in the car. `0`: the MDT is a panel over the normal view. |

## Traffic radar
| Setting | Default | What it does |
| --- | --- | --- |
| `radar_key` | `J` | Key that turns the radar on and off (`none` for no key). |
| `radar_lock_key` | `L` | Key that locks and unlocks the front target. |
| `radar_on` | `0` | How you left the radar. `1`: it's on again the first time you drive a police car each shift. |
| `radar_units` | `mph` | `mph` or `kmh`. The old setting: it only counts while there's no `units` in the file (*Settings > Screen > Units* writes that one). |
| `radar_tolerance` | `5` | How far over the road's limit counts as speeding (`8` in km/h). |
| `radar_default_limit` | `45` | The limit used where a road has none (`70` in km/h). |
| `radar_alert` | `0` | Also alert at this speed whatever the limit (`0`: off). |
| `radar_range` | `160` | How far the antennas read (m, 40 to 300). |
| `radar_look` | `lpdfr` | How the radar and the plate reader look and sound: `lpdfr` or `wraith`, a Wraith ARS 2X (also *Settings > Screen > Radar look*). |
| `radar_size` | `100` | How big the radar and the plate reader are, in percent (40 to 160), in either look (also *Settings > Screen > Radar size*). |
| `plate_reader` | `1` | The plate reader comes on with the radar. `0`: never (also *Your car and gear > Plate reader*). |
| `plate_reader_tags` | `1` | The plate and what came back for it over the car, in the radar's marker or for a moment by itself. `0`: not shown; a stolen car or a wanted owner is always marked (also *Your car and gear > Show the car it read*). |

## Backup on scene
| Setting | Default | What it does |
| --- | --- | --- |
| `backup_idle_scenarios` | `0` | `1`: officers on scene with nothing to do play the game's animations (notes, phone, photos). Off by default: some looked like gym moves. Off, they stand by and watch the scene. |
| `backup_idle_skip` | | Scenario hashes (comma separated) officers on scene won't play. Each one played is logged as `backup: officer on scene plays scenario ...`. |
| `backup_guard` | `1` | Walk away from a prisoner and one unit on scene stays with them until you're back. `0`: off. |
| `backup_clear_traffic` | `1` | Traffic in the way of a unit coming to you is taken off the road where you aren't looking (Settings > Lights, traffic and stations > Clear traffic for units). Each car taken is logged as `clearway: ...`. `0`: off. |
| `backup_style_code3` | `4018023F` | The driving flags (hex) of a unit responding Code 3: brakes for cars and people it can't get round, steers round and overtakes, doesn't wait at lights. |
| `backup_style_code2` | `001040BF` | The same for Code 2: drives with the traffic, steers round what stands in its lane. |
| `backup_your_road` | `1` | Units, the K9 car and the transport car drive in along the road you came by, behind your parked car (in the log: `approach: ...`). `0`: by the game's own route, as before. |
| `units_keep_rolling` | `1` | A driven unit's speed is watched every frame: when the game takes all of it off the car in one frame (units stopped and set off again every half second), it is given back at once (in the log: `kept rolling: ...`). Not when it brakes, hits something, or somebody is in front of it. `0`: off. |
| `units_off_road` | `1` | You (or the car to be towed, a patient, a body) are off the road: units come by road to where a way in leaves it, then drive in round the trees, and leave the same way. A unit that drives past you stops and comes from where it is. `0`: they only use roads and the crew walk the rest. In the log: `offroad: ...`. |
| `backup_stop_lights` | `1` | A Code 2 unit puts its lights on (no siren) once it has parked behind a traffic stop. `0`: it stays dark. |
| `backup_chase_manners` | `1` | Pursuit units don't ram or spin out the suspect's car when they drive by the game's own chase task (the last resort). `0`: left out. |
| `backup_hold_until_built` | `0` | `1`: a unit's car stays hidden and still where it was made until every part is on (as your patrol car does), then sets off. |
| `backup_builder` | `1` | `0`: backup cars and crews are made on LPDFR's main script, as before (the HUD may flash while a unit is made). |
| `units_board_in_view` | `1` | A crew member who can't get back into their car is seated by hand where you can't see it; in your view they get half a minute more first. `0`: never in your view (the car goes without them after a minute). |

## EMS
| Setting | Default | What it does |
| --- | --- | --- |
| `ems_animations` | `1` | A medic kneels over a patient who is down (the game's "kneel, inspect ground" animation). `0`: they stand by the patient. |
| `ems_bag` | `1` | The medics bring a first-aid bag from the ambulance, set it down by the patient and take it back. `0`: no bag. |
| `ems_bag_right`, `ems_bag_forward`, `ems_bag_up` | `0.30`, `0.05`, `-0.50` | Where the bag sits beside the medic who carries it (m from their middle), if it looks off. |
| `ems_transport` | `1` | Someone badly hurt (or brought back) walks to the ambulance with a medic and is driven to hospital. `0`: everyone is treated on scene. |
| `ems_brief` | `1` | A medic walks over and tells you what they did before the unit leaves. `0`: a notice only. |
| `arrest_animations` | `1` | You, backup, your partner and the tactical team cuff people with the game's own arrest animations: on their feet, on the ground, or after a tackle. The same for taking the cuffs off and for a pat down. `0`: all of it happens at once, and nobody is tackled. |
| `sobriety_animations` | `1` | The field sobriety test and the breathalyzer (for someone on foot) with the game's own animations. `0`: the field test gives you its result at once, and the breathalyzer is just held out to them. |
| `drunk_walk` | `1` | Someone drunk you're dealing with sways and staggers on their feet. `0`: they stand and walk like anyone else. |
| `coroner` | `1` | When EMS can't revive someone, the coroner is called and collects the body. `0`: the body stays. |
| `coroner_in_view` | `1` | If the game won't let the body lie on the gurney, it's taken away while the attendants stand over it, even with you watching. `0`: only when you aren't looking. |
| `coroner_body_up` | `0` | Moves the body up (or down, negative) on the gurney, in metres. |
| `ems_line_up` | `1` | At a traffic stop, or with your car parked along the road, the ambulance pulls up in line behind your car as backup does. `0`: it stops at the roadside near the patient. |
| `escort_by_arm` | `1` | You, transport officers and backup take a prisoner by the arm with the game's own animation and walk them. `0`: the prisoner walks along beside you, as before. |
| `k9_partner` | `0` | `1`: your own police dog joins you every shift (Settings > You and your partners > K9 partner; in career mode once it's unlocked). |
| `k9_name` | `Rex` | Its name, up to 20 characters: any name you like. |
| `k9_breed` | `0` | `0`: Belgian Malinois. `1`: German shepherd. |
| `k9_dog_rides` | `1` | The K9 rides in the back of the handler's car and gets out with them. `0`: it appears beside the car on arrival, as before. |
| `booking_walk_in` | `1` | Someone you book at a station gets out of your car and walks in. `0`: they're taken away at once, as before. |
| `booking_escort` | `1` | Officers come out of the station and walk your prisoners in. `0`: you book them from the menu and they walk in alone. |

## Lights and siren
| Setting | Default | What it does |
| --- | --- | --- |
| `lightbar` | `1` | Siren button in stages: lights only, lights and siren, off. |
| `lightbar_lights_only` | `1` | The stage with only the lights. `0`: the siren button is the game's own, without stages. |
| `lightbar_quick_off` | `0.4` | Seconds for a double tap to switch the lights off (`0`: no double tap). |
| `lightbar_off_key` | `O` | Key that switches everything off (`none` for no key). |
| `lightbar_stick_blip` | `0` | `1`: pushing the left stick up blips the siren again. |
| `lightbar_police_only` | `0` | `1`: stages on police vehicles only (ambulances and fire trucks keep the game's siren). |
| `headlight_fix` | `1` | In a car LPDFR built, a tap of the headlight button that the game answers with no change switches the lights on (or off) through the game's own light switch. `0`: left to the game. Either way the log says what each tap did (`headlights:` lines). |
| `whole_car_presets` | `0` | How agency cars are dressed. `0`: part by part, from the game's own records; if a car doesn't come out right, LPDFR falls back to `1` for it. `1`: the same parts handed to the game as one ready-made look (0.9.9 and older): the game takes such a car's speed away about twice a second. `2`: the oldest way (the model's own look, then part by part). |
| `light_wash` | `1` | Red and blue light thrown onto the street around your car when its lights are on (adapted from VIbrant). |
| `light_wash_units` | `1` | The same around up to four police cars near you with their lights on. |
| `light_wash_intensity` | `800` | How bright, in percent (0-1200). |
| `light_wash_range` | `38` | How far your car's wash reaches, in metres. `light_wash_unit_range` (`32`) is the units'. |
| `lights_only_pattern` | `2` | The car's factory flash pattern for lights only (1-4; `0` leaves the game's). Lights and siren is always pattern 1. |

## Voice commands
| Setting | Default | What it does |
| --- | --- | --- |
| `voice` | `1` | Voice commands. |
| `voice_key` | `K` | Push-to-talk key. |
| `voice_pad` | `RS` | Push-to-talk pad button (`RS`, `LS`, `LB`, `RB`, `VIEW`...). |
| `voice_mic` | | The microphone (set it in the menu). Empty: Windows' default. |
| `voice_free_speech` | `1` | Match free speech to the nearest command; roleplay replies. |
| `voice_min_confidence` | `0.3` | How sure the recognizer must be (0 to 1). |
| `investigations` | `1` | Every call has a story to work out: witnesses, evidence, people who lie, and what really happened at the end. `0`: calls without it. |
| `voice_log_speech` | `0` | `1` writes what free speech heard in `lpdfr.log`. It is whatever was said in the room: leave it off if you share logs. |
| `voice_cache_mb` | `300` | Disk space for saved ElevenLabs lines, in MB. Past it, those not heard for longest are deleted at start. `0`: no limit. |
| `voice_takes` | `3` | How many recordings ElevenLabs makes of a line you hear often, so it isn't the same every time (1 to 5). `1` costs the fewest credits. |

## Radio and sound
| Setting | Default | What it does |
| --- | --- | --- |
| `radio_voice` | `1` | The dispatcher speaks. |
| `radio_chatter` | `1` | Made-up calls in the county between yours. Only heard with `dispatch_incidents = 0`: otherwise the other units on the radio are real ones. |
| `ped_voices` | `game` | `game`: people talk out loud, with an ElevenLabs voice if you have a key, else with a Windows one. `windows`: the same, and the few lines `game` only shows as subtitles are spoken too. `off`: subtitles only, for your officer as well. |
| `officer_voice` | `1` | Your officer says your questions and radio calls out loud. |
| `voices_outside` | `1` | People's voices come from where they stand, with the street around them. `0`: the plain recording in both ears (also *Settings > Sound and voice > Voices from where they stand*). |
| `sounds` | `1` | Radio chirps, tones and menu sounds. |
| `radio_volume` | `80` | Volume of the dispatcher and LPDFR's sounds (%). |
| `elevenlabs_key` and others | | See [Radio and voices](Radio-and-Voices.md). |

## Tow truck
The tow unit is a flatbed: the game's Yankee with its car carrier body. The driver backs the car up two ramps onto the deck, and it goes with the truck. Nothing longer than 7.5 m fits on it.

| Setting | Default | What it does |
| --- | --- | --- |
| `tow_body` | `flatbed` | `flatbed`: the Yankee with the car carrier body, the car loaded onto its deck. `hook`: the Yankee as the wrecker, the car hung behind it (as before). |
| `tow_load_animation` | `1` | The car goes to the truck on its own wheels, up two ramps and onto the deck. `0`: it is put on the deck in one go. |
| `tow_driver_drives` | `1` | The driver gets in at the car's wheel and backs it onto the deck. A car that can't be driven (on its roof, burnt out) is pulled up by the winch. `0`: always the winch. |
| `tow_load_tilt` | `1` | The car tilts as it climbs onto the deck. `0`: it stays level (if it ever tilts the wrong way). |
| `tow_bed_adjust` | `0` | Raises (or, below 0, lowers) the car on the deck or the trailer (m). |
| `tow_deck_height` | | Height of the deck above the truck's middle (m). Empty: measured on the truck, else `0.28` from the game's data. |
| `tow_flatbed_preset` | | Another Yankee preset to use as the flatbed (8 hex digits). Empty: `689467FE`, the only one with the car carrier body. |
| `tow_truck_model` | `towtruck` | The truck's model (a list, the first that can be made). Another model than `towtruck` is not a flatbed: the car goes on its trailer or hangs behind it. |
| `tow_trailer_model` | `none` | A car trailer for a truck that isn't the flatbed. |
| `tow_gap` | `0.4` | `tow_body = hook`: gap between the truck and the towed car (m). |
| `tow_lift` | `0.35` | `tow_body = hook`: how high the towed car is lifted (m). |
| `tow_pitch` | `7` | `tow_body = hook`: how much the towed car tilts (degrees). |
| `tow_clear_traffic` | `1` | Traffic between the tow truck and the car, round the car and in the place the truck pulls up in is taken off the road where you aren't looking, under the same rules as for backup (`backup_clear_traffic` switches both off). `0`: left alone. |
| `tow_clear_parked_in_view` | `0` | A parked car that is nobody's standing in the place the truck pulls up in is taken away out of your view only; the truck pulls up a length further on if one stays. `1`: also in your view, once the truck is near. |
| `tow_clear_held_traffic` | `1` | While you hold traffic stopped, a truck that got stuck has the held cars in its way taken off the road, out of your view. `0`: never while the road is closed. |
| `tow_style` | `001040BF` | How the tow truck drives (the game's driving flags, hex): with the traffic, steering round what stands in its lane. |
| `tow_style_stuck` | `4018023F` | How it drives once it isn't getting closer, and while you hold traffic stopped: overtakes, uses the oncoming lane, doesn't wait at lights, still brakes for what it can't pass. |
| `tow_reverse` | `1` | A truck that is stuck backs up a few metres before it tries its route again. `0`: never. |
| `tow_road_spot` | `1` | The truck pulls up on the road's own line past the car. `0`: past the car along the line it drove in on (as before). |

`tow_good_preset`, `tow_box_presets`, `tow_not_flatbed` and `tow_preset` are no longer used: the flatbed is known from the game's own vehicle data.

## Partner and patrol crimes
| Setting | Default | What it does |
| --- | --- | --- |
| `partner` | `0` | `1`: an officer rides with you every shift (Settings: Partner). |
| `patrol_events` | `1` | Crimes on patrol: things happen near you between calls. `0` turns them off. |
| `patrol_event_minutes` | `10` | Roughly how often something happens on patrol (1 to 60). |
| `patrol_event_quiet_minutes` | `3` | Nothing happens until you've been free this long (1 to 30). |

## Discord status
| Setting | Default | What it does |
| --- | --- | --- |
| `discord_presence` | `1` | Show what you're doing on shift as your Discord status. `0` turns it off. |
| `discord_off_duty` | `1` | Show "Off duty" while you're not on shift. `0`: no status at all off duty. |
| `discord_app_id` | LPDFR's | The Discord application whose name shows ("Playing LPDFR"). Only change it to use your own. |

Discord has to be running on the same PC (the desktop app; Vesktop or Equibop with arRPC on). The status
clears when you close the game.

## Updates
| Setting | Default | What it does |
| --- | --- | --- |
| `check_updates` | `1` | When the game starts, ask GitHub whether a newer LPDFR is out. If so you get a notification and **Update available** beside *Settings* in the police menu, with a row that opens the download page. Nothing is downloaded for you. `0` turns it off. |

## Player count
| Setting | Default | What it does |
| --- | --- | --- |
| `player_count` | `1` | Counts you among the people playing LPDFR right now. The number is on the website, in the README and under *Settings > About and testing* in the police menu. `0` turns it off. |
| `player_count_server` | LPDFR's | The address of the counter. Only change it if you run your own (`server/count.py`). |

While you play, LPDFR sends the counter a random number about every 2 minutes. The number is made up when the game starts
and never saved. No name, no game details and nothing from your PC is sent. Like any website, the counter sees your
internet address; it keeps it in memory for 5 minutes, only to stop one person faking a crowd, and never writes it down.
The address goes through Cloudflare, which stands in front of the counter.

## Written by LPDFR
These hold what LPDFR learned and your progress. Leave them alone unless you want to reset something:
- `saved_cars_<department>`: the real police cars it copied (one long line each);
- `real_cars_<department>`, `lightbar_preset_<model>`, `police_liveries`, `dept_look_*`: department vehicles;
- key bindings (`key_*`, `pad_*`, `pad_modifier`, `pad_layout`);
- `recent_calls`: the calls dispatch gave you lately, held back so they don't come round again soon;
- `station_1` to `station_7`: stations you added (`Name|x|y|z`; you can change the name);
- `patrol_car_models`: what the motor pool hands out; `motorpool_x`, `motorpool_y` and `motorpool_z`: where its officer stands;
- `start_uniform_<agency>`, `start_car_<agency>`: what you last picked on the start of shift screen;
- `plugins_off`: the plugins you turned off;
- `told_investigations`: `1` once you've been told how to work a call; delete the line to be told again;
- `holster_ways`: `0` once asking the game to show your holstered gun did nothing, twice; delete the line to have it try again;
- `career_arrests`, `career_stops` and the like: your stats of all time. Career mode itself (rank, certifications, unlocks,
  discipline) is in `career.ini` beside this file; `last_department` in it is the agency you worked for last, when it wasn't
  your own.
