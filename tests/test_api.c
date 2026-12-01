#include "../src/tts.h"
#include "test.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct synth s, before;

struct capture {
    struct event ev[128];
    int t0[128], t1[128], n, base, failed;
    const struct event *phrase;
};
static void capture_event(const struct event *ev, int t0, int t1, void *user)
{
    struct capture *c = user;
    if (c->n >= 128) {
        c->failed = 1;
        return;
    }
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
static int test_reusable_renderer(void)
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
        TEST_ASSERT_TRUE(count > 0 && events > 0);
        int16_t *x = malloc((size_t)count * sizeof *x);
        int16_t *y = malloc((size_t)count * sizeof *y);
        TEST_ASSERT_TRUE(x && y);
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
            TEST_ASSERT_TRUE(next);
            want.phrase = ev;
            want.base +=
                synth_speak(&a, ev, n, x + want.base, count - want.base);
        }
        TEST_ASSERT_TRUE(want.base == count && want.n == events);
        float calibration[6][64];
        memcpy(calibration, b.par_ref_lut, sizeof calibration);
        for (int pass = 0; pass < 4; pass++) {
            got.n = 0;
            int cap = pass == 2 ? 1 : count;
            TEST_ASSERT_TRUE(tts_render(&b, text, pass == 3 ? NULL : y, cap,
                                        capture_event, &got) == count);
            TEST_ASSERT_TRUE(got.n == want.n);
            for (int i = 0; i < events; i++) {
                TEST_ASSERT_TRUE(got.ev[i].ph == want.ev[i].ph);
                TEST_ASSERT_TRUE(got.ev[i].stress == want.ev[i].stress);
                TEST_ASSERT_TRUE(got.ev[i].word_start == want.ev[i].word_start);
                TEST_ASSERT_TRUE(got.ev[i].tune == want.ev[i].tune);
                TEST_ASSERT_TRUE(got.t0[i] == want.t0[i] &&
                                 got.t1[i] == want.t1[i]);
            }
            if (pass != 3)
                TEST_ASSERT_TRUE(memcmp(x, y, (size_t)cap * sizeof *x) == 0);
            TEST_ASSERT_TRUE(
                memcmp(calibration, b.par_ref_lut, sizeof calibration) == 0);
            TEST_ASSERT_TRUE(!b.on_phone && !b.on_phone_user);
        }
        b.on_phone = capture_phone;
        b.on_phone_user = &want;
        struct synth saved = b;
        int16_t guard = 1234;
        int called = got.n;
        char invalid[80] = "Hello. ";
        memset(invalid + 7, 'a', 64);
        invalid[71] = 0;
        TEST_ASSERT_TRUE(
            tts_render(&b, invalid, &guard, 1, capture_event, &got) == -1);
        TEST_ASSERT_TRUE(tts_render(&b, NULL, &guard, 1, capture_event, &got) ==
                         -1);
        TEST_ASSERT_TRUE(
            tts_render(&b, text, &guard, -1, capture_event, &got) == -1);
        TEST_ASSERT_TRUE(tts_render(NULL, text, &guard, 1, NULL, NULL) == -1);
        TEST_ASSERT_TRUE(memcmp(&b, &saved, sizeof b) == 0 && guard == 1234 &&
                         got.n == called);
        TEST_ASSERT_TRUE(tts_measure_events(invalid, &v, &events) == -1 &&
                         events == want.n);
        TEST_ASSERT_TRUE(tts_render(&b, "", NULL, 0, capture_event, &got) == 0);
        TEST_ASSERT_TRUE(!b.on_phone && !b.on_phone_user && got.n == called);
        TEST_ASSERT_TRUE(tts_measure_events("", &v, &events) == 0 &&
                         events == 0);
        TEST_ASSERT_TRUE(!want.failed && !got.failed);
        free(x);
        free(y);
    }
    return 0;
}

