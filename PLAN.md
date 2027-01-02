# QtVox Plan

A Qt app that turns a recorded or generated voice line into a finished FreeSpace Open voice file. It replaces the current mix of a TTS website, Vegas projects, and Audacity macros. The slowest job today is laying Vasudan snippets under an English line by hand, so that is the part to automate best, while keeping every placement editable.

## Ground rules

- Match the existing BtA lines. New chapters must sit next to finished ones without sounding different.
- Automatic first, manual always available. Anything QtVox places or sets can be changed.
- Two treatments, named **Radio** (in mission) and **Standard** (everything else). The old notes and macros call these Special and Plain.
- Two built-in species, **Terran** and **Vasudan**, and mods can add more. Species and treatment are independent choices.
- Built for any mod, not only BtA. The BtA sound ships as presets, and nothing about it is hardcoded.
- Everything works on a batch. A single line is a batch of one.
- Out of scope for the first version: music normalization, general audio editing, mission file editing.

## Where things are

| What | Where |
|---|---|
| This repo | `E:\QtVox`, branch `main`, public at https://github.com/MjnMixael/QtVox |
| Reference workflow (trusted) | `E:\FreeSpaceOpen\FS2\BtA-999.0.0-DevEnv\Documents\AudioEditing` |
| Older variants (gap filling only) | `E:\Misc` |
| Finished lines | `E:\FreeSpaceOpen\FS2\BtA-999.0.0-DevEnv\bta_voice\data\voice` |
| Raw Terran takes | `E:\BtAVoice\Elias Pendergast` (14 match finished `special` files by name) |
| Vasudan lines before final loudness | `E:\VasudanMacro` (381; already ring modulated and with beeps, otherwise the same as the finished files) |
| FRED source (script format) | `E:\FSO-Code\fred2\voiceactingmanager.cpp` |
| Real missions | `E:\FreeSpaceOpen\FS2\BtA-999.0.0-DevEnv\bta_core\data\missions` |
| Sibling app, same setup | `E:\QtVP` |

## Workflow in the app

1. Add lines: import a script, import audio files, or type a line. Text lines can be generated with TTS.
2. Pick species and treatment. Suggest the treatment from the folder: `special` and `personas` are Radio, briefings and debriefings are Standard.
3. Vasudan only: QtVox fills the snippet track automatically. Tweak or reroll as needed.
4. Preview the finished result.
5. Export mono 44.1 kHz OGG Vorbis by default, one line, a selection, or the whole project.

## Script import

A script gives QtVox the text and the output filename of each line, so a whole mission can be generated and exported without typing or renaming.

### FRED voice scripts

FRED's Voice Acting Manager already writes these, so support them first. What the source shows:

- The first two lines are the mission filename and mission name.
- Sections are headed `Command Briefings`, `Briefings`, `Debriefings`, and `Messages`, each underlined with dashes. An export may contain only some of them.
- Entries follow a template the user can edit, with `$filename`, `$message`, `$persona`, `$sender`, `$name`, and `$note`. Three newlines follow each entry.
- The default template is four lines: `Sender: $sender`, `Persona: $persona`, `File: $filename`, `Message: $message`.
- Fields with no value are written as text such as `<no persona specified>` or `<none>`.

