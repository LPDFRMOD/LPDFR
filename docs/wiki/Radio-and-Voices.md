# Radio and voices

## The dispatcher
Dispatch talks to you over the radio, by your callsign:
- calls, with the district and a description of the suspect;
- ID and plate results, a few seconds after you run them;
- traffic stops, pursuits, backup, transport and "shots fired" calls.

Between calls you hear other traffic in the county (**Radio chatter**). The voice is Windows text-to-speech,
filtered to sound like a handheld radio, with key-up chirps and squelch.

## People talk back
Drivers greet you, answer your questions out loud and react when they're searched, cited, arrested, chased
or caught. Each person has their own voice and mood (calm, nervous or hostile) and their own way of talking:
polite, chatty, curt, sarcastic or jittery. Drunk people slur. Ask twice and they say "like I said...".

**Settings → Radio & sound**: dispatcher voice, radio chatter, people talk, sounds, radio volume, radio check.

## ElevenLabs voices (optional)
With an [ElevenLabs](https://elevenlabs.io) API key, the dispatcher and every person speak with ElevenLabs
voices instead of the Windows ones:
1. close the game;
2. add `elevenlabs_key=YOUR_KEY` to `lpdfr.ini`.

- **Voices:** LPDFR reads the voices in your account and gives each person a male or female one. It's the
  same voice every time you meet them.
- **Credits:** each new line costs ElevenLabs credits. Lines are saved in `lpdfr\voices`, so a repeat is free.
- **Fallback:** no internet, a wrong key or no credits: the Windows voices take over.
- Optional: `elevenlabs_model` (default `eleven_flash_v2_5`), `elevenlabs_dispatcher_voice`,
  `elevenlabs_male_voices`, `elevenlabs_female_voices` (comma-separated voice IDs), `elevenlabs = 0`.

The words people say are sent to ElevenLabs to be spoken. **Keep your key out of anything you share**,
including bug reports.
