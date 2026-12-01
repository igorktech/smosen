#include "../src/synth_plan.c"
#include "../src/synth.c"
#include "../src/tts.h"
#include <assert.h>
#include <fenv.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

static struct synth s;

static void target(const struct tts_controls *c, float f[3])
{
    struct voice v;
    tts_voice_from_controls(&v, c);
    synth_init(&s, &v);
    SegRun r = {0};
    SegPros pr = {.dur = 300, .f0a = v.pitch, .f0b = v.pitch};
    r.k = &synth_phones[PH_AA];
    r.prev_index = r.next_index = r.sub_v1 = r.sub_v2 = -1;
    assert(phoneme_setup(&s, &r, &pr, PRIMARY));
    memcpy(f, s.curr_F, 3 * sizeof *f);
}

int main(void)
{
    struct tts_controls c;
    struct voice v, old;
    tts_default_controls(&c);
    tts_voice_from_controls(&v, &c);
    synth_default_voice(&old);
    old.pitch = 185;
    old.throat = 92;
    const char *text = "Hello. This is smosen. A cup of tea.";
    int n = tts_measure(text, &old);
    int16_t *a = malloc((size_t)n * sizeof *a),
            *b = malloc((size_t)n * sizeof *b);
    assert(a && b && n > 0 && n == tts_measure(text, &v));
    assert(tts_speak(&s, text, &old, a, n) == n);
    assert(tts_speak(&s, text, &v, b, n) == n);
    assert(!memcmp(a, b, (size_t)n * sizeof *a));
    free(a);
    free(b);

    float base[3], changed[3];
    target(&c, base);
    c.mouth = 110;
    target(&c, changed);
    assert(fabsf(changed[0] / base[0] - 1.1f) < 1e-6f);
    assert(changed[1] == base[1] && changed[2] == base[2]);
    c.mouth = 100;
    c.throat = 90;
    target(&c, changed);
    assert(fabsf(changed[1] / base[1] - .9f) < 1e-6f);
    assert(changed[0] == base[0] && changed[2] == base[2]);
    c = (struct tts_controls){INT_MAX, INT_MIN, INT_MAX, INT_MIN};
    tts_voice_from_controls(&v, &c);
    assert(v.pitch == 300 && v.speed == 139);
    assert(v.formant_scale[0] == 1.15f && v.formant_scale[1] == .85f);
    tts_voice_from_controls(&v, NULL);
    assert(v.pitch == 185 && v.speed == 104 && v.mouth == 100);
    tts_default_controls(&c);
    c.speed = 150;
    tts_voice_from_controls(&v, &c);
    assert(tts_measure(text, &v) < n);
    c.speed = 75;
    tts_voice_from_controls(&v, &c);
    assert(tts_measure(text, &v) > n);

    const char *texts[] = {"Cup.", "A cup of tea.", "Please play the piano.",
                           "She sees three soft feathers.",
                           "Why were many men away?"};
    int cases = 0;
    for (int mask = 0; mask < 16; mask++) {
        c = (struct tts_controls){mask & 1 ? 300 : 100, mask & 2 ? 150 : 75,
                                  mask & 4 ? 115 : 85, mask & 8 ? 115 : 85};
        tts_voice_from_controls(&v, &c);
        for (unsigned i = 0; i < sizeof texts / sizeof *texts; i++) {
            n = tts_measure(texts[i], &v);
            assert(n > 0);
            a = malloc(((size_t)n + 2) * sizeof *a);
            assert(a);
            a[0] = a[n + 1] = 12345;
            feclearexcept(FE_ALL_EXCEPT);
            assert(tts_speak(&s, texts[i], &v, a + 1, n) == n);
            assert(a[0] == 12345 && a[n + 1] == 12345);
            assert(!fetestexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW));
            for (int j = 1; j <= n; j++)
                assert(a[j] != INT16_MIN && a[j] != INT16_MAX);
            free(a);
            cases++;
        }
    }
    printf("Default PCM, independent F1/F2, rate direction, clamps and %d "
           "control-corner renders passed at %d Hz\n",
           cases, SYNTH_SAMPLE_RATE);
    return 0;
}
