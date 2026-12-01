#include "../src/synth_plan.c"
#include "../src/synth.c"
#include "../src/tts.h"
#include <assert.h>
#include <fenv.h>
#include <stdio.h>
#include <stdlib.h>

static struct synth syn;
static int starts[SYNTH_MAX_SEQ], ends[SYNTH_MAX_SEQ], calls;
static void mark(int i, int a, int b, void *user)
{
    const struct utt *u = user;
    assert(i == calls++ && a == u->offset[i] && b == u->offset[i + 1]);
    assert(b > a);
    starts[i] = a;
    ends[i] = b;
}

static void verify(const struct event *ev, int n, int speed, int source)
{
    struct utt u;
    struct voice v;
    SegPros pr[SYNTH_MAX_SEQ];
    synth_default_voice(&v);
    v.speed = speed;
    v.source = source;
    int count = synth_plan_utterance(&v, ev, n, &u, pr);
    assert(count > 0 && count == synth_measure(&v, ev, n));
    int16_t *a = malloc(((size_t)count + 2) * sizeof *a);
    int16_t *b = malloc(((size_t)count + 2) * sizeof *b);
    assert(a && b);
    a[0] = a[count + 1] = 12345;
    synth_init(&syn, &v);
    syn.on_phone = mark;
    syn.on_phone_user = &u;
    calls = 0;
    feclearexcept(FE_ALL_EXCEPT);
    assert(synth_speak(&syn, ev, n, a + 1, count) == count);
    assert(calls == n && a[0] == 12345 && a[count + 1] == 12345);
    assert(!fetestexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW));
    synth_reset(&syn);
    assert(synth_speak(&syn, ev, n, b + 1, count) == count);
    assert(!memcmp(a + 1, b + 1, count * sizeof *a));

    synth_reset(&syn);
    b[2] = 23456;
    assert(synth_speak(&syn, ev, n, b + 1, 1) == count && b[2] == 23456);
    assert(b[1] == a[1]);
    free(a);
    free(b);
}

static void short_liquid(void)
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
        assert(syn.out_len == u.offset[i + 1]);
        if (i == 1) {
            burst_start = syn.out_len;
            assert(release.done < release.total_dur);
        }
        if (i == 2) {
            liquid_prefix = r.voice_start;
            assert(liquid_prefix == u.offset[3] - u.offset[2]);
            assert(release.done < release.total_dur);

            assert(syn.curr_F[1] < 1500.0f * r.ts[1]);
        }
        if (i == 3) {
            vowel_prefix = r.voice_start;
            assert(vowel_prefix > 0 && vowel_prefix < r.render_dur);
            assert(release.done == release.total_dur);
        }
    }
    assert(syn.out_len == count && burst_start == u.offset[2]);
    double release_ms = (liquid_prefix + vowel_prefix) * 1000.0 / SYNTH_SR;
    assert(fabs(release_ms - 56.0) <= 1000.0 / SYNTH_SR);
    printf("ATLAS: %.3f ms L + %.3f ms vowel carry %.3f ms release; no extra "
           "interval\n",
           liquid_prefix * 1000.0 / SYNTH_SR, vowel_prefix * 1000.0 / SYNTH_SR,
           release_ms);
}

static void closure_budget(void)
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
    assert(pr[0].dur == 75 && pr[1].dur == 95);
    assert(u.offset[1] == (int)(75 * v.speed / 100.0f * SYNTH_SR / 1000));
    SegRun r;
    synth_plan_segment(&u, 0, &r);
    assert(r.release_next && r.release_room > 0);
    synth_plan_segment(&u, 3, &r);
    assert(!r.release_next);
}

int main(void)
{
    const char *texts[] = {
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
    closure_budget();
    short_liquid();
    for (int s = 0; s < 2; s++)
        for (unsigned j = 0; j < sizeof speeds / sizeof *speeds; j++)
            for (unsigned i = 0; i < sizeof texts / sizeof *texts; i++) {
                struct event ev[SYNTH_MAX_SEQ];
                int n = text_to_phonemes(texts[i], ev, SYNTH_MAX_SEQ);
                assert(n > 0);
                verify(ev, n, speeds[j], s);
                cases++;
            }
    printf("%d release/control renders passed at %d Hz\n", cases,
           SYNTH_SAMPLE_RATE);
    return 0;
}
