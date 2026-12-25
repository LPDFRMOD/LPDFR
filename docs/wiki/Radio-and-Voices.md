# Radio and voices

## The dispatcher
Dispatch talks to you over the radio, by your callsign:
- calls, with the district and a description of the suspect;
- ID and plate results, a few seconds after you run them;
- traffic stops, pursuits, backup, transport and "shots fired" calls.

Between calls you hear other traffic in the county (**Radio chatter**). Backup, medics, the air unit, transport and
the tow truck answer in voices of their own, with the road or the rotor behind them. It all comes through a police
radio's narrow channel, with its hiss and squelch: fuller from the car's speaker, thinner from the one on your shoulder.

## You talk too
Your officer says their side out loud: the questions you ask, and what you tell or ask dispatch from the Radio page.
The answer comes, and the units are sent, when you've finished talking. What you say into the microphone yourself isn't
said again. **Settings → Radio & sound → Your voice** turns it off.

Your left hand goes to your **shoulder microphone** while you talk on the radio, on foot and at the wheel, and stays there
until you've finished. It does the same while you hold push to talk; with someone in front of you, once what you say
sounds like it's for dispatch. You can keep walking and driving; aiming, shooting, fighting and drawing your gun come
first, and so does the handlebar. `radio_animation` in `lpdfr.ini`: `1` does it on foot only, `0` never.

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

- **Voices:** LPDFR uses the **American** voices in your account and gives each person one that fits their sex and
  age. It's the same voice every time you meet them, and nobody else has the dispatcher's.
  Voices labelled "neutral" are only used for women: they sound like one.
- **Delivery:** people sound like they feel: nervous, annoyed, shouting, drunk.
- **Credits:** each new line costs ElevenLabs credits. Lines are saved in `lpdfr\voices`, so a repeat is free.
- **Fallback:** no internet, a wrong key or no credits: the Windows voices take over.
- Optional: `elevenlabs_model` (default `eleven_v4_turbo`; an account without it gets
  `eleven_flash_v2_5`), `elevenlabs_dispatcher_voice`, `elevenlabs_my_voice` (your officer),
  `elevenlabs_male_voices`, `elevenlabs_female_voices` (comma-separated voice IDs, any accent), `elevenlabs = 0`.

The words people say are sent to ElevenLabs to be spoken. **Keep your key out of anything you share**,
including bug reports.
