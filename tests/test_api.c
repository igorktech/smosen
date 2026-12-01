#include "../src/tts.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct synth s, before;

struct capture {
    struct event ev[128];
    int t0[128], t1[128], n, base;
    const struct event *phrase;
};
static void capture_event(const struct event *ev, int t0, int t1, void *user)
{
    struct capture *c = user;
    assert(c->n < 128);
    int i = c->n++;
    c->ev[i] = *ev;
    c->t0[i] = t0;
    c->t1[i] = t1;
}
static void capture_phone(int i, int t0, int t1, void *user)
{
    struct capture *c = user;
    capture_event(c->phrase + i, c->base + t0, c->base + t1, c);
}
static void test_reusable_renderer(void)
{
    const char *text = "Tell me more. Nina, why?";
    struct voice v;
    struct synth a, b;
    synth_default_voice(&v);
    for (int source = 0; source < 2; source++) {
        v.source = source;
        v.pitch = 185;
        v.throat = 92;
        int events = -99, count = tts_measure_events(text, &v, &events);
        assert(count > 0 && events > 0);
        int16_t *x = malloc((size_t)count * sizeof *x);
        int16_t *y = malloc((size_t)count * sizeof *y);
        assert(x && y);
        struct capture want = {0}, got = {0};
        struct event ev[TTS_MAX_SEQ];
        int n;
        synth_init(&a, &v);
        synth_init(&b, &v);
        a.on_phone = capture_phone;
        a.on_phone_user = &want;
        const char *next = text;
        while (*next) {
            next = text_phrase(next, ev, TTS_MAX_SEQ, &n);
            assert(next);
            want.phrase = ev;
            want.base +=
                synth_speak(&a, ev, n, x + want.base, count - want.base);
        }
        assert(want.base == count && want.n == events);
        float calibration[6][64];
        memcpy(calibration, b.par_ref_lut, sizeof calibration);
        for (int pass = 0; pass < 4; pass++) {
            got.n = 0;
            int cap = pass == 2 ? 1 : count;
            assert(tts_render(&b, text, pass == 3 ? NULL : y, cap,
                              capture_event, &got) == count);
            assert(got.n == want.n);
            for (int i = 0; i < events; i++) {
                assert(got.ev[i].ph == want.ev[i].ph);
                assert(got.ev[i].stress == want.ev[i].stress);
                assert(got.ev[i].word_start == want.ev[i].word_start);
                assert(got.ev[i].tune == want.ev[i].tune);
                assert(got.t0[i] == want.t0[i] && got.t1[i] == want.t1[i]);
            }
            if (pass != 3)
                assert(memcmp(x, y, (size_t)cap * sizeof *x) == 0);
            assert(memcmp(calibration, b.par_ref_lut, sizeof calibration) == 0);
            assert(!b.on_phone && !b.on_phone_user);
        }
        b.on_phone = capture_phone;
        b.on_phone_user = &want;
        struct synth saved = b;
        int16_t guard = 1234;
        int called = got.n;
        char invalid[80] = "Hello. ";
        memset(invalid + 7, 'a', 64);
        invalid[71] = 0;
        assert(tts_render(&b, invalid, &guard, 1, capture_event, &got) == -1);
        assert(tts_render(&b, NULL, &guard, 1, capture_event, &got) == -1);
        assert(tts_render(&b, text, &guard, -1, capture_event, &got) == -1);
        assert(tts_render(NULL, text, &guard, 1, NULL, NULL) == -1);
        assert(memcmp(&b, &saved, sizeof b) == 0 && guard == 1234 &&
               got.n == called);
        assert(tts_measure_events(invalid, &v, &events) == -1 &&
               events == want.n);
        assert(tts_render(&b, "", NULL, 0, capture_event, &got) == 0);
        assert(!b.on_phone && !b.on_phone_user && got.n == called);
        assert(tts_measure_events("", &v, &events) == 0 && events == 0);
        free(x);
        free(y);
    }
}

int main(void)
{
    const char *text = "Raking chiming. Don't stop, Nina!";
    struct event ev[128];
    int n = text_to_phonemes(text, ev, 128), k;
    assert(n > 0 && n < 128);
    assert(text_to_phonemes(text, NULL, 0) == n);
    assert(text_to_phonemes(NULL, ev, 128) == -1);
    assert(text_to_phonemes(text, NULL, 1) == -1);
    assert(text_to_phonemes(text, ev, -1) == -1);
    assert(text_phrase(text, NULL, 0, &k) && k > 0);
    assert(!text_phrase(text, ev, 128, NULL));
    assert(!text_phrase(NULL, ev, 128, &k) && k == -1);
    assert(!text_phrase(text, NULL, 1, &k) && k == -1);
    assert(!text_phrase(text, ev, -1, &k) && k == -1);
    assert(text_to_phonemes("", NULL, 0) == 0);
    char word[65];
    memset(word, 'a', 64);
    word[64] = 0;
    assert(text_to_phonemes(word, ev, 128) == -1);
    word[63] = 0;
    assert(text_to_phonemes(word, NULL, 0) > 0);

    synth_init(&s, NULL);
    before = s;
    int16_t guard[3] = {1234, 1234, 1234};
    assert(tts_measure(NULL, NULL) == -1);
    assert(tts_speak(NULL, text, NULL, guard, 3) == -1);
    assert(tts_speak(&s, NULL, NULL, guard, 3) == -1);
    assert(tts_speak(&s, text, NULL, guard, -1) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0 && guard[0] == 1234);

    char too_long[TTS_MAX_SEQ * 2 + 32];
    strcpy(too_long, "Hello. ");
    for (int i = 0; i < TTS_MAX_SEQ + 1; i++)
        strcat(too_long, "a ");
    assert(tts_measure(too_long, NULL) == -1);
    assert(tts_speak(&s, too_long, NULL, guard, 3) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0 && guard[0] == 1234);
    memset(word, 'a', 64);
    assert(tts_speak(&s, word, NULL, guard, 3) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0 && guard[0] == 1234);

    int count = tts_measure(text, NULL);
    int16_t *full = malloc((size_t)count * sizeof *full);
    assert(full && count > 0);
    assert(tts_speak(&s, text, NULL, full, count) == count);
    assert(tts_speak(&s, text, &s.v, &guard[1], 1) == count);
    assert(guard[0] == 1234 && guard[2] == 1234 && guard[1] == full[0]);
    assert(tts_speak(&s, text, NULL, NULL, 0) == count);
    assert(tts_measure("", NULL) == 0);
    assert(tts_speak(&s, "", NULL, NULL, 0) == 0);
    free(full);

    assert(tts_u8(INT_MIN) == 0 && tts_u8(INT_MAX) == 255);
    assert(tts_u8(-32768) == 0 && tts_u8(-32513) == 0);
    assert(tts_u8(-32512) == 1 && tts_u8(-1) == 127);
    assert(tts_u8(0) == 128 && tts_u8(255) == 128);
    assert(tts_u8(256) == 129 && tts_u8(32767) == 255);
    test_reusable_renderer();
    puts("public API checks passed (including reusable text/event rendering)");
    return 0;
}
