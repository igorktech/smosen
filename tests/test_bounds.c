#include "../src/synth.h"
#include "../src/text.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void mark(int i, int start, int end, void *user)
{
    (void)i;
    (void)start;
    (void)end;
    (*(int *)user)++;
}

int main(void)
{
    static const char *words[] = {"RAKING", "CHIMING", "RAKING CHIMING.",
                                  "Don't stop. Why?"};
    struct event ev[64];
    for (unsigned w = 0; w < sizeof words / sizeof *words; w++) {
        int n = text_to_phonemes(words[w], ev, 64);
        assert(n > 0 && n <= 64);
        for (int cap = 0; cap <= n; cap++) {

            struct event *out = malloc((size_t)(cap ? cap : 1) * sizeof *out);
            assert(out);
            assert(text_to_phonemes(words[w], out, cap) == n);
            for (int i = 0; i < cap; i++) {
                assert(out[i].ph == ev[i].ph);
                assert(out[i].stress == ev[i].stress);
                assert(out[i].word_start == ev[i].word_start);
                assert(out[i].tune == ev[i].tune);
            }
            free(out);
        }
    }

    static struct synth s, before;
    struct voice v;
    synth_default_voice(&v);
    for (int throat = 50; throat <= 185; throat++) {
        v.throat = throat;
        synth_init(&s, &v);
        assert(s.ncas >= 4 && s.ncas <= SYNTH_NCAS);
        for (int i = 0; i < 6; i++)
            assert(s.rpar[i].a == 0 && s.rpar[i].b == 0 && s.rpar[i].c == 0);
    }

    synth_init(&s, NULL);
    int calls = 0;
    s.on_phone = mark;
    s.on_phone_user = &calls;
    memcpy(&before, &s, sizeof s);
    int16_t out = 1234;
    const int invalid[] = {-1, PH_COUNT, 999};
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; i++) {
        ev[0].ph = (Phoneme)invalid[i];
        assert(synth_measure(NULL, ev, 1) == -1);
        assert(synth_speak(&s, ev, 1, &out, 1) == -1);
        assert(memcmp(&s, &before, sizeof s) == 0);
        assert(out == 1234 && calls == 0);
    }
    assert(synth_measure(NULL, NULL, 1) == -1);
    assert(synth_measure(NULL, ev, -1) == -1);
    assert(synth_speak(&s, NULL, 1, &out, 1) == -1);
    assert(synth_speak(&s, ev, -1, &out, 1) == -1);
    assert(synth_measure(NULL, NULL, 0) == 0);
    assert(synth_speak(&s, NULL, 0, NULL, 0) == 0);

    int n = text_to_phonemes("Hello, world.", ev, 64);
    int size = synth_measure(NULL, ev, n);
    assert(synth_speak(&s, ev, n, &out, -1) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0);
    int16_t guarded[3] = {1234, 1234, 1234};
    assert(synth_speak(&s, ev, n, &guarded[1], 1) == size);
    assert(calls == n && guarded[0] == 1234 && guarded[2] == 1234);
    printf("bounds checks passed (cascade capacity %d)\n", SYNTH_NCAS);
    return 0;
}
