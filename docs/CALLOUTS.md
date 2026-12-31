# Making callouts for LPDFR

There are two ways to add calls, and you can use both:

- **[A callout pack](#callout-packs):** an `.ini` file dropped into `mods\lpdfr\callouts\`. No code.
- **[The callout API](#the-callout-api):** a Lua mod or a plugin talks to LPDFR over ViceHook's event bus
  (ViceHook 0.12.0 or newer). It can make calls up while you play, offer them and hear how they end.

Both use the same call format.

## Where calls come from

LPDFR reads its calls in this order. A later section with the same `[id]` replaces an earlier one:

1. LPDFR's built-in calls (59 of them; their ids are listed at the end of this page).
2. `mods\lpdfr\callouts.ini`, your own edits.
3. Every `.ini` in `mods\lpdfr\callouts\`, in alphabetical order (name a pack `zz-...` to load it last).
4. Calls registered through the API.

To turn off a built-in call, add its section with `enabled=0`. After editing the files, choose
**Settings > Calls and patrol > Reload callouts.ini** (or `lpdfr reload` in the ViceHook console). Anything wrong (a key or
kind that doesn't exist, a twist that isn't understood, a call left out) is reported in `lpdfr.log` and
`ViceHook.log` with the file and the line. Save the files as UTF-8.

## The call format

```ini
[burglary]
title=Burglary in progress|Break-in in progress
details=A homeowner hears someone breaking in.|Someone is climbing through a window in {district}.
on_scene=Clear the house.
kind=single
suspects=1-2
comply=20
flee=60
fight=20
armed=15
weight=8
code=3
event=near:20 30% -> flee:all
event=after:20 25% -> accomplice:flee
event=arrive -> radio:{callsign}, caller says the suspects are still inside.
```

| Key | What it does |
|---|---|
| `title` | What dispatch calls it. |
| `details` | What the caller reported (shown when you respond). |
| `on_scene` | Shown when you arrive (optional). |
| `kind` | `single` (people on foot), `assault` (an attacker and a victim), `group` (people fighting each other), `driver`, `racers` (two drivers), `officer` (someone attacking an officer), `fire` (a fire to deal with) |
| `place` | Where it happens, for people on foot: `store`, `gas`, `bar`, `food`, `bank`, `park`, `venue`, `home`, `gym` or `street`, one or several (`store,gas`). LPDFR picks a named place of that kind at the right distance, or a street when there is none. Left out, LPDFR's own calls go where they fit and others happen on a street. Driving calls always happen on the road. |
| `suspects` | How many people, for `single` and `group` calls: `2` or a range like `1-3` (up to 4). |
| `comply` / `flee` / `fight` | How likely each reaction is when you arrive (relative weights). |
| `armed` | Percent chance each suspect has a gun. |
| `warrant`, `drunk`, `stolen` | `1` gives the suspect a warrant, drink in their blood, or a stolen car. |
| `weight` | How often the call comes up compared with the others. `0`: only when a mod offers it through the API. |
| `code` | `2` respond normally, `3` lights and siren. |
| `enabled` | `0` turns the call off. |
| `case` | The [investigation](wiki/Playing-a-Shift.md#investigating-a-call) it gets: another call's id (`case=roadrage`), or `none`. Left out: its own, or one that fits its kind. |

### Text variants and placeholders

`title`, `details`, `on_scene` and the text of `say`, `notify` and `radio` twists can hold
**variants** separated by `|`. One is picked each time the call comes up.

These placeholders are filled in:

| Placeholder | Becomes |
|---|---|
| `{district}` | The district of the call. |
| `{direction}` | Its direction from you. |
| `{distance}` | Its distance from you. |
| `{desc}` | Dispatch's description of the suspect ("no description yet" until there is one). |
| `{callsign}` | Your callsign. |
| `{place}` | The named place it happens at ("the scene" on a street). |

### Twists (`event=`)

Twists change a call while you're on it. Add as many `event=` lines as you like:

```
event=<when> [chance%] -> <what>[:<text>]
```

Each twist happens at most once per call, with its chance (100% if you leave it out).

**When:**

| When | Happens |
|---|---|
| `arrive` | When you arrive on scene. |
| `after:<seconds>` | That long after you arrive. |
| `near:<metres>` | When you come that close to a suspect. |
| `stopped` | When a suspect is stopped (they complied, or you stopped them). |

**What:**

| What | Does |
|---|---|
| `flee` | The suspect runs: a pursuit starts. |
| `fight` | The suspect attacks you. |
| `surrender` | Hands up. |
| `comply` | Stops and waits for you. |
| `arm` | The suspect has a gun after all. |
| `accomplice:<fight\|flee\|comply>` | A second suspect turns up and does that. |
| `victim_flee` | The victim runs away. |
| `say:<line>` | The suspect says it out loud. |
| `notify:<text>` | A message on screen. |
| `radio:<text>` | Dispatch says it. |
| `backup` | A Code 3 unit is sent to you. |
| `end:<outcome>` | The call ends with that outcome. |

Add `:all` to `flee`, `fight`, `surrender`, `comply` or `arm` to apply it to every suspect.
Otherwise it applies to the first suspect still in play.

A section that replaces one of LPDFR's calls keeps the built-in twists unless it has `event=` lines
of its own. `event=none` removes them.

## Callout packs

A pack is an ini file of calls in `mods\lpdfr\callouts\`, for example `mods\lpdfr\callouts\my-pack.ini`.
See [examples/callouts/example-pack.ini](examples/callouts/example-pack.ini). To share a pack, share
the file.

## The callout API

Plugins can also run callouts in code, add menu rows and react to everything LPDFR does: see the
[SDK](SDK.md). This section covers the text format over the event bus.

LPDFR listens on ViceHook's event bus. Every event carries JSON text. Lua mods use `vh.emit` and
`vh.on`; plugins use `eventEmit` and `eventSubscribe` from ViceHook's SDK. Lua mods need ViceMenu.

### Events you send

| Event | JSON | Does |
|---|---|---|
| `lpdfr.callouts.register` | `{"ini": "<sections>", "source": "My mod"}` | Adds or replaces calls written in the format above. They stay until the game closes and survive a reload of the files. |
| `lpdfr.callouts.remove` | `{"id": "my_call"}` | Takes a registered call away. |
| `lpdfr.callouts.offer` | `{"id": "my_call"}` | Dispatch offers that call now (on duty, with no call active). |
| `lpdfr.callouts.end` | `{"outcome": "Handled by the mod"}` | Ends the current call. |
| `lpdfr.callouts.list` | `{}` | LPDFR answers with `lpdfr.callouts`. |

### Events LPDFR sends

| Event | JSON |
|---|---|
| `lpdfr.ready` | `{"version", "api"}` (when LPDFR loads: register your calls when you hear it) |
| `lpdfr.callouts.registered` | `{"source", "count"}` |
| `lpdfr.callouts` | `{"ids": [...]}` |
| `lpdfr.callout.offered` | `{"id", "title", "district", "distance", "code"}` |
| `lpdfr.callout.refused` | `{"id", "why"}` (off duty, busy, unknown id, no place for it here) |
| `lpdfr.callout.accepted` | `{"id", "title"}` |
| `lpdfr.callout.on_scene` | `{"id", "title", "x", "y", "z", "suspects"}` |
| `lpdfr.callout.twist` | `{"id", "event"}` (the index of the `event=` line that fired) |
| `lpdfr.callout.suspect` | `{"id", "outcome"}` (arrested, escaped, neutralized, ...) |
| `lpdfr.callout.ended` | `{"id", "title", "outcome"}`. Every offered call ends with one; the outcome is `Cancelled` when it was declined, timed out, or dropped because you died or went off duty |

### A Lua example

[examples/lua/lpdfr-dynamic-calls/main.lua](examples/lua/lpdfr-dynamic-calls/main.lua) makes up a
"be on the lookout" call every few minutes. Each one has a fresh vehicle, colour, crime and suspect
behaviour. It registers the call and asks dispatch to offer it.

The core of it:

```lua
vh.on("lpdfr.ready", function()
  vh.emit("lpdfr.callouts.register", {source = "My mod", ini = [[
[my_call]
title=Suspicious package
details=A bag was left outside a bank in {district}.
kind=single
comply=70
flee=30
fight=0
event=arrive -> radio:Bomb squad is notified. Hold the perimeter.
]]})
end)

vh.on("lpdfr.callout.ended", function(_, v)
  vh.log("LPDFR call " .. v.id .. " ended: " .. v.outcome)
end)
```

## Built-in call ids

suspicious, assault, armed, stolen, warrant, shots, drunk, shoplifter, reckless, dui, hitrun, fight,
domestic, trespass, racing, officer, burglary, robbery, carjacking, vandalism, noise, panhandler,
crisis, roadrage, wrongway, asleep, drugdeal, barfight, driveoff, felon, brandishing, getaway,
harassment, hitrunped, streettakeover, pursesnatch, mugging, carbreakin, atm, prowler, squatters,
metaltheft, fireworks, dumping, kidnap, clerk, gang, parking, crowd, suspended, phonedriver, driveby,
vanjack, armedrage, wanderer, binfire, rubbishfire, debrisfire, carfire
