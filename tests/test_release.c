#include "../src/synth_plan.c"
#include "../src/synth.c"
#include "../src/tts.h"
#include "test.h"
#include <fenv.h>
#include <stdio.h>
#include <stdlib.h>

static struct synth syn;
static int calls, callback_failed;
static void mark(int i, int a, int b, void *user)
{
    const struct utt *u = user;
    if (i < 0 || i >= SYNTH_MAX_SEQ || i != calls++ || a != u->offset[i] ||
        b != u->offset[i + 1] || b <= a) {
        callback_failed = 1;
        return;
    }
}

static int verify(const struct event *ev, int n, int speed, int source)
{
    struct utt u;
    struct voice v;
    SegPros pr[SYNTH_MAX_SEQ];
    synth_default_voice(&v);
    v.speed = speed;
    v.source = source;
    int count = synth_plan_utterance(&v, ev, n, &u, pr);
    TEST_ASSERT_TRUE(count > 0 && count == synth_measure(&v, ev, n));
    int16_t *a = malloc(((size_t)count + 2) * sizeof *a);
    int16_t *b = malloc(((size_t)count + 2) * sizeof *b);
    TEST_ASSERT_TRUE(a && b);
    a[0] = a[count + 1] = 12345;
    synth_init(&syn, &v);
    syn.on_phone = mark;
    syn.on_phone_user = &u;
    calls = callback_failed = 0;
    feclearexcept(FE_ALL_EXCEPT);
    TEST_ASSERT_TRUE(synth_speak(&syn, ev, n, a + 1, count) == count);
    TEST_ASSERT_TRUE(!callback_failed && calls == n && a[0] == 12345 &&
                     a[count + 1] == 12345);
    TEST_ASSERT_TRUE(!fetestexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW));
    synth_reset(&syn);
    TEST_ASSERT_TRUE(synth_speak(&syn, ev, n, b + 1, count) == count);
    TEST_ASSERT_TRUE(!memcmp(a + 1, b + 1, count * sizeof *a));

    synth_reset(&syn);
    b[2] = 23456;
    TEST_ASSERT_TRUE(synth_speak(&syn, ev, n, b + 1, 1) == count &&
                     b[2] == 23456);
    TEST_ASSERT_TRUE(b[1] == a[1]);
    free(a);
    free(b);
    return 0;
}

static int short_liquid(void)
{
    struct event ev[] = {{PH_AE, 1, 1, 0}, {PH_T, 0, 0, 0}, {PH_L, 0, 0, 0},
                         {PH_AH, 0, 0, 0}, {PH_S, 0, 0, 0}, {PH_SIL, 0, 0, 0}};
    struct voice v;
    struct utt u;
    SegPros pr[6];
    synth_default_voice(&v);
    int count = synth_plan_utterance(&v, ev, 6, &u, pr);
    synth_init(&syn, &v);
    SegRun release = {0}, r;
    int burst_start = 0, liquid_prefix = 0, vowel_prefix = 0;
    for (int i = 0; i < 6; i++) {
        synth_plan_segment(&u, i, &r);
        render_phoneme(&syn, &r, pr + i, r.stress, &release);
        TEST_ASSERT_TRUE(syn.out_len == u.offset[i + 1]);
        if (i == 1) {
            burst_start = syn.out_len;
            TEST_ASSERT_TRUE(release.done < release.total_dur);
        }
        if (i == 2) {
            liquid_prefix = r.voice_start;
            TEST_ASSERT_TRUE(liquid_prefix > 0 && liquid_prefix < r.render_dur);
            TEST_ASSERT_TRUE(r.render_dur - liquid_prefix >= r.render_dur / 2);
            TEST_ASSERT_TRUE(release.done == release.total_dur);

            TEST_ASSERT_TRUE(syn.curr_F[1] < 1500.0f * r.ts[1]);
        }
        if (i == 3) {
            vowel_prefix = r.voice_start;
            TEST_ASSERT_TRUE(vowel_prefix == 0);
            TEST_ASSERT_TRUE(release.done == release.total_dur);
        }
    }
    TEST_ASSERT_TRUE(syn.out_len == count && burst_start == u.offset[2]);
    double release_ms = (liquid_prefix + vowel_prefix) * 1000.0 / SYNTH_SR;
    TEST_ASSERT_TRUE(fabs(release_ms - 13.0) <= 1000.0 / SYNTH_SR);
    printf("ATLAS: %.3f ms L + %.3f ms vowel carry %.3f ms release; no extra "
           "interval\n",
           liquid_prefix * 1000.0 / SYNTH_SR, vowel_prefix * 1000.0 / SYNTH_SR,
           release_ms);
    return 0;
}

static int closure_budget(void)
{
    struct event ev[] = {{PH_K, 0, 1, 0},
                         {PH_L, 0, 0, 0},
                         {PH_AA, 1, 0, 0},
                         {PH_K, 0, 0, 0},
                         {PH_SIL, 0, 0, 0}};
    struct utt u;
    struct voice v;
    SegPros pr[5];
    synth_default_voice(&v);
    synth_plan_utterance(&v, ev, 5, &u, pr);
    /* K closure: 60 + (80-60)*.7 = 74 ms, rounded to 75 ms. */
    TEST_ASSERT_TRUE(pr[0].dur == 75 && pr[1].dur == 95);
    TEST_ASSERT_TRUE(u.offset[1] ==
                     (int)(75 * v.speed / 100.0f * SYNTH_SR / 1000));
    SegRun r;
    synth_plan_segment(&u, 0, &r);
    TEST_ASSERT_TRUE(r.release_next && r.release_room > 0);
    synth_plan_segment(&u, 3, &r);
    TEST_ASSERT_TRUE(!r.release_next);
    return 0;
}

