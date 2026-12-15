#include "src/tts.h"
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static struct synth synth;

static void label_event(const struct event *ev, int t0, int t1, void *user)
{
    (void)t0;
    (void)t1;
    (void)user;
    fprintf(stderr, "%s ", phoneme_label(ev->ph, ev->stress));
}

static void put_u16(FILE *out, uint16_t value)
{
    fputc(value & 255, out);
    fputc(value >> 8, out);
}

static void put_u32(FILE *out, uint32_t value)
{
    put_u16(out, (uint16_t)value);
    put_u16(out, (uint16_t)(value >> 16));
}

static int write_audio(const int16_t *pcm, int count, int raw)
{
    if (!raw) {
        uint32_t bytes = (uint32_t)count * 2;
        fwrite("RIFF", 1, 4, stdout);
        put_u32(stdout, 36 + bytes);
        fwrite("WAVEfmt ", 1, 8, stdout);
        put_u32(stdout, 16);
        put_u16(stdout, 1);
        put_u16(stdout, 1);
        put_u32(stdout, SYNTH_SAMPLE_RATE);
        put_u32(stdout, SYNTH_SAMPLE_RATE * 2);
        put_u16(stdout, 2);
        put_u16(stdout, 16);
        fwrite("data", 1, 4, stdout);
        put_u32(stdout, bytes);
    }
    unsigned char block[4096];
    for (int offset = 0; offset < count;) {
        int frames = count - offset;
        if (frames > (int)sizeof block / 2)
            frames = sizeof block / 2;
        for (int i = 0; i < frames; i++) {
            uint16_t sample = (uint16_t)pcm[offset + i];
            block[2 * i] = (unsigned char)sample;
            block[2 * i + 1] = (unsigned char)(sample >> 8);
        }
        if (fwrite(block, 2, (size_t)frames, stdout) != (size_t)frames)
            return 0;
        offset += frames;
    }
    return !ferror(stdout) && fflush(stdout) == 0;
}

int main(int argc, char **argv)
{
    char text[1024] =
        "This is smosen, a small text to speech engine. It creates a voice "
        "using speech rules and formant synthesis. Four controls let you "
        "adjust pitch, speed, mouth, and throat. No neural models or internet "
        "connection are needed.";
    int16_t *buf;
    int i, n, first = 1, raw = 0;
    struct tts_controls controls;
    struct voice voice;
    tts_default_controls(&controls);
    while (first < argc && !strncmp(argv[first], "--", 2)) {
        const char *option = argv[first++];
        if (!strcmp(option, "--"))
            break;
        if (!strcmp(option, "--raw")) {
            raw = 1;
            continue;
        }
        if (!strcmp(option, "--version")) {
            puts("Smosen " SYNTH_VERSION);
            return 0;
        }
        if (!strcmp(option, "--help")) {
            fprintf(
                stderr,
                "usage: smosen [--raw] [--pitch 100..300] [--speed 75..150] "
                "[--mouth 85..115] [--throat 85..115] [--] text...\n"
                "       smosen --version\n"
                "Defaults: %d Hz, rate 100%%, Mouth/Throat 100%%. "
                "Volume is a playback setting. Output: WAV; --raw emits "
                "little-endian PCM16.\n",
                SYNTH_DEFAULT_PITCH);
            return 0;
        }
        int *value, lo, hi;
        if (!strcmp(option, "--pitch")) {
            value = &controls.pitch;
            lo = 100;
            hi = 300;
        } else if (!strcmp(option, "--speed")) {
            value = &controls.speed;
            lo = 75;
            hi = 150;
        } else if (!strcmp(option, "--mouth")) {
            value = &controls.mouth;
            lo = 85;
            hi = 115;
        } else if (!strcmp(option, "--throat")) {
            value = &controls.throat;
            lo = 85;
            hi = 115;
        } else {
            fprintf(stderr, "unknown option: %s\n", option);
            return 2;
        }
        if (first == argc) {
            fprintf(stderr, "missing value for %s\n", option);
            return 2;
        }
        char *end;
        errno = 0;
        long number = strtol(argv[first], &end, 10);
        if (errno || end == argv[first] || *end || number < lo || number > hi) {
            fprintf(stderr, "%s must be %d..%d\n", option, lo, hi);
            return 2;
        }
        *value = (int)number;
        first++;
    }
    tts_voice_from_controls(&voice, &controls);

    if (argc > first) {
        text[0] = '\0';
        for (i = first; i < argc; i++) {
            if (strlen(argv[i]) + 1 + (i > first) >
                sizeof text - strlen(text)) {
                fprintf(stderr, "text exceeds the CLI's %zu-byte buffer\n",
                        sizeof text);
                return 2;
            }
            if (i > first)
                strcat(text, " ");
            strcat(text, argv[i]);
        }
    }
    n = tts_measure(text, &voice);
    if (n < 0) {
        fprintf(stderr, "invalid text or a phrase exceeds %d phonemes\n",
                TTS_MAX_SEQ);
        return 1;
    }
    if ((uint64_t)n * 2 + 36 > UINT32_MAX) {
        fprintf(stderr, "audio exceeds WAV size limit\n");
        return 1;
    }
    if ((buf = malloc((size_t)n * sizeof *buf + 1)) == 0)
        return 1;
    synth_init(&synth, &voice);
    if (tts_render(&synth, text, buf, n, label_event, NULL) != n) {
        free(buf);
        return 1;
    }
    fprintf(stderr, "\n");
    int written = write_audio(buf, n, raw);
    free(buf);
    return written ? 0 : 1;
}
