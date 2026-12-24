# Quadra site translation brief

You are translating the official website and user manual of **Quadra** (a free,
zero-DRM, GPL v3 5-in-1 instrument plugin by Fanfare) into your assigned
languages. The English canonical strings live in:

    Y:\Antigravity\fanfare-instruments\docs\i18n-src\en.json

It is a flat JSON object: 213 keys -> English plain-text values. Produce one
JSON file per assigned language at:

    Y:\Antigravity\fanfare-instruments\docs\i18n-parts\<lang>.json

with **exactly the same key set**, values translated.

## Tone

Professional studio-hardware product documentation. Idiomatic and natural in
the target language - never word-for-word literal. Short marketing sentences
stay punchy; manual sentences stay precise and instructional.

## Recycle existing Fanfare terminology (read-only sources)

Before translating, read these for established terminology in your language:

- `Y:\Antigravity\fanfare\docs\site-i18n.json` - the Fanfare Live website
  translations (look at your language's section; reuse its rendering of
  similar marketing/UI terms).
- `Y:\Antigravity\fanfare\docs\manual-<lang>.html` - the Fanfare Live manual in
  your language. The instrument sections with ids `quadra`, `b3-organ`,
  `hotelbar-ep`, `coplan-dx`, `bleep-synth` are the source material for our
  chapters 5-9 (keys `ch5.*` .. `ch9.*` and `inst.*`): reuse their phrasing and
  terminology, but ADAPT them - strip anything that only exists in the
  Fanfare Live stage host (channel strips, Songs/Scenes/Setlists/Setups,
  Stage Genie, FOH/IEM buses, tablet HUD, pedalboard, strip menus, .orstrip
  files, external VST insert slots). Quadra is a single plugin, not a stage
  host.

Never modify anything under `Y:\Antigravity\fanfare` - it is strictly
read-only. Only write your own `docs/i18n-parts\<lang>.json` files.

## Keep untranslated (brand / literal technical tokens)

Quadra, Fanfare, Fanfare Live, Quadra SF2, B3 Organ, Electric Piano,
Poloshirt FM, Hairspray VA, Leslie 122, Rhodes, Wurlitzer, DX7, DX21, DX100,
TX81Z, SF2, SFZ, VST3, AU, ASIO, WASAPI, CoreAudio, MIDI, CC, GPL, GitHub,
Chateau Grand, Salamander C5, VSCO 2 CE, Amped Strat, LushReverb, Juno,
Room 73, Room 200A, AO-28, PolyBLEP, DCO, BBD, SysEx, .syx, SHA-256, CC0, GM,
P-KEYS, LEAK, PERFORM, EDIT, INIT.

Also keep exactly as-is:
- File paths: `%APPDATA%\Fanfare`, `~/Library/Application Support/Fanfare`,
  `C:\Program Files\Common Files\VST3`, `~/Library/Audio/Plug-Ins/...`,
  `ui_settings.json`, `soundLibraryRoot`.
- Parameter names if they appear: instrument, masterGain, part1Level,
  part1Pan, part1Mute, modFxDepth, modFxRate, reverbMix, delayMix,
  delayTimeMs, delaySync, eqLow, eqMid, eqHigh.
- Numbers, ranges and units: `0..1`, `-1..+1`, `40..800 ms`, `~922 MB`,
  `~1.05 GB`, `~2 GB`, `60000 / BPM`, `12/24 dB`, `-12..+12 dB`, `0.8-10 Hz`.
- Control names written in caps inside prose (DRIVE, TONE, BARK, CUTOFF,
  RESO, VOL, LIN / SOFT / HARD / FIX, V1-V3, C1-C3, TRI, SQR, S&H, SIN,
  ROOM / HALL / PLATE, OFF).
- Product file names: Quadra.vst3, Quadra.component, Quadra.exe, Quadra.app.

## Hard rules

1. Plain text values only. NO HTML tags, NO markdown, NO emoji of any kind.
2. Valid JSON, UTF-8 **without BOM**, written with native scripts
   (ensure_ascii=False - do not escape non-ASCII as \uXXXX).
3. Every key from en.json present, no extra keys, no empty or
   whitespace-only values, no leading/trailing whitespace in values.
4. Do not add, remove or reorder keys.
5. Before finishing, validate your output with Python:
   `json.load` the file, compare its key set to en.json's key set, and
   confirm no value is empty. Fix anything that fails.
6. Write ONLY your assigned `docs/i18n-parts\<lang>.json` files. Do not
   create other files, do not edit the canonical pages, do not touch
   `Y:\Antigravity\fanfare`.

## Reporting

When done, reply with: the languages you completed, the key count per file,
and any keys where the English was ambiguous or you had to make a judgment
call.