static int test_vowel_room(void)
{
    const char *cases[] = {"make a wish", "check it out", "kitchen",
                           "computer",    "a cup of tea", "play",
                           "tree",        "school",       "pick a card",
                           "prepare",     "cry",          "clay"};
    const int speeds[] = {75, 100, 150};
    for (int source = 0; source < 2; ++source)
        for (int j = 0; j < 3; ++j)
            for (size_t t = 0; t < sizeof cases / sizeof cases[0]; ++t) {
                struct tts_controls controls;
                struct voice v;
                struct utt u;
                struct event ev[64];
                SegPros pr[64];
                SegRun r, carry = {0};
                tts_default_controls(&controls);
                controls.speed = speeds[j];
                tts_voice_from_controls(&v, &controls);
                v.source = source;
                synth_init(&syn, &v);
                int n = text_to_phonemes(cases[t], ev, 64);
                TEST_ASSERT_TRUE(n > 0 && n <= 64);
                int size = synth_plan_utterance(&v, ev, n, &u, pr);
                TEST_ASSERT_TRUE(size > 0 && size == synth_measure(&v, ev, n));
                int16_t *audio = calloc((size_t)size, sizeof(*audio));
                TEST_ASSERT_TRUE(audio);
                syn.out = audio;
                syn.out_cap = size;
                for (int i = 0; i < n; ++i) {
                    synth_plan_segment(&u, i, &r);
                    render_phoneme(&syn, &r, pr + i, r.stress, &carry);
                    TEST_ASSERT_TRUE(syn.out_len == u.offset[i + 1]);
                    if ((id(r.k) == PH_L || id(r.k) == PH_R) && r.voice_start) {
                        int half = r.render_dur / 2;
                        int limit = 24 * SYNTH_SAMPLE_RATE / 1000;
                        TEST_ASSERT_TRUE(r.render_dur - r.voice_start >=
                                         (half < limit ? half : limit));
                        TEST_ASSERT_TRUE(carry.done == carry.total_dur);
                    }
                    if ((r.k->flags & F_VOWEL) && r.voice_start) {
                        int left = r.render_dur - r.voice_start;
                        TEST_ASSERT_TRUE(left >= r.render_dur / 3 &&
                                         left >= SYNTH_SAMPLE_RATE / 50);
                        int peak = 0;
                        for (int k = syn.out_len - left; k < syn.out_len; k++)
                            if (abs(audio[k]) > peak)
                                peak = abs(audio[k]);
                        TEST_ASSERT_TRUE(peak > 50);
                    }
                }
                free(audio);
            }
    return 0;
}

static int test_release(void)
{
    const char *texts[] = {
        "Sip. Zip. Cup. Soap. Stop. The bear will sleep.",
        "Butter, water, city, ladder. Can I get a little water?",
        "She made a better meal. Many sunny days.",
        "Feel the moon. A banana. Summer rain. Sing a little.",
        "A bear, a pear, a berry and a bell.",
        "A day, a goat, a moon. We know the way home.",
        "Sell the red cup. Sip or zip?",
        "The warm wind moved gently through the garden.",
        "Wind the clock.",
        "Please wind the clock. She winds her watch every morning.",
        "Say clay again.",
        "Say cry again.",
        "Say play again.",
        "Say pray again.",
        "Say tray again.",
        "Say atlas again.",
        "Say key again.",
        "Say paw again.",
        "Say tea again.",
        "The potato is ready.",
        "The potassium is dry.",
        "A quick cold clock.",
        "Night rate. Nitrate.",
        "A spot. This pot.",
        "We will leave early.",
        "The red light.",
        "The warm wind moved gently."};
    int speeds[] = {10, 70, 104, 167, 1000};
    int cases = 0;
    TEST_VERIFY(closure_budget);
    TEST_VERIFY(short_liquid);
    for (int s = 0; s < 2; s++)
        for (unsigned j = 0; j < sizeof speeds / sizeof *speeds; j++)
            for (unsigned i = 0; i < sizeof texts / sizeof *texts; i++) {
                struct event ev[SYNTH_MAX_SEQ];
                int n = text_to_phonemes(texts[i], ev, SYNTH_MAX_SEQ);
                TEST_ASSERT_TRUE(n > 0);
                TEST_ASSERT_TRUE(verify(ev, n, speeds[j], s) == 0);
                cases++;
            }
    printf("%d release/control renders passed at %d Hz\n", cases,
           SYNTH_SAMPLE_RATE);
    return 0;
}

int main(void)
{
    TEST_VERIFY(test_vowel_room);
    TEST_VERIFY(test_release);
    printf("%d tests passed\n", tests_run);
    return tests_failed != 0;
}