Because the template is editable, QtVox takes the same template as a setting (FRED's default filled in) and parses against it. Message text can span lines, so match on the template's fixed text and never on line count.

### Other formats

- CSV/TSV with a column picker for filename and text, plus optional speaker, species, and treatment.
- Later: read lines straight from `.fs2` missions.

### Import review

A table opens before anything is generated:

- Columns: include, filename, text, speaker, section, species, treatment, status, warnings.
- Filename and text are always visible and editable. Filter and bulk edit the rest.
- Warnings: missing or duplicate filename, `none.wav` and `emptymsg.wav` placeholders (both mean no voice to the engine), empty text. A repeat with the same filename and text is left out and counted.
- Treatment comes from the section: Messages are Radio, the others are Standard.
- Species comes from words to look for in the sender or persona. Each species has its own words, set in Tools > Species. Vasudan starts with `Vasudan, -VP`, because BtA personas look like `Ast-VP1`. Most BtA messages have no persona, so expect to set some by hand. Unmatched lines are Terran and easy to filter.
- Importing an updated script matches lines by filename, keeps finished work, and marks lines whose text changed.

### Text cleanup for TTS

Display text and spoken text are stored separately. Strip FreeSpace color codes, HTML, and sound notes such as `<static>`. Briefing headings (the place and date, and title lines) are left out unless the user says otherwise; whether the finished BtA briefings speak them has not been checked. Key names such as `$Tab$` are spoken as written and flagged; variables such as `$shotCounter` are left out and flagged. A per-project pronunciation list (word, say it as) covers names like Vasudan ships.

### Matching recordings

For actor recordings, drop a folder of takes on an imported script and pair them with lines by filename.

## Batch processing

- The main window is the line list: filename, text, species, treatment, status (needs audio, audio missing, ready, exported, changed since export, failed).
- Generate TTS, auto-fill Vasudan, process, and export work on the selection or everything, with progress and cancel, on worker threads.
- One bad line does not stop the batch. Failures stay marked with the reason and can be retried alone.
- Overwriting asks once per batch: skip, replace, or replace only changed lines.
- Rebuilding is non-destructive: source audio is never altered, so changing a preset and re-exporting the project always works.
- Locked snippets and hand edits survive batch auto-fill unless the user asks to replace them.
- Later: a command line mode using the same audio library.

## Configuration

- **Preset:** a complete, named treatment. An ordered list of stages, each with its settings and an on/off switch: trim, EQ, distortion, pitch shift, ring modulation, static layer, normalize, intro and outro clips.
- Presets shipped: Terran Radio, Terran Standard, Vasudan Radio, Vasudan Standard, all matching BtA. Built-ins are read-only; duplicate one to change it.
- **Species profile:** a name, its Radio and Standard presets, whether it has an alien track, its snippet packs, auto-placement settings, and TTS voice. Mods can add their own species.
- **Project:** the lines, copies of the profiles they use, script template, assignment rules, pronunciation list, output folder, and export format. Saved as one JSON file that a team can share, with relative paths.
- Presets and profiles import and export as files.
- Preset editor with live preview and an A/B switch against the unprocessed line.
- Export options: OGG quality, WAV, sample rate, subfolder rules.
- The BtA beeps and Vasudan snippets can be redistributed (user confirmed), so both ship with QtVox.

### Beeps

- Intro and outro clips are preset settings: pick any audio file, or none, separately for each end. Each has its own volume.
- Default to the BtA clips. Species can sound different because each species has its own presets.
- The static layer clip works the same way.

### Snippet packs

- A pack is a folder of audio files plus an optional JSON file with a name, author, and per-snippet settings (excluded from auto-fill, volume). A plain folder of audio files works as a pack without it.
- The BtA Vasudan snippets are the built-in pack.
- A species profile picks one or more packs. Auto-placement and the timeline editor only see "the pack", with nothing Vasudan-specific in the code, so any alien language works.
- Import a folder, and turn snippets on or off, audition them, and set volume in the snippet library.
- A new species is therefore: a profile, a snippet pack, and presets. Exporting a species bundles all three, with its beeps, into one file to share.

## Alien auto-placement (Vasudan first)

The manual process being copied: pick snippets at random, place them loosely to follow the English cadence with breaks between words, then shift them slightly ahead so the Vasudan speaks first and the "translator" talks over the top.

### Algorithm

1. Find the English phrases: 10 ms loudness envelope, speech is anything within 25 dB of the loud level, a gap of 0.2 s or more ends a phrase.
2. For each phrase, draw random snippets and lay them end to end with short random breaks until the phrase length is roughly filled. Prefer a combination that lands near the phrase end. Overshooting a little is fine.
3. Leave the English pauses as pauses in the Vasudan track.
4. Start the Vasudan earlier by the lead time, and end it earlier than the English by the early end. The voice moves later to make room; the first snippet is never cut.
5. Avoid repeats: no snippet twice in a line while others are available.

Loose is correct. This is not word alignment, and it should not try to be.

Snippets found by matching in 74 finished lines set the defaults. Lines QtVox filled itself, from pieces of `ai-voice-example.wav`, compared with them:

| | Finished | QtVox |
|---|---|---|
| Snippets per second | 0.84 | 0.84 |
| Share of the line covered | 0.70 | 0.63 |
| Ends before the English (median) | 0.51 s | 0.49 s |
| Gap between snippets (median) | 0.03 s | 0.02 s |

In finished lines the English starts about 0.15 s after the Vasudan (0.1 to 0.3 s).

### Controls

- Lead time, early end, shortest and longest break, and Vasudan volume, for each species in Tools > Species. Longer breaks make it less dense.
- **Reroll line**, **reroll phrase**, **reroll snippet**.
- Every placement is saved, so a line reopens and re-exports the same way.

### Manual editing

- Timeline with the English waveform above the Vasudan track.
- Drag snippets to move them, drag from the library to add, delete, swap, and adjust volume.
- Lock a snippet so rerolls leave it alone.
- Undo and redo for all of it.
- Snippet library with search, click to hear. Tools > Species sets which snippets fill lines, and their volume.

### Snippets

159 WAVs, 0.42 to 18.1 s, median 0.84 s, 90% under 1.6 s. Mostly 11 kHz mono, with some 22 kHz, 3 stereo, and 1 8-bit, so convert on load. Trim silence on load. Loudness is left alone, as in the finished lines.

**Stereo trap:** the 3 stereo snippets (`ish-dah-booma-ya-goon-ah`, `osevio-baxix-igazoy`, `super-star-destroyer`) have opposite-phase channels, so averaging them to mono gives silence. Take the left channel instead of mixing.

Exclude from auto-fill by default, still usable by hand: the 7 clips over 2.5 s (`vasudantalk.wav` is 18 s).

## Audio processing

### Radio effect

The Vegas chain is on the first track of the reference `VoiceMessages.veg`. The plugin names are blank in that file; they were identified by plugin ID. Vegas defines EQ widths and curves its own way, so the decoded numbers were only a starting point. The preset uses values fitted to the raw/finished pairs:

| Stage | Setting |
|---|---|
| Low shelf | -32.8 dB at 261.6 Hz |
| Peak | +12.6 dB at 1808.5 Hz, 1.45 octaves |
| Peak | +5.39 dB at 3536.8 Hz, 1.75 octaves |
| Distortion curve (in, out dB) | (-63.8,-76.2) (-45.8,-59.6) (-33.8,-41) (-21.8,-24.7) (-9.8,-16.2) (2.2,-5.5) |

- A prototype of the full chain (EQ, distortion, trim, normalize) matches all 14 finished lines at 0.98 to 0.99 correlation. On half-second pieces of files left out of the fit, the match was 0.98, against 0.90 with the decoded numbers.
- Decoded values, for reference: shelf -25 dB at 271 Hz, peaks +17.4 dB at 1818 Hz and +7.9 dB at 3960 Hz, curve (-84,-84) (-42,-66) (-18,-18) (0,-8).

### Radio wrapper

- Intro `MsgIntro.wav` and outro `MsgOutro.wav` go on after normalizing, so they are not changed by it. Both match finished files exactly.
- The outro in the reference folder is the `E:\Misc` one with about 0.1 s of near silence in front. Use the reference copy: most finished lines have a pause like that before the beep.
- Static is optional and off by default. `Static.wav` was detected in 12 of 256 sampled in-mission lines. Fainter static could have been missed.

### Vasudan

- Ring modulation of the full mix: multiply by a 105 Hz sine at 0.8 amplitude.
- Radio order: each track through its own chain, mix, trim, ring modulation with the sine starting at zero, normalize +15, beeps. Standard: no chains, trim, ring modulation, normalize.
- In `ZodSpeech.veg` the first chain is the English and the second the snippets.
- **Snippet chain** (fitted): low shelf -34.1 dB at 63.8 Hz, peaks +5 dB at 1518 Hz (0.82 oct) and +6.48 dB at 3361 Hz (2.45 oct), curve (-60,-72) (-45.3,-52) (-30,-33.86) (-18,-20.55) (0,-7.4), then +3.2 dB. 41 finished lines rebuilt in QtVox match in the first 0.12 s, before the English starts, at a median correlation of 0.90 (quartiles 0.22 and 0.97). The low ones were not looked into; a wrongly identified snippet would give that.
- **English chain** is an approximation. No raw English for a finished Vasudan line exists, so it was fitted to tone and level at the ends of finished lines, where the English is alone, using a different sentence in the same voice. The project also uses an ExpressFX distortion whose formula is not known; a second curve stands in for it.
- Whole lines made by QtVox are about 2 dB quieter on average than finished ones and about 5 dB weaker below 200 Hz. The other bands are within about 2.5 dB. **Needs tuning by ear.**
- Standard normalizes to +3.5, which the old macro did not do. Only two finished briefings are Vasudan (`bta2_d1_01_cb02`, `cb03`: -19.1 and -19.3 LUFS); QtVox lines measured -19.3 (median of 25).

### Limiter

- An optional stage, off in the built-in presets so BtA lines still match. Mods can turn it on, or duplicate a BtA preset and add it.
- Holds peaks under a ceiling (default -1 dB) with 5 ms of look-ahead, so loud lines stay loud without the game clipping them. Settings: ceiling and release time.
- Goes after normalize and before the clips stage, so it does not change the beeps.
- The preview shows a line's peak level and says when it will clip in game, so people can tell when they want it.

### Trim and loudness

- Trim silence below -48 dB.
- Finished Radio lines peak well above full scale (up to 3.4 times), so the game clips them. Match that by default.
- All 161 finished files sampled are OGG quality 10 (240 kbps mono), so that is the export default.
- ReplayGain normalize: the macros use +5 for Standard and +15 for Radio. `Dsp::loudnessDb` follows the Audacity plugin's math, and all 14 finished Radio lines measure at the level it predicts (-10.6 dB). The Vasudan Standard macro does not normalize; see Vasudan above.
- The old Radio macros cut 0.246 s and 0.146 s off the ends to remove intro and outro clips already added in Vegas. QtVox adds them once, so it does not need this.

## TTS

Piper: neural, runs offline. Keep it behind a small interface so another engine can be added, and always allow importing audio made elsewhere.

- Maintained repo: https://github.com/OHF-Voice/piper1-gpl, GPL-3.0, compatible with a GPL v3 QtVox. The older MIT `rhasspy/piper` is archived.
- The voice does not need to be British or male. Choose on pronunciation and overall sound. The current voice was only the best found on that site.
- Audition English voices of any accent or gender, using the same BtA lines, both dry and through the full Vasudan chain. Check each voice's license first.
- Voices checked so far: `northern_english_male` (CC BY-SA 4.0, 63 MB) and `alan` (model card says all rights reserved, no commercial use). **Do not ship or default to `alan`.**
- License notes of all 41 English voices were read. First choices to audition, none restricted to non-commercial use: `northern_english_male` (CC BY-SA), `alba` (CC BY), `cori-high`, `norman`, and `kristin` (public domain), `joe` (CC0). Non-commercial: `hfc_*`, `ryan`, `semaine`, `l2arctic`.
- Current releases have only Python packages, and the last ready-made programs are from 2023. QtVox builds the C library from the 1.9.2 source and loads it at run time from a `piper` folder beside the program, so it still builds and runs without it.
- On Windows, load Piper's `onnxruntime.dll` by full path first, or the older one in System32 can be picked up instead.
- Piper opens files by narrow names and its parts disagree about the encoding, so `QtVox.manifest` sets the program to UTF-8. It also throws C++ exceptions out of its C functions; `PiperEngine` catches them.
- `ai-voice-example.wav` is the quality bar, not a voice to imitate.
- Voice, speed, and variation are settings, per species profile with a per-line override. Any species can use TTS.
- Voices are downloaded on request, not bundled.

## Setup

Proposed to match QtVP: Qt 6.8.3, CMake, C++17, GPL v3, Windows and Linux, `.ui` forms, tag-triggered release workflow.

- Audio processing goes in its own library with no widgets, so tests and batch export can use it directly.
- Internal format: 44.1 kHz mono float.
- Decoding: dr_libs (WAV, MP3, FLAC) and libvorbis (OGG), all from memory, so no event loop is needed. CMake fetches libogg 1.3.5 and libvorbis 1.3.7 from Xiph on the first configure.

## Current state

- Phase 1 is done; the user confirmed it builds. Window with File, Tools, and Help menus, Options dialog (theme, default dark), release workflow.
- The icon is a placeholder drawn by script.
- The release workflow runs on version tags or by hand, as in QtVP. Neither run has happened yet. QtVP's Knossos job is left out until QtVox is ready to be listed.
- Phase 2 is done: it builds on Windows, and all 14 raw/finished pairs pass (speech 0.982 to 0.991, beeps 1.000). The Linux build is untested. `QtVox\Audio` is in the `QtVoxCore` library: `AudioFile` (load and save), `Dsp` (EQ, curve, trim, loudness), `Preset` (ordered stages, JSON, the two Terran built-ins).
- `QtVoxCheck <raw folder> <finished folder> [output folder]` runs Terran Radio over the raw takes, exports them, and compares speech and beeps separately. A line fails under 0.95 for speech or 0.99 for either beep. Not shipped.
- Terran Standard follows the macro but has no raw/finished pairs to check against.
- Phase 3 is done on Windows but the user has not tried it, and the sound has not been checked by ear. The Linux build is untested.
- `QtVoxCore` has no widgets: `Audio` and `Project` (`Project` loads and saves `.qtvox` JSON with relative paths, `LineExport` plans and runs exports). `QtVoxGui` has the windows, models, and widgets, shared by the app and `QtVoxTests`.
- A line stores the key of its last export (source file size and time, preset, format), which is how "changed since export" is found.
- `QtVoxTests` drives the real window. Offscreen needs `QT_QPA_PLATFORM=offscreen` and `QT_QPA_PLATFORM_PLUGIN_PATH` set to Qt's own `plugins/platforms`, or Qt stops on an error dialog. Output only shows with `-o <file>,txt`. `QTVOX_TEST_AUDIO` adds a folder of real recordings.
- Phase 4 is done on Windows but the user has not tried it. `Script` in `QtVoxCore` has `ScriptFile` (reads FRED and CSV) and `ScriptImport` (decides what each line would do, matches recordings). `ImportDialog` is the review window.
- FRED scripts were checked against 65 real missions (5,791 lines) written out by a throwaway script that follows `voiceactingmanager.cpp`, in the default format and a custom one. No script exported by FRED itself has been tried. `QTVOX_TEST_SCRIPTS` points the test at such a folder.
- An updated script changes only a line's text. A line that already had audio becomes "text changed" until it gets new audio or the user picks Keep Audio.
- Phase 5 is done on Windows but the user has not tried it, and nothing has been checked by ear. `Alien` in `QtVoxCore` has `SnippetPack` and `AutoPlace`. `LineRender` turns a line into finished audio for both preview and export, and fills an empty alien track. `SnippetEditor` and `TimelineView` are the editor.
- An alien track is filled the first time its line is previewed or exported. New audio clears it unless it was edited by hand. A species has a track if its profile has a snippet folder.
- `QtVoxCheck --export <project>` exports a whole project and prints the placements it made.
- Phase 6 runs with the real Piper library on Windows, checked with six voices, folders with accents and Japanese names, and a damaged voice.
- Pitch is part of the voice settings. Piper has no pitch control, so it speaks faster or slower and the result is resampled back to the right length.
- `Voices/recommended.json` lists seven voices with their licenses, pinned to one revision of the Piper voices, so Tools > Voices has something to show before the full list is fetched. The first, `en_US-ryan-medium`, is the user's pick for Vasudan by ear. Its license is non-commercial (CC BY-NC-SA 4.0), which the list and the offer both say. The first is offered when QtVox first runs without a voice. Every voice has a published sample of about 90 KB, which can be played before downloading, plain or through an effect.
- `QtVoxCheck --speak <project> <voices folder>` speaks and exports a whole project. `QTVOX_TEST_VOICES` points the tests at real voices.
- `Speech` in `QtVoxCore` has `SpokenText` (cleanup and pronunciations), `PiperEngine`, `VoiceLibrary` (installed voices and the download list), and `LineSpeech` (plans and generates lines). Speech goes in a `speech` folder beside the project, or in a temporary folder until the project is first saved, and a file that is not the line's own speech is never overwritten.
- A generated line stores a key of its words and voice, which is how "speech out of date" is found. Speech is set to -23.5 dB, the middle of the raw takes (less if it would peak over -1 dB), because the radio distortion depends on level.
- Cleanup was run on the text of all 5,791 real mission lines; 291 had something to flag.
- Phase 7 is done on Windows but the user has not tried it. Presets and species are in `SoundSetup`; `Project::soundFor` looks up everything for one line as a `LineSound`, which is what render and export jobs carry.
- Species and presets belong to the app, not a project: `SoundLibrary` keeps them in `sounds.json` in the app data folder. A project file carries a copy of what its lines use. On opening, species the library lacks are added, and otherwise the library's are used. Projects from before the library (no `usesLibrary`) had their own: those become the library's if it had none, or are added under another name.
- New projects start with the voices and pronunciations last chosen in any project.
- Species name their presets. Only species that differ from the built-in ones are saved. Terran and Vasudan can be changed and restored, but not renamed or removed.
- The static layer is the "Background sound" stage: any file, looped. `Static.wav` does not ship, because only the beeps and snippets were confirmed for redistribution.
- `SoundBundle` writes `.qtvoxspecies` and `.qtvoxpreset` files (one CBOR format) with the audio inside. Importing never replaces anything, unpacks into `sounds` in the app data folder, and refuses names that lead elsewhere or are not audio.
- A species' snippet choices are saved with it. `pack.json` in a pack folder is read but never written.
- A snippet file replaced by one of the same name does not mark lines as changed since export; replaced beeps do.
- Phase 8 has started. Exports can use 22050, 44100, or 48000 Hz, and can be sorted into the game's voice folders. Each line has a folder, from its script section or the folder its audio came from. Messages go to `special`, because a script does not say which are persona lines.
- The release workflow ran on December 28, 2026 without publishing, and both systems built and packaged. Since then it also runs the tests with two real voices, and runs `QtVox --check` on the finished packages, which reports missing speech or playback. All of it passes. Playing sound is not tested there, because the Linux machine has no audio device.
- The app's version comes from the release tag; other builds show the one in `CMakeLists.txt`.

## Phases

1. **Scaffold.** CMake project, empty main window, theme, CI.
2. **Audio core.** Load, trim, normalize, preset-driven stage chain, Terran Radio and Standard presets, OGG export. Compare with the 14 raw/finished pairs.
3. **Projects and batch.** Project file, line list, preview, batch processing and export.
4. **Script import.** FRED scripts, CSV, review table, matching recordings.
5. **Vasudan.** Ring modulation and effect chains, snippet library, auto-placement, then the timeline editor. Compare with finished Vasudan lines.
6. **TTS.** Voice audition first, then integration, text cleanup, and pronunciation list.
7. **Configuration UI.** Preset, species profile, and snippet pack editors, import and export. Includes the optional limiter stage.
8. **Polish and release.**

## Open questions

- The English effect in Vasudan Radio, by ear. Also whether the default timing sounds right.

## Working conventions

Carried over from QtVP:

- The user builds. Do not run builds to verify; check statically and ask.
- Commit and push only when asked. Short imperative subject, wrapped body explaining why, no attribution lines.
- No em or en dashes anywhere. American spelling.
- Terse comments, 4-space indentation, `m_` member prefix, connections in code with function-pointer syntax.
- When a phase or decision changes, update this file in the same commit.
- Keep `README.md` current as features land, in the same commit.
