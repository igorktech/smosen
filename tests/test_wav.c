#include "../src/synth.h"
#include "test.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t u32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}

static int test_wav(int argc, char **argv)
{
    TEST_ASSERT_TRUE(argc == 3);
    FILE *wav = fopen(argv[1], "rb"), *raw = fopen(argv[2], "rb");
    TEST_ASSERT_TRUE(wav && raw);
    unsigned char header[44];
    TEST_ASSERT_TRUE(fread(header, 1, sizeof header, wav) == sizeof header);
    TEST_ASSERT_TRUE(!memcmp(header, "RIFF", 4) &&
                     !memcmp(header + 8, "WAVEfmt ", 8));
    TEST_ASSERT_TRUE(u32(header + 16) == 16 && u32(header + 20) == 0x00010001);
    TEST_ASSERT_TRUE(u32(header + 24) == SYNTH_SAMPLE_RATE);
    TEST_ASSERT_TRUE(u32(header + 28) == SYNTH_SAMPLE_RATE * 2);
    TEST_ASSERT_TRUE(u32(header + 32) == 0x00100002);
    TEST_ASSERT_TRUE(!memcmp(header + 36, "data", 4));
    uint32_t count = 0;
    int a, b;
    do {
        a = fgetc(wav);
        b = fgetc(raw);
        TEST_ASSERT_TRUE(a == b);
        if (a != EOF)
            count++;
    } while (a != EOF);
    TEST_ASSERT_TRUE(!ferror(wav) && !ferror(raw));
    TEST_ASSERT_TRUE(count % 2 == 0 && u32(header + 40) == count);
    TEST_ASSERT_TRUE(u32(header + 4) == count + 36);
    TEST_ASSERT_TRUE(!fclose(wav) && !fclose(raw));
    puts("WAV header and PCM payload passed");
    return 0;
}

int main(int argc, char **argv)
{
    tests_run++;
    tests_failed += test_wav(argc, argv);
    return tests_failed != 0;
}