static int test_api(void)
{
    const char *text = "Raking chiming. Don't stop, Nina!";
    struct event ev[128];
    int n = text_to_phonemes(text, ev, 128), k;
    TEST_ASSERT_TRUE(n > 0 && n < 128);
    TEST_ASSERT_TRUE(text_to_phonemes(text, NULL, 0) == n);
    TEST_ASSERT_TRUE(text_to_phonemes(NULL, ev, 128) == -1);
    TEST_ASSERT_TRUE(text_to_phonemes(text, NULL, 1) == -1);
    TEST_ASSERT_TRUE(text_to_phonemes(text, ev, -1) == -1);
    TEST_ASSERT_TRUE(text_phrase(text, NULL, 0, &k) && k > 0);
    TEST_ASSERT_TRUE(!text_phrase(text, ev, 128, NULL));
    TEST_ASSERT_TRUE(!text_phrase(NULL, ev, 128, &k) && k == -1);
    TEST_ASSERT_TRUE(!text_phrase(text, NULL, 1, &k) && k == -1);
    TEST_ASSERT_TRUE(!text_phrase(text, ev, -1, &k) && k == -1);
    TEST_ASSERT_TRUE(text_to_phonemes("", NULL, 0) == 0);
    char word[65];
    memset(word, 'a', 64);
    word[64] = 0;
    TEST_ASSERT_TRUE(text_to_phonemes(word, ev, 128) == -1);
    word[63] = 0;
    TEST_ASSERT_TRUE(text_to_phonemes(word, NULL, 0) > 0);

    synth_init(&s, NULL);
    before = s;
    int16_t guard[3] = {1234, 1234, 1234};
    TEST_ASSERT_TRUE(tts_measure(NULL, NULL) == -1);
    TEST_ASSERT_TRUE(tts_speak(NULL, text, NULL, guard, 3) == -1);
    TEST_ASSERT_TRUE(tts_speak(&s, NULL, NULL, guard, 3) == -1);
    TEST_ASSERT_TRUE(tts_speak(&s, text, NULL, guard, -1) == -1);
    TEST_ASSERT_TRUE(memcmp(&s, &before, sizeof s) == 0 && guard[0] == 1234);

    char too_long[TTS_MAX_SEQ * 2 + 32];
    strcpy(too_long, "Hello. ");
    for (int i = 0; i < TTS_MAX_SEQ + 1; i++)
        strcat(too_long, "a ");
    TEST_ASSERT_TRUE(tts_measure(too_long, NULL) == -1);
    TEST_ASSERT_TRUE(tts_speak(&s, too_long, NULL, guard, 3) == -1);
    TEST_ASSERT_TRUE(memcmp(&s, &before, sizeof s) == 0 && guard[0] == 1234);
    memset(word, 'a', 64);
    TEST_ASSERT_TRUE(tts_speak(&s, word, NULL, guard, 3) == -1);
    TEST_ASSERT_TRUE(memcmp(&s, &before, sizeof s) == 0 && guard[0] == 1234);

    int count = tts_measure(text, NULL);
    int16_t *full = malloc((size_t)count * sizeof *full);
    TEST_ASSERT_TRUE(full && count > 0);
    TEST_ASSERT_TRUE(tts_speak(&s, text, NULL, full, count) == count);
    TEST_ASSERT_TRUE(tts_speak(&s, text, &s.v, &guard[1], 1) == count);
    TEST_ASSERT_TRUE(guard[0] == 1234 && guard[2] == 1234 &&
                     guard[1] == full[0]);
    TEST_ASSERT_TRUE(tts_speak(&s, text, NULL, NULL, 0) == count);
    TEST_ASSERT_TRUE(tts_measure("", NULL) == 0);
    TEST_ASSERT_TRUE(tts_speak(&s, "", NULL, NULL, 0) == 0);
    free(full);

    TEST_VERIFY(test_reusable_renderer);
    puts("public API checks passed (including reusable text/event rendering)");
    return 0;
}

int main(void)
{
    TEST_VERIFY(test_api);
    printf("%d tests passed\n", tests_run);
    return tests_failed != 0;
}
