<br />
<div align="center">
  <a href="https://github.com/MjnMixael/QtVox">
    <img src="QtVox/Resources/icon.png" alt="Logo" width="80" height="80">
  </a>

  <h3 align="center">QtVox</h3>

  <p align="center">
    A voice line processor and generator for FreeSpace Open.
  </p>
</div>

## About

QtVox is a Qt-based tool for making FreeSpace Open voice files. It takes recorded or generated lines, applies in-mission radio or standard processing, adds alien speech under a translated line, and exports game-ready audio in batches.

**QtVox is in early development.** It can process Terran and Vasudan recordings. It can also speak lines from their text, and every effect, species, and snippet pack can be changed. See [PLAN.md](PLAN.md) for the design and progress.

## Features

- Radio (in mission) and Standard processing for Terran lines
- Automatic Vasudan speech under English lines: snippets follow the cadence and lead the translator
- Snippet timeline with move, add, swap, delete, volume, lock, reroll, undo, and redo, plus a library to search and hear
- Projects with a list of lines, their treatment, and what still needs exporting
- Script import from FRED's Voice Acting Manager and CSV, with a review of every line first
- Importing an updated script keeps finished work and marks the lines whose text changed
- Matching a folder of recordings to lines by file name
- Preview with a waveform, and comparison with the original recording
- Batch export to OGG or WAV at 22, 44.1, or 48 kHz; one bad line does not stop the rest
- Optional sorting of exported lines into the game's voice folders
- Reads WAV, OGG, MP3, and FLAC. Source audio is never changed
- Offline text-to-speech with [Piper](https://github.com/OHF-Voice/piper1-gpl): hear and download voices in Tools > Voices, pick one per species, set its speed and pitch, and generate a whole script at once. There is no need to save a project first
- Every effect and beep can be changed in Tools > Presets, with a preview on a real line and an optional limiter
- Add species with their own presets, snippet packs, and timing in Tools > Species
- Species and presets are shared by all your projects. A project file carries a copy of the ones it uses, so it opens on other computers
- Share a species or preset as one file, with its beeps and snippets inside

### Snippet packs

A snippet pack is a folder of short audio files. Add one to a species in Tools > Species. A `pack.json` file in the folder is optional:

```json
{
    "name": "My Aliens",
    "author": "Me",
    "snippets": {
        "a-long-one": { "autoFill": false },
        "a-loud-one": { "gainDb": -3 }
    }
}
```

## Building

QtVox builds with CMake and Qt 6.8.3 (Core, Gui, Widgets, Multimedia, Concurrent, Network; Test for the developer tools) on Windows (MSVC) and Linux (GCC/Clang).

### Requirements

- CMake 3.21+
- Qt 6.8.3 with the Qt Multimedia module
- Git, and an internet connection the first time CMake runs (it downloads Ogg and Vorbis)
- A C++17 compiler: MSVC (Visual Studio 2026) on Windows, GCC or Clang on Linux

### Visual Studio 2026

Generate the solution against your Qt install, then open it:

```bash
cmake -S . -B build/vs2026 -G "Visual Studio 18 2026" -A x64 -DCMAKE_PREFIX_PATH=C:/Qt6/6.8.3/msvc2022_64
```

Open `build\vs2026\QtVox.slnx` and build/run with F5. Alternatively, use **File > Open > Folder** on the repo root; VS reads `CMakePresets.json` directly.

### Command line (Linux or Windows)

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/Qt/6.8.3/gcc_64
cmake --build build
```

Speech uses Piper, which CMake downloads and builds the first time (about 120 MB for ONNX Runtime, plus the sources of Piper, eSpeak NG, and Open JTalk). Add `-DQTVOX_PIPER=OFF` to leave it out; everything but speech still works. Building Piper needs CMake 3.26.

Add `-DQTVOX_BUILD_TOOLS=OFF` to skip the developer tools (`QtVoxCheck` and `QtVoxTests`).

## Dependencies

- **[libogg](https://github.com/xiph/ogg)** 1.3.5 and **[libvorbis](https://github.com/xiph/vorbis)** 1.3.7: OGG Vorbis reading and writing. BSD 3-Clause.
- **[dr_libs](https://github.com/mackron/dr_libs)**: WAV, MP3, and FLAC reading. Public domain or MIT-0.

- **[Piper](https://github.com/OHF-Voice/piper1-gpl)** 1.9.2: text-to-speech, loaded when needed. GPL v3. Voices are downloaded separately and each has its own license.

## Credits

QtVox is developed by Mike Nelson.
Licensed under the GNU GPL v3. See [LICENSE](LICENSE).
