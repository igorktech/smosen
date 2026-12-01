<p align="center">
  <img src="assets/logo-readme.png" alt="smosen" width="480">
</p>

<p align="center">
  <a href="src/tts.h"><img alt="C99" src="https://img.shields.io/badge/C-C99-242424?style=for-the-badge&logo=c&logoColor=white"></a>
  <a href="src/synth.c"><img alt="Formant synthesis" src="https://img.shields.io/badge/synthesis-formant-981b2a?style=for-the-badge"></a>
  <a href="src/tts.c"><img alt="No heap allocation in the core" src="https://img.shields.io/badge/core-no_heap-477a64?style=for-the-badge"></a>
</p>

Small English text-to-speech engine in C99. Combines CMUdict pronunciations,
NRL letter-to-sound rules, prosody and Klatt/DECtalk-inspired formant synthesis.
No neural models or downloads.

**[Listen to smosen · WAV](assets/audio/smosen.wav?raw=true)**

> This is smosen, a small text to speech engine. It creates a voice using speech
> rules and formant synthesis. Four controls let you adjust pitch, speed, mouth,
> and throat. No neural models or internet connection are needed.

```sh
make wav  # writes build/demo.wav
make wav CONTROLS="--pitch 185 --speed 100"
make check
```

Optional desktop UI in `ui/ui.c` (raylib 5.5+ and pkg-config):

```sh
make ui
./build/smosen-ui
```

Edit or paste text, adjust the four sliders, and press Play. Ctrl/Cmd + Enter
plays; Esc stops. During playback, releasing a slider restarts the sentence
with the new voice. The full-window red background follows speech energy. Reset voice restores
the defaults. `make check-ui` tests editing; all C/C++ tests use `tests/test.h`.

Four controls: **Pitch** (100–300 Hz), **Speed** (75–150%), **Mouth**
(F1, 85–115%) and **Throat** (F2, 85–115%). Defaults: 185/100/100/100.
Output is mono PCM16 at 22.05 kHz; playback volume belongs to the player.

Embed the seven engine sources listed in [Makefile](Makefile) and include
[src/tts.h](src/tts.h). C++ callers link against the C-compiled engine.
Input is ASCII English; expand numbers and abbreviations first.

The allocation-free core can be ported to capable **32-bit microcontrollers**.
The default build measures ~17 KiB of synth state, up to ~45 KiB of call-stack
space and a ~439 KiB dictionary, plus caller-owned PCM storage. These are
host measurements, not a board benchmark. Smaller `SYNTH_MAX_SEQ` reduces phrase
capacity and RAM use; floating-point/libm support and target timing need checking.

Build: C99 compiler and Make. `main.c` builds `build/smosen`, which writes WAV
to stdout (`--raw` for PCM16). Engine: `src/`; tests: `tests/`. Development:
`make check-cpp`, `make check-sanitize`, `make check-release`,
`make check-format check-clangd`. The 16/48 kHz voices remain tonally uncalibrated.
CMUdict-derived data retains its [license](CMUDICT-LICENSE).
