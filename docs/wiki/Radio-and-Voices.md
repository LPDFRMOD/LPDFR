# Radio and voices

## The dispatcher
Dispatch talks to you over the radio, by your callsign:
- calls, with the district and a description of the suspect;
- ID and plate results, a few seconds after you run them;
- traffic stops, pursuits, backup, transport and "shots fired" calls.

Between calls you hear [other units](Career-and-BOLOs.md#other-units) at work. With `dispatch_incidents = 0` in `lpdfr.ini` it's
made-up traffic instead, and **Radio chatter** turns that off. While you're at a scene, on a stop or talking to somebody, their
routine calls wait; a unit in trouble or in a chase still comes through. Backup, medics, Air One, transport and
the tow truck answer in voices of their own, with the road or the rotor behind them. It all comes through a police
radio's narrow channel: the click of their button, the hiss under the voice, a crackle when a unit drives behind something,
and the crash of static when they let go, until your radio shuts. Fuller from the car's speaker, thinner from the one on your
shoulder.

## You talk too
Your officer says their side out loud: the questions you ask, and what you tell or ask dispatch from the police menu.
The answer comes, and the units are sent, when you've finished talking. What you say into the microphone yourself isn't
said again. **Settings > Sound and voice > Your voice** turns it off.

Your left hand goes to your **shoulder microphone** while you talk on the radio, on foot and at the wheel, and stays there
until you've finished. It does the same while you hold push to talk; with someone in front of you, once what you say
sounds like it's for dispatch. You can keep walking and driving; aiming, shooting, fighting and drawing your gun come
first, and so does the handlebar. `radio_animation` in `lpdfr.ini`: `1` does it on foot only, `0` never.

## People talk back
Drivers greet you, answer your questions out loud and react when they're searched, cited, arrested, chased
or caught. Each person has their own voice and mood (calm, nervous or hostile) and their own way of talking:
polite, chatty, curt, sarcastic or jittery. Drunk people slur. Ask twice and they say "like I said...".

**Settings > Sound and voice**: dispatcher voice, your voice, people talk, voices from where they stand, radio chatter, and
under them the microphone, sounds, radio volume and a radio check.

## ElevenLabs voices (optional)
> **Work in progress.** Who speaks and how they sound on the street is still being worked on, and will change.

With an [ElevenLabs](https://elevenlabs.io) API key, the dispatcher and every person speak with ElevenLabs
voices instead of the Windows ones:
1. close the game;
2. add `elevenlabs_key=YOUR_KEY` to `lpdfr.ini`.

- **Voices:** 39 real **Americans** from ElevenLabs' voice library (15 women and 24 men, young to old, from the South, Boston,
  California and in between), recorded talking the way they talk. Each person gets one that fits their sex and age and keeps it.
  Somebody new never gets a voice you've just heard: everybody else their age has a turn first. Nobody has the dispatcher's or yours.
- **The first time** you play with a key, each voice says one short line in the background (about 150 credits, once): a voice
  that's new to your account takes ElevenLabs 5 seconds to fetch, and afterwards they all answer at once. ElevenLabs lists them
  under **My Voices** in your account; they don't take up your custom voice slots.
- **Free ElevenLabs plans** can't use the library: LPDFR then takes the American voices in your account.
  `elevenlabs_library = 0` does the same on a paid plan.
- **Delivery:** nobody is told to act, only drunk people slur. On the radio they talk like people at work: the dispatcher
  quick and flat, you and the other units steady, and faster in a chase.
- **Where they stand:** people talk to you from where they are. You hear them from their side while you or they move, fainter
  farther off, duller with their back to you or behind a car window, and with the ground and the walls around them. *Settings >
  Sound and voice > Voices from where they stand* (`voices_outside = 0`) gives you the plain recording in both ears.
- **Takes:** a line you hear often is recorded up to three times (`voice_takes`), so it never sounds the same twice in a row.
- **Credits:** each new line costs ElevenLabs credits. Lines are saved in `lpdfr\voices`, so a repeat is free.
- **Fallback:** no internet, a wrong key or no credits: lines that were saved are still heard, the Windows voices say the rest.
- Optional: `elevenlabs_model` (default `eleven_v4_turbo`; an account without it gets
  `eleven_flash_v2_5`), `elevenlabs_dispatcher_voice`, `elevenlabs_my_voice` (your officer: the ID of any voice you like),
  `elevenlabs_male_voices`, `elevenlabs_female_voices` (comma-separated voice IDs, any accent), `elevenlabs = 0`.

The words people say are sent to ElevenLabs to be spoken. **Keep your key out of anything you share**,
including bug reports.
