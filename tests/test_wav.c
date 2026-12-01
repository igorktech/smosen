#include "../src/synth.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t u32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    FILE *wav = fopen(argv[1], "rb"), *raw = fopen(argv[2], "rb");
    assert(wav && raw);
    unsigned char header[44];
    assert(fread(header, 1, sizeof header, wav) == sizeof header);
    assert(!memcmp(header, "RIFF", 4) && !memcmp(header + 8, "WAVEfmt ", 8));
    assert(u32(header + 16) == 16 && u32(header + 20) == 0x00010001);
    assert(u32(header + 24) == SYNTH_SAMPLE_RATE);
    assert(u32(header + 28) == SYNTH_SAMPLE_RATE * 2);
    assert(u32(header + 32) == 0x00100002);
    assert(!memcmp(header + 36, "data", 4));
    uint32_t count = 0;
    int a, b;
    do {
        a = fgetc(wav);
        b = fgetc(raw);
        assert(a == b);
        if (a != EOF)
            count++;
    } while (a != EOF);
    assert(!ferror(wav) && !ferror(raw));
    assert(count % 2 == 0 && u32(header + 40) == count);
    assert(u32(header + 4) == count + 36);
    assert(!fclose(wav) && !fclose(raw));
    puts("WAV header and PCM payload passed");
}
