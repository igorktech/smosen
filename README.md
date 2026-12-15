<p align="center">
  <img src="assets/logo-readme.png" alt="smosen" width="480">
</p>

<p align="center">
  <a href="src/tts.h"><img alt="C99" src="https://img.shields.io/badge/C-C99-242424?style=for-the-badge&logo=c&logoColor=white"></a>
  <a href="src/synth.c"><img alt="Formant synthesis" src="https://img.shields.io/badge/synthesis-formant-981b2a?style=for-the-badge"></a>
  <a href="src/tts.c"><img alt="No heap allocation in the core" src="https://img.shields.io/badge/core-no_heap-477a64?style=for-the-badge"></a>
</p>

Smosen is a small English text-to-speech engine written in C99. It uses
CMUdict pronunciations, letter-to-sound rules, phrase intonation and a
Klatt-style formant synthesizer. The engine runs offline and needs only
the C math library.

[Listen to Smosen](assets/audio/smosen.wav?raw=true)

## Build and speak

Use a C99 compiler and Make.

```sh
make
./build/smosen --version
./build/smosen "A warm wind stirred the trees." > speech.wav
./build/smosen --pitch 195 --speed 110 "Can you hear the owls?" > question.wav
```

The CLI writes 22,050 Hz mono WAV to standard output and phoneme labels
to standard error. Use `--raw` for little-endian signed 16-bit PCM.
Run `make wav` to recreate the demo in `build/demo.wav`.

| Control | Default | Range | Effect |
| --- | ---: | ---: | --- |
| `--pitch` | 185 Hz | 100–300 Hz | Sets the base pitch |
| `--speed` | 100% | 75–150% | Adjusts speaking rate |
| `--mouth` | 100% | 85–115% | Scales the first formant, F1 |
| `--throat` | 100% | 85–115% | Scales the second formant, F2 |

The CLI, desktop app and C API use the same default voice. Adjust volume
in your audio player.

### Desktop app

The optional app requires raylib 5.5 or later and pkg-config.

```sh
make ui
./build/smosen-ui
```

Type or paste English text. Press **Play** or Ctrl/Cmd + Enter to speak
and Esc to stop. Adjusting a slider during playback restarts the text.
**Reset voice** restores the four defaults.

### Text and pronunciation

The text parser accepts ASCII English and curly apostrophes inside words.
It reads integers from 0 to 99 and spells out longer digit strings and
leading zeros. Expand currency, decimals, abbreviations and complex
numbers before passing them to the engine.

In mixed-case text, use capitals for emphasis, as in “We KNOW the way
home.” Some pronunciations depend on surrounding words. For precise
control, use phoneme events and mark a vowel with `TUNE_FOCUS`. Keep the
boundary tone on the pause. The last marked vowel in each phrase wins.

## Embed the engine

Compile the seven sources in the [Makefile](Makefile) and include
[tts.h](src/tts.h). Link with `-lm`. C++ callers can link against
the C-compiled engine.

**Upgrading to 0.4.0** — Recompile C and C++ callers because the size of
`struct synth` changed. The C API now defaults to 185 Hz. Set the pitch
explicitly to retain the previous 200 Hz setting.

```c
#include "tts.h"

static struct synth speaker;
static int16_t pcm[5 * SYNTH_SAMPLE_RATE];

int main(void)
{
    const char *text = "We sat by the lake.";
    int capacity = sizeof pcm / sizeof pcm[0];
    int n = tts_measure(text, NULL);
    if (n < 0 || n > capacity)
        return 1;
    return tts_speak(&speaker, text, NULL, pcm, capacity) == n ? 0 : 1;
}
```

For repeated speech, call `tts_voice_from_controls`, then `synth_init`
once and `tts_render` for each text. A callback can report phoneme start
and end positions in samples. Each synth owns its state and the caller
supplies the audio buffer. The engine performs no heap allocation.

Keep the sample rate and capacity macros identical across all translation
units. On an arm64 Mac the default synth occupies
13,384 bytes, plus the dictionary, stack and caller-owned audio. For
smaller targets, limit the phrase length and cascade size.

```sh
make BUILD=build/compact CPPFLAGS="-DSYNTH_MAX_SEQ=128 -DSYNTH_NCAS=12"
```

## Development

[Text processing](src/text.c) selects pronunciations. The [planner](src/synth_plan.c)
chooses allophones, timing and pitch targets. The [renderer](src/synth.c)
uses articulatory features and the current acoustic state to drive the
cascade and parallel filters.

| Command | Purpose |
| --- | --- |
| `make check` | Test the CLI, API, planner, controls, timing and acoustics |
| `make check-release` | Run the suite at 10, 16, 22.05 and 48 kHz |
| `make check-cpp check-ui` | Check C++ integration and desktop editing |
| `make check-sanitize` | Run the C suite with sanitizers |
| `make check-format check-clangd` | Check formatting and editor diagnostics |
| `make clean` | Remove the selected build directory |

The voice is tuned for 22.05 kHz. Other sample rates can sound different.
Some consonants can sound sharp in connected speech.

CMUdict-derived data retains its [license](CMUDICT-LICENSE).
