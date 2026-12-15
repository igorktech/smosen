#include "test.h"
#include "../src/synth_plan.c"
#include "../src/synth.c"
#include "../src/tts.h"
#include "../src/words.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int oracle_stop_shape(const SegRun *r, float d[3], const PhoneK80 **sh,
                             float ms_in, float *burst_s, float *asp_s)
{
    int f1_snap = 0;
    *burst_s = r->burst_ms;
    *asp_s = r->asp_ms;
    if (r->is_plos && !r->is_affric) {
        if (*burst_s + *asp_s > r->seg_ms) {
            float sc = r->seg_ms / (*burst_s + *asp_s);
            *burst_s *= sc;
            *asp_s *= sc;
        }
        float t_clos = r->seg_ms - *burst_s - *asp_s;
        if (ms_in < t_clos) {
            d[0] = synth_allo.f1_hold;
            if (is_oral_stop(r->k) && !(r->k->flags & F_VOICED))
                f1_snap = 1;
        }
        if (*asp_s > 0.0f && ms_in >= r->seg_ms - *asp_s &&
            !(r->k->flags & F_VOICED) && r->next_index >= 0 &&
            ((synth_phones[r->next_index].flags & F_VOWEL) ||
             r->next_index == PH_L || r->next_index == PH_R)) {
            const PhoneK80 *v = &synth_phones[r->next_index];
            d[0] = (float)v->f1;
            d[1] = (float)v->f2;
            d[2] = (float)v->f3;
            reduce_vowel(v, r->next_stress, d);
            cv_transition(r->k, d, ms_in - (r->seg_ms - *asp_s), Shape.cv_ms,
                          locus_weight(r->k, d[1], 0));
        }
    }
    if (r->c.coda_kh && r->prev_index >= 0 &&
        (synth_phones[r->prev_index].flags & F_VOWEL) &&
        *burst_s + *asp_s > 0.0f) {
        float t_clos_h = r->seg_ms - *burst_s - *asp_s;
        if (ms_in >= t_clos_h) {
            *sh = &synth_phones[r->prev_index];
            d[0] = (float)(*sh)->f1;
            d[1] = (float)(*sh)->f2;
            d[2] = (float)(*sh)->f3;
        }
    }
    return f1_snap;
}

static int probe_stop_shape(const SegRun *r, float d[3], const PhoneK80 **sh,
                            float ms, float *burst, float *asp)
{
    StopTarget t = stop_target(r, ms);
    apply_stop_target(&t, d, sh);
    *asp = t.asp_ms;
    *burst = r->burst_ms;
    return t.f1_snap;
}

static const char gettysburg[] =
    "Four score and seven years ago our fathers brought forth on this "
    "continent, a new nation, conceived in Liberty, and dedicated to the "
    "proposition that all men are created equal. Now we are engaged in a "
    "great civil war, testing whether that nation, or any nation so "
    "conceived and so dedicated, can long endure. We are met on a great "
    "battle-field of that war. We have come to dedicate a portion of that "
    "field, as a final resting place for those who here gave their lives "
    "that that nation might live. It is altogether fitting and proper that "
    "we should do this.";

static struct synth syn;
static int16_t pcm[16000 * 120];
static unsigned char dict[WORDS_MAX_PH];

static const char *labels(const char *text)
{
    static char buf[4096];
    struct event ev[512];
    int i, n;

    n = text_to_phonemes(text, ev, 512);
    buf[0] = '\0';
    for (i = 0; i < n && i < 512; i++) {
        if (i)
            strcat(buf, " ");
        strcat(buf, phoneme_label(ev[i].ph, ev[i].stress));
    }
    return buf;
}

static int pauses(const char *text)
{
    const char *s = labels(text);
    int n = 0;

    while ((s = strstr(s, "SIL")) != 0)
        n++, s++;
    return n;
}

static int events(const char *text, struct event *ev)
{
    char buf[256], *t;
    int n = 0, p;
    size_t len;

    strcpy(buf, text);
    for (t = strtok(buf, " "); t; t = strtok(0, " "), n++) {
        ev[n].word_start = *t == '#';
        t += ev[n].word_start;
        len = strlen(t);
        ev[n].stress = 0;
        ev[n].tune = t[len - 1] == ','   ? TUNE_CONTINUE
                     : t[len - 1] == '?' ? TUNE_RISE
                                         : TUNE_FALL;
        if (ev[n].tune != TUNE_FALL)
            t[--len] = '\0';
        if (isdigit((unsigned char)t[len - 1])) {
            ev[n].stress = (unsigned char)(t[len - 1] - '0');
            t[len - 1] = '\0';
        }
        for (p = 0; p < PH_COUNT; p++)
            if (strcmp(phoneme_name((Phoneme)p), t) == 0)
                ev[n].ph = (Phoneme)p;
    }
    return n;
}

static void utterance(const char *text, struct utt *u)
{
    struct event ev[64];

    prepare(ev, events(text, ev), u);
}

static float dur_of(const char *text, int i)
{
    struct utt u;

    utterance(text, &u);
    return segment_duration(&u, i);
}

static struct rules rules_of(const char *text, int i)
{
    struct utt u;
    struct rules f;
    SegPos p;

    utterance(text, &u);
    analyse(&u, i, &p);
    duration_rules(&u, i, &p, &f);
    return f;
}

static int near(float a, float b)
{
    return a - b < 1e-4f && b - a < 1e-4f;
}

static int count_words(const char *s)
{
    int n = 0, in = 0;

    for (; *s; s++) {
        if (isalpha((unsigned char)*s) && !in)
            n++;
        in = isalpha((unsigned char)*s) || (*s == '\'' && in);
    }
    return n;
}

static int test_pause_only_at_punctuation(void)
{
    TEST_ASSERT_TRUE(pauses("hello world") == 1);
    TEST_ASSERT_TRUE(pauses("hello, world") == 2);
    TEST_ASSERT_TRUE(pauses("hello -- world!") == 1);
    TEST_ASSERT_TRUE(pauses("don't") == 1 && pauses("rock 'n' roll") == 1);
    return 0;
}

static int test_no_doubled_consonants(void)
{
    TEST_ASSERT_TRUE(!words_find("STAMMER", dict) &&
                     !words_find("SNIFFLE", dict));
    TEST_ASSERT_TRUE(strstr(labels("stammer"), "M M") == 0);
    TEST_ASSERT_TRUE(strstr(labels("sniffle"), "F F") == 0);
    return 0;
}

static int test_common_words_come_from_the_dictionary(void)
{
    TEST_ASSERT_TRUE(strcmp(labels("field"), "F IY1 L D SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("ago"), "AX0 G OW1 SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("final"), "F AY1 N AX0 L SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("created"), "K R IY0 EY1 T AX0 D SIL") == 0);
    return 0;
}

static int test_dictionary_holds_forty_thousand_words(void)
{
    TEST_ASSERT_TRUE(
        strcmp(labels("information"), "IH2 N F ER0 M EY1 SH AX0 N SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("beautiful"), "B Y UW1 T AX0 F AX0 L SIL") ==
                     0);
    TEST_ASSERT_TRUE(strcmp(labels("colors"), "K AH1 L ER0 Z SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("lovely"), "L AH1 V L IY0 SIL") == 0);
    TEST_ASSERT_TRUE(words_find("RAINBOW", dict) != 0);
    TEST_ASSERT_TRUE(strcmp(labels("singing"), "S IH1 NG IH0 NG SIL") == 0);
    return 0;
}

static int test_apostrophes(void)
{
    TEST_ASSERT_TRUE(strcmp(labels("don't"), "D OW1 N T SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("aren't"), "AA1 R AX0 N T SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("weren't"), "W ER1 AX0 N T SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("it's"), "IH0 T S SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("boss's"), "B AA1 S IH0 Z SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("dog's"), "D AO1 G Z SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("cat's"), "K AE1 T S SIL") == 0);
    return 0;
}

static int test_ing_suffix_is_unstressed_in_rule_words(void)
{
    TEST_ASSERT_TRUE(!words_find("CHIMING", dict) &&
                     !words_find("RAKING", dict));
    TEST_ASSERT_TRUE(strcmp(labels("chiming"), "CH AY1 M IH0 NG SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("raking"), "R EY1 K IH0 NG SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("thing"), "TH IH1 NG SIL") == 0);
    TEST_ASSERT_TRUE(strcmp(labels("enthrone"), "EH1 N TH R OW2 N SIL") == 0);
    return 0;
}

static int test_function_words_are_unstressed(void)
{
    TEST_ASSERT_TRUE(
        strpbrk(labels("to the of and in that is for on with as are we our"),
                "12") == 0);
    TEST_ASSERT_TRUE(strstr(labels("nation"), "EY1") != 0);
    return 0;
}

static int test_speaking_rate(void)
{
    double sec, rate;
    int n;

    n = tts_speak(&syn, gettysburg, NULL, NULL, 0);
    sec = n / (double)SYNTH_SAMPLE_RATE;
    rate = count_words(gettysburg) / sec;
    printf("      gettysburg: %d words, %.1f s, %.2f words/s "
           "(Duchin & Mysak 1987, young adults reading: 3.66, SD 0.62)\n",
           count_words(gettysburg), sec, rate);
    TEST_ASSERT_TRUE(rate >= 2.43 && rate <= 4.90);
    return 0;
}

static double mean_f0(const int16_t *x, int n)
{
    int w = SYNTH_SAMPLE_RATE / 25, hop = SYNTH_SAMPLE_RATE / 100;
    int i, k, lag, best_lag, voiced = 0;
    double e, ac, best, peak = 0, sum = 0;

    for (i = 0; i + w <= n; i += hop) {
        for (e = 0, k = 0; k < w; k++)
            e += (double)x[i + k] * x[i + k];
        if (e > peak)
            peak = e;
    }
    for (i = 0; i + w <= n; i += hop) {
        for (e = 0, k = 0; k < w; k++)
            e += (double)x[i + k] * x[i + k];
        if (e < peak * 1e-3)
            continue;
        best = 0, best_lag = 0;
        for (lag = SYNTH_SAMPLE_RATE / 450; lag < SYNTH_SAMPLE_RATE / 120;
             lag++) {
            for (ac = 0, k = 0; k + lag < w; k++)
                ac += (double)x[i + k] * x[i + k + lag];
            if (ac > best)
                best = ac, best_lag = lag;
        }
        if (best > 0.5 * e)
            sum += (double)SYNTH_SAMPLE_RATE / best_lag, voiced++;
    }
    return voiced ? sum / voiced : 0;
}

static int test_speaking_pitch_is_a_young_woman(void)
{
    int n = tts_speak(&syn, gettysburg, NULL, pcm, sizeof pcm / sizeof pcm[0]);
    double f0 = mean_f0(pcm, n);

    printf(
        "      gettysburg mean F0 %.0f Hz (Awan & Scarpino 2004, women 18-30 "
        "reading: 218, SD 17)\n",
        f0);
    TEST_ASSERT_TRUE(f0 >= 201 && f0 <= 235);
    return 0;
}

static int test_f0_follows_the_fujisaki_accent_response(void)
{
    static struct synth s;
    static const int ms[] = {25, 50, 100, 200};
    double want, worst = 0;
    int k, n = 0;

    s.f0_smooth = 0;
    smooth_f0(&s, 100);
    for (k = 0; k < 4; k++) {
        for (; n < ms[k] * SYNTH_SAMPLE_RATE / 1000; n++)
            smooth_f0(&s, 200);
        /* Two cascaded 20 ms smoothing stages. Measure time in units
         * of the time constant, independently of the implementation. */
        double t = ms[k] / 20.0;
        want = 100 + 100 * (1 - (1 + t) * exp(-t));
        if (fabs(s.f0_smooth - want) > worst)
            worst = fabs(s.f0_smooth - want);
        printf("      step 100 -> 200 Hz after %3d ms: %.1f Hz (Fujisaki: "
               "%.1f)\n",
               ms[k], s.f0_smooth, want);
    }
    TEST_ASSERT_TRUE(worst <= 1.0);
    return 0;
}

static int test_accent_schedule(void)
{
    SegPros pr = {.f0a = 200, .f0b = 150};
    SegRun r = {.pr = &pr, .total_dur = SYNTH_SAMPLE_RATE};
    TEST_ASSERT_TRUE(pitch_target(&r, r.total_dur / 2) == 175);
    /* In a one-second segment the peak moves from 320 to 286 ms. */
    pr.imp = 40;
    int peak = (int)(0.286f * SYNTH_SR + 0.5f);
    TEST_ASSERT_TRUE(fabsf(pitch_target(&r, peak) - 224) < 0.01f);
    /* A short nucleus following a release uses the 23% cap. The 32%
     * peak lands nine samples into the 100 samples of voiced time. */
    pr.f0a = pr.f0b = 180;
    r.total_dur = 160;
    r.voice_start = 60;
    TEST_ASSERT_TRUE(pitch_target(&r, 69) == 220);
    TEST_ASSERT_TRUE(pitch_target(&r, 60) < 220);
    TEST_ASSERT_TRUE(pitch_target(&r, 159) == 180);
    return 0;
}

static int test_long_text_is_not_cut(void)
{
    static char text[sizeof gettysburg * 3];
    int one, three;

    one = tts_speak(&syn, gettysburg, NULL, NULL, 0);
    strcpy(text, gettysburg);
    strcat(text, " ");
    strcat(text, gettysburg);
    strcat(text, " ");
    strcat(text, gettysburg);
    three = tts_speak(&syn, text, NULL, NULL, 0);
    TEST_ASSERT_TRUE(three > 2 * one);
    TEST_ASSERT_TRUE(tts_speak(&syn, gettysburg, NULL, pcm,
                               sizeof pcm / sizeof pcm[0]) == one);
    return 0;
}

static int test_rule9_looks_past_a_sonorant(void)
{
    TEST_ASSERT_TRUE(dur_of("B EH1 N D SIL", 1) > dur_of("B EH1 N T SIL", 1));
    TEST_ASSERT_TRUE(dur_of("B EH1 N D SIL", 2) > dur_of("B EH1 N T SIL", 2));
    TEST_ASSERT_TRUE(dur_of("T EH1 N D SIL", 1) > dur_of("T EH1 N T SIL", 1));
    TEST_ASSERT_TRUE(dur_of("B IH1 L D SIL", 1) > dur_of("B IH1 L T SIL", 1));
    TEST_ASSERT_TRUE(dur_of("B IH1 L D SIL", 2) > dur_of("B IH1 L T SIL", 2));
    TEST_ASSERT_TRUE(near(rules_of("B EH1 N T SIL", 1).r9, 0.70f) &&
                     near(rules_of("B EH1 N D SIL", 1).r9, 1.20f));
    TEST_ASSERT_TRUE(near(rules_of("B EH1 N T SIL", 2).r9, 0.70f) &&
                     near(rules_of("B EH1 N D SIL", 2).r9, 1.20f));
    return 0;
}

static int test_rule9_factors(void)
{
    TEST_ASSERT_TRUE(near(rules_of("B EH1 L SIL", 1).r9, 1.0f));
    TEST_ASSERT_TRUE(near(rules_of("B EH1 N SIL", 1).r9, 0.85f));
    TEST_ASSERT_TRUE(near(rules_of("B EH1 Z SIL", 1).r9, 1.60f));
    TEST_ASSERT_TRUE(near(rules_of("B EH1 Z B AH0 SIL", 1).r9, 1.18f));
    TEST_ASSERT_TRUE(near(rules_of("B IY1 SIL", 1).r9, 1.20f));
    TEST_ASSERT_TRUE(near(rules_of("B IY1 AH0 SIL", 1).r9, 1.06f));
    TEST_ASSERT_TRUE(dur_of("R AY1 T ER0 SIL", 1) <
                     dur_of("R AY1 D ER0 SIL", 1));
    return 0;
}

static int test_rule2_covers_the_rhyme(void)
{
    TEST_ASSERT_TRUE(near(rules_of("B AE1 N D Z SIL", 3).r2, 1.40f));
    TEST_ASSERT_TRUE(near(rules_of("B AE1 N D Z SIL", 4).r2, 1.40f));
    TEST_ASSERT_TRUE(near(rules_of("B AE1 N D Z AH0 SIL", 3).r2, 1.0f));
    return 0;
}

static int test_flap_has_its_own_duration(void)
{
    struct utt u;

    utterance("B AH1 T ER0 SIL", &u);
    TEST_ASSERT_TRUE(u.ix[2] == DX);
    utterance("AH0 T AE1 K SIL", &u);
    TEST_ASSERT_TRUE(u.ix[1] == PH_T);
    TEST_ASSERT_TRUE(dur_of("B AH1 T ER0 SIL", 2) <= synth_phones[DX].inhdur);
    return 0;
}

static int test_diphthong_offglide_b1(void)
{
    SegRun r;
    float d[3], b[3];

    memset(&r, 0, sizeof r);
    r.k = &synth_phones[PH_AY];
    r.next_index = r.prev_index = -1;
    r.stress = PRIMARY;
    r.total_dur = 100;
    shape_target(&r, d, b);
    TEST_ASSERT_TRUE(near(b[0], synth_phones[PH_AY].b1) &&
                     near(b[1], synth_phones[PH_AY].b2));
    r.done = 100;
    shape_target(&r, d, b);
    TEST_ASSERT_TRUE(near(b[0], 70) && near(b[1], 100) && near(b[2], 200));
    return 0;
}

static int seg0[64], seg1[64];

static void mark(int i, int t0, int t1, void *user)
{
    (void)user;
    seg0[i] = t0;
    seg1[i] = t1;
}

static double mid_rms(int a, int b)
{
    double e = 0;
    int i, q = (b - a) / 4;

    for (i = a + q; i < b - q; i++)
        e += (double)pcm[i] * pcm[i];
    return sqrt(e / (b - a - 2 * q));
}

static double level_re_vowel(const char *text)
{
    struct event ev[8];

    synth_init(&syn, NULL);
    syn.on_phone = mark;
    synth_speak(&syn, ev, events(text, ev), pcm, sizeof pcm / sizeof pcm[0]);
    return 20 * log10(mid_rms(seg0[1], seg1[1]) / mid_rms(seg0[2], seg1[2]));
}

static int test_sibilant_levels_match_jongman(void)
{
    double s = level_re_vowel("AA1 S AA1 SIL"),
           sh = level_re_vowel("AA1 SH AA1 SIL");

    printf("      re vowel: /s/ %.1f dB, /sh/ %.1f dB (Jongman 2000: -11.0, "
           "-8.3)\n",
           s, sh);
    TEST_ASSERT_TRUE(s > -14 && s < -8);
    TEST_ASSERT_TRUE(sh > -11.3 && sh < -5.3);
    TEST_ASSERT_TRUE(sh > s);
    return 0;
}

static double raw_center_gain(float F, float BW, float sr)
{
    float r = expf(-SYNTH_PI * BW / sr);
    float w = 2.0f * SYNTH_PI * F / sr;
    float b = 2.0f * r * cosf(w), c = -(r * r), a = 1.0f - b - c;
    float den = (1.0f - r) *
                sqrtf(1.0f + r * r - 2.0f * r * cosf(2.0f * w) + SYNTH_EPS);
    return a / (den + SYNTH_EPS);
}

static double measured_center_gain(const Resonator *R, double F, double sr)
{
    double w = 2.0 * SYNTH_PI * F / sr;
    double cr = 1.0 - R->b * cos(w) - R->c * cos(2.0 * w);
    double ci = R->b * sin(w) + R->c * sin(2.0 * w);
    return fabs(R->a) / sqrt(cr * cr + ci * ci + 1e-30);
}

/* Scalar oracle for the batched calibration in synth.c. */
static float res_band_power(float F, float BW, float sr)
{
    float p = expf(-SYNTH_PI * BW / sr), w = 2.0f * SYNTH_PI * F / sr;
    float b = 2.0f * p * cosf(w), c = -(p * p), a = 1.0f - b - c;
    float hi = 2.0f * SYNTH_PI * SYNTH_BAND_HZ / sr;
    if (hi > SYNTH_PI)
        hi = SYNTH_PI;
    float acc = 0.0f;
    for (int k = 0; k < 256; k++) {
        float t = hi * ((float)k + 0.5f) / 256.0f;
        float cr = 1.0f - b * cosf(t) - c * cosf(2.0f * t);
        float ci = b * sinf(t) + c * sinf(2.0f * t);
        acc += a * a / (cr * cr + ci * ci);
    }
    return acc * (hi / 256.0f) * sr;
}

static double par_ref_at(float F, float BW, float sr)
{
    if (sr == 10000.0f)
        return 1.0;
    return sqrt(res_band_power(F, BW, 10000.0f) /
                (res_band_power(F, BW, sr) + SYNTH_EPS));
}

static int test_parallel_calibration(void)
{
    for (int ph = 0; ph < ROWS; ++ph)
        TEST_ASSERT_TRUE(synth_phones[ph].a1 == 0);
    float lut[SYNTH_PAR_REF_LUT_N];
    for (int n = 1; n < 6; ++n) {
        float bw = SYNTH_BPAR[n];
        calibrate_row(lut, bw, n == 5);
        for (int i = 0; i < SYNTH_PAR_REF_LUT_N; ++i) {
            float f = (float)i * SYNTH_FMAX / (SYNTH_PAR_REF_LUT_N - 1);
            int special =
                n == 5 && f < SYNTH_FMAX && f < SYNTH_RATE_REF * 0.49f;
            double ref = par_ref_at(f, bw, special ? SYNTH_RATE_REF : SYNTH_SR);
            if (special)
                ref *= res_rate_gain(f, bw);
            TEST_ASSERT_TRUE(fabs(lut[i] - ref) < 1e-5 * ref);
        }
    }
    return 0;
}

static void probe_mid_tract(struct synth *S, const PhoneK80 *k)
{
    struct voice v;
    SegRun r;
    float d[3], b[3], burst_s, asp_s;

    synth_default_voice(&v);
    synth_init(S, &v);
    memset(&r, 0, sizeof r);
    r.k = k;
    r.next_index = r.prev_index = PH_AA;
    r.stress = SECONDARY;
    r.total_dur = 1500;
    r.seg_ms = 98.8f;
    r.done = 500;
    float shorten = (100.0f - (float)v.throat) / Tract.step;
    r.ts[0] = 1.0f + shorten * Tract.f1;
    r.ts[1] = 1.0f + shorten * Tract.f2;
    r.ts[2] = 1.0f + shorten * Tract.f3;
    r.breath = (k->flags & F_VOWEL) ? v.breath : 0.0f;
    r.speed = 1.0f;
    r.bw12 = v.bwscale;
    r.bw3 = 1.0f;
    const PhoneK80 *sh = shape_target(&r, d, b);
    float nasal = coarticulate(&r, d, 10, 50);
    int f1_snap = probe_stop_shape(&r, d, &sh, 10, &burst_s, &asp_s);
    set_tract(S, &r, sh, d, b, f1_snap, nasal, asp_s, 10, r.k);
}

static int test_rate_normalized_parallel_f6(void)
{
    struct synth sib;
    float shorten = (100.0f - 85.0f) / Tract.step;
    float hs = 1.0f + shorten * Tract.f3;
    double err;

    probe_mid_tract(&sib, &synth_phones[PH_S]);
    float f6 = (float)synth_phones[PH_S].f6 * hs;
    if (f6 <= SYNTH_FMAX) {
        double actual =
            measured_center_gain(&sib.rpar[5], sib.curr_F[5], SYNTH_SR);
        double want = raw_center_gain(f6, SYNTH_BPAR[5], 16000.0f) *
                      par_ref_at(f6, SYNTH_BPAR[5], 16000.0f);
        err = 20.0 * log10(actual / want);
        printf("      /s/ parallel F6 peak: %+.2f dB re the 16 kHz "
               "calibration\n",
               err);
        TEST_ASSERT_TRUE(fabs(err) <= 1.0);
    } else {
        printf("      /s/ parallel F6 peak: nominal %.0f Hz is outside this "
               "rate's band\n",
               f6);
    }
    return 0;
}

static double source_alias_db(const double *x, int n, int f0, double *h12)
{
    double sum = 0, energy = 0, harmonics = 0, re, im, power;
    double pi = acos(-1.0);
    int i, h;

    for (i = 0; i < n; i++) {
        sum += x[i];
        energy += x[i] * x[i];
    }
    energy = energy / n - (sum / n) * (sum / n);
    for (h = 1; 2 * h * f0 < n; h++) {
        re = im = 0;
        for (i = 0; i < n; i++) {
            double phase = 2 * pi * h * ((i * f0) % n) / n;
            re += x[i] * cos(phase);
            im += x[i] * sin(phase);
        }
        power = 2 * (re * re + im * im) / ((double)n * n);
        harmonics += power;
        if (h == 1)
            *h12 = 10 * log10(power);
        if (h == 2)
            *h12 -= 10 * log10(power);
    }
    return 10 * log10(fmax(energy - harmonics, 1e-30) / harmonics);
}

static int test_glottal_aliasing(void)
{
    static double raw[SYNTH_SAMPLE_RATE], filtered[SYNTH_SAMPLE_RATE];
    static const int pitches[] = {113, 223, 419};
    static const float quotients[] = {0.35f, 0.75f, 0.9f};
    double before, after, h12_raw, h12_filtered, worst = 100;
    int p, q, i;

    /* Integer Hz over one second puts harmonics in exact bins. */
    for (p = 0; p < 3; p++)
        for (q = 0; q < 3; q++) {
            for (i = 0; i < SYNTH_SAMPLE_RATE; i++) {
                float phase = (float)((i * pitches[p]) % SYNTH_SAMPLE_RATE) /
                              SYNTH_SAMPLE_RATE;
                double x = phase / quotients[q];
                raw[i] = phase < quotients[q] ? x * (2 - 3 * x) : 0;
                filtered[i] = glottal(phase, quotients[q], 1 / quotients[q],
                                      (float)pitches[p] / SYNTH_SAMPLE_RATE);
            }
            before =
                source_alias_db(raw, SYNTH_SAMPLE_RATE, pitches[p], &h12_raw);
            after = source_alias_db(filtered, SYNTH_SAMPLE_RATE, pitches[p],
                                    &h12_filtered);
            if (before - after < worst)
                worst = before - after;
            TEST_ASSERT_TRUE(after < before - 12);
            TEST_ASSERT_TRUE(fabs(h12_filtered - h12_raw) < 0.5);
        }
    printf("      source alias rejection: at least %.1f dB across 9 voices\n",
           worst);
    return 0;
}

static double lf_derivative(const LFSource *q, double t)
{
    return t < q->te
               ? q->e0 * exp(q->alpha * t) * sin(q->omega * t)
               : -(exp(-q->epsilon * (t - q->te)) - q->shift) / (1 - q->shift);
}

static int test_lf_source(void)
{
    static double raw[SYNTH_SAMPLE_RATE], filtered[SYNTH_SAMPLE_RATE];
    static const int pitches[] = {113, 223, 419};
    static const double quotients[] = {0.35, 0.6, 0.8};
    LFSource q;
    double h0, h1, worst = 100, mean, integral;

    lf_setup(&q, 0.6, 0.0447143599758);
    TEST_ASSERT_TRUE(fabs(q.e0 - 0.1) < 1e-8 &&
                     fabs(q.alpha - 4.4152644721) < 1e-8 &&
                     fabs(q.epsilon - 22.3612626575) < 1e-7);
    TEST_ASSERT_TRUE(fabs(lf_derivative(&q, q.te) + 1) < 1e-10 &&
                     fabs(lf_derivative(&q, q.te - 1e-8) + 1) < 1e-6);
    TEST_ASSERT_TRUE(fabs(lf_flow(&q, 0)) < 1e-12 &&
                     fabs(lf_flow(&q, 1)) < 1e-12);
    for (int k = 0; k < 3; k++) {
        lf_setup(&q, quotients[k], 0.045);
        integral = 0;
        for (int i = 0; i < 32768; i++)
            integral += lf_derivative(&q, (i + 0.5) / 32768.0) / 32768;
        TEST_ASSERT_TRUE(fabs(integral) < 1e-7);
        for (int p = 0; p < 3; p++) {
            mean = 0;
            for (int i = 0; i < SYNTH_SAMPLE_RATE; i++) {
                float phase = (float)((i * pitches[p]) % SYNTH_SAMPLE_RATE) /
                              SYNTH_SAMPLE_RATE;
                raw[i] = lf_derivative(&q, phase);
                filtered[i] =
                    lf_sample(&q, phase, (float)pitches[p] / SYNTH_SAMPLE_RATE);
                mean += filtered[i] / SYNTH_SAMPLE_RATE;
            }
            double before =
                source_alias_db(raw, SYNTH_SAMPLE_RATE, pitches[p], &h0);
            double after =
                source_alias_db(filtered, SYNTH_SAMPLE_RATE, pitches[p], &h1);
            if (before - after < worst)
                worst = before - after;
            TEST_ASSERT_TRUE(after < before - 5);
            TEST_ASSERT_TRUE(fabs(h1 - h0) < 0.25 && fabs(mean) < 1e-6);
        }
    }
    for (int k = 0; k < 4; k++) {
        lf_setup(&q, k & 1 ? 0.8 : 0.1, k & 2 ? 0.15 : 0.005);
        double peak = 0;
        for (int i = 0; i < 1024; i++) {
            double y = lf_sample(&q, i / 1024.0f, 500.0f / SYNTH_SAMPLE_RATE);
            if (!isfinite(y))
                peak = INFINITY;
            if (fabs(y) > peak)
                peak = fabs(y);
        }
        TEST_ASSERT_TRUE(peak > 0 && peak < 10);
    }
    printf("      LF integrated sampling: at least %.1f dB alias rejection\n",
           worst);
    return 0;
}

static double lf_harmonic_db(const double *x, int n, int f0, int h)
{
    double re = 0, im = 0, pi = acos(-1.0);
    int i;

    for (i = 0; i < n; i++) {
        double phase = 2 * pi * h * ((i * f0) % n) / n;
        re += x[i] * cos(phase);
        im += x[i] * sin(phase);
    }
    return 10 * log10(2 * (re * re + im * im) / ((double)n * n) + 1e-30);
}

static void lf_pulse_train(LFSource *q, double *x, int f0)
{
    int i;

    for (i = 0; i < SYNTH_SAMPLE_RATE; i++) {
        float phase = (float)((i * f0) % SYNTH_SAMPLE_RATE) / SYNTH_SAMPLE_RATE;
        x[i] = lf_sample(q, phase, (float)f0 / SYNTH_SAMPLE_RATE);
    }
}

static int test_lf_shape_parameters_control_the_spectrum(void)
{
    static double x[SYNTH_SAMPLE_RATE];
    LFSource q;
    double h1, h2, narrow = 0, wide = 0, steep = 0, gradual = 0;
    int f0 = 200, k;

    for (k = 0; k < 2; k++) {
        lf_setup(&q, k ? 0.8 : 0.35, 0.045);
        lf_pulse_train(&q, x, f0);
        h1 = lf_harmonic_db(x, SYNTH_SAMPLE_RATE, f0, 1);
        h2 = lf_harmonic_db(x, SYNTH_SAMPLE_RATE, f0, 2);
        if (k)
            wide = h1 - h2;
        else
            narrow = h1 - h2;
    }
    printf("      LF H1-H2 at open quotient .35 vs .8: %.1f vs %.1f dB\n",
           narrow, wide);
    TEST_ASSERT_TRUE(wide - narrow > 4);
    for (k = 0; k < 2; k++) {
        lf_setup(&q, 0.6, k ? 0.15 : 0.005);
        lf_pulse_train(&q, x, f0);
        h1 = lf_harmonic_db(x, SYNTH_SAMPLE_RATE, f0, 1);
        h2 = lf_harmonic_db(x, SYNTH_SAMPLE_RATE, f0, 10);
        if (k)
            gradual = h2 - h1;
        else
            steep = h2 - h1;
    }
    printf("      LF H10-H1 at return .005 vs .15: %.1f vs %.1f dB\n", steep,
           gradual);
    TEST_ASSERT_TRUE(steep - gradual > 12);
    return 0;
}

static int test_lf_voice_render(void)
{
    static int16_t repeated[16000 * 20];
    struct event ev[16];
    struct voice v;
    double ek = 0, el = 0, ep = 0;
    int n = events("HH AA1 HH AA1 HH AA1 SIL", ev), i, clip = 0;
    int nk, nl, nr, np;

    synth_default_voice(&v);
    v.source = SYNTH_SOURCE_KLATT;
    synth_init(&syn, &v);
    nk = synth_speak(&syn, ev, n, pcm, sizeof pcm / sizeof pcm[0]);
    for (i = 0; i < nk; i++)
        ek += (double)pcm[i] * pcm[i];
    v.source = SYNTH_SOURCE_LF;
    synth_init(&syn, &v);
    nl = synth_speak(&syn, ev, n, pcm, sizeof pcm / sizeof pcm[0]);
    for (i = 0; i < nl; i++)
        el += (double)pcm[i] * pcm[i];
    TEST_ASSERT_TRUE(nk == nl);
    printf("      LF vs Klatt utterance RMS: %.2f dB\n",
           10 * log10(el / nl / (ek / nk)));
    TEST_ASSERT_TRUE(fabs(10 * log10(el / nl / (ek / nk))) < 2);
    synth_init(&syn, &v);
    nr = synth_speak(&syn, ev, n, repeated,
                     sizeof repeated / sizeof repeated[0]);
    TEST_ASSERT_TRUE(nr == nl && memcmp(pcm, repeated, nl * sizeof *pcm) == 0);
    v.breath = 0.35f;
    v.lf_return = 0.035f;
    synth_init(&syn, &v);
    np = synth_speak(&syn, ev, n, pcm, sizeof pcm / sizeof pcm[0]);
    for (i = 0; i < np; i++) {
        ep += (double)pcm[i] * pcm[i];
        if (pcm[i] == 32767 || pcm[i] == -32768)
            clip++;
    }
    TEST_ASSERT_TRUE(np == nl && ep / np > 100 && clip == 0);
    return 0;
}

static void cycles(const struct voice *v, double *rap, double *apq)
{
    struct event ev[4];
    double c = exp(-2 * SYNTH_PI * 300.0 / SYNTH_SAMPLE_RATE), y1 = 0, y2 = 0,
           prev = 0;
    double t[256], amp[256], peak = 0, d, sp = 0, dp = 0, sa = 0, da = 0;
    int i, n = 0, a, b;

    synth_init(&syn, v);
    syn.on_phone = mark;
    synth_speak(&syn, ev, events("AA0 SIL", ev), pcm,
                sizeof pcm / sizeof pcm[0]);
    a = seg0[0] + (seg1[0] - seg0[0]) / 4;
    b = seg1[0] - (seg1[0] - seg0[0]) / 4;
    for (i = seg0[0]; i < b; i++) {
        y1 = (1 - c) * pcm[i] + c * y1;
        y2 = (1 - c) * y1 + c * y2;
        if (fabs(y2) > peak)
            peak = fabs(y2);
        if (prev < 0 && y2 >= 0) {
            if (i >= a && n < 256) {
                t[n] = i - y2 / (y2 - prev);
                amp[n++] = peak;
            }
            peak = 0;
        }
        prev = y2;
    }
    for (i = 2; i + 1 < n; i++) {
        double p0 = t[i - 1] - t[i - 2], p1 = t[i] - t[i - 1],
               p2 = t[i + 1] - t[i];
        d = p1 - (p0 + p1 + p2) / 3;
        dp += d < 0 ? -d : d;
        sp += p1;
        d = amp[i] - (amp[i - 1] + amp[i] + amp[i + 1]) / 3;
        da += d < 0 ? -d : d;
        sa += amp[i];
    }
    *rap = 100 * dp / sp;
    *apq = 100 * da / sa;
}

static int test_nasal_source_continuity(void)
{
    const int nasal[] = {PH_M, PH_N, PH_NG};
    int no_fade = 1, full_voice = 1;
    SegRun r = {0};
    SegPros pr = {.dur = 100, .f0a = 200, .f0b = 200};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            synth_init(&syn, NULL);
            memset(&r, 0, sizeof r);
            r.k = &synth_phones[nasal[i]];
            r.prev_index = -1;
            r.next_index = nasal[j];
            r.sub_v1 = r.sub_v2 = -1;
            phoneme_setup(&syn, &r, &pr, SECONDARY);
            segment_sources(&syn, &r);
            no_fade &= r.out_fade == 0;
            float gv, gf, gh;
            source_gates(r.seg_ms - 1000.0f / SYNTH_SR, r.seg_ms, 0, 0, 0, 1, 0,
                         0, r.out_fade, &gv, &gf, &gh);
            full_voice &= gv == 1;
        }
    TEST_ASSERT_TRUE(no_fade);
    TEST_ASSERT_TRUE(full_voice);
    r.next_index = PH_T;
    r.next_voiceless = 1;
    segment_sources(&syn, &r);
    TEST_ASSERT_TRUE(r.out_fade > 0);
    return 0;
}

static int test_nasal_tract_continuity(void)
{
    const int nasal[] = {PH_M, PH_N, PH_NG};
    const int vowels[] = {PH_IY, PH_AA, PH_UW};
    const int speeds[] = {70, 104, 180};
    int positions = 1, bandwidths = 1, follows = 1, initial = 1;
    int cases = 0;
    for (int source = SYNTH_SOURCE_KLATT; source <= SYNTH_SOURCE_LF; source++)
        for (int voice_case = 0; voice_case < 2; voice_case++)
            for (int speed = 0; speed < 3; speed++)
                for (int context = 0; context < 3; context++)
                    for (int a = 0; a < 3; a++)
                        for (int b = 0; b < 3; b++) {
                            struct voice v;
                            synth_default_voice(&v);
                            v.source = source;
                            v.speed = speeds[speed];
                            if (voice_case)
                                v.pitch = 185, v.throat = 92;
                            synth_init(&syn, &v);
                            SegPros pr = {
                                .dur = 80, .f0a = v.pitch, .f0b = v.pitch};
                            SegRun first = {0}, next = {0};
                            first.k = &synth_phones[nasal[a]];
                            first.prev_index = vowels[context];
                            first.next_index = nasal[b];
                            first.sub_v1 = vowels[context];
                            first.sub_v2 = vowels[2 - context];
                            first.sub_s1 = first.sub_s2 = PRIMARY;
                            first.run_len = 2 * 80 * SYNTH_SAMPLE_RATE / 1000;
                            render_phoneme(&syn, &first, &pr, SECONDARY,
                                           &(SegRun){0});
                            float f[6], bw[6];
                            memcpy(f, syn.curr_F, sizeof f);
                            memcpy(bw, syn.curr_BW, sizeof bw);
                            next.k = &synth_phones[nasal[b]];
                            next.prev_index = nasal[a];
                            next.next_index = vowels[2 - context];
                            next.sub_v1 = vowels[context];
                            next.sub_v2 = vowels[2 - context];
                            next.sub_s1 = next.sub_s2 = PRIMARY;
                            next.run_len = first.run_len;
                            next.run_off = first.total_dur;
                            int ready =
                                phoneme_setup(&syn, &next, &pr, SECONDARY);
                            positions &=
                                ready && memcmp(f, syn.curr_F, sizeof f) == 0;
                            bandwidths &= ready && memcmp(bw, syn.curr_BW,
                                                          sizeof bw) == 0;

                            frame_shape(&syn, &next, NULL);
                            int moved = 0;
                            for (int k = 0; k < 6; k++) {
                                moved |= syn.curr_F[k] != f[k] ||
                                         syn.curr_BW[k] != bw[k];
                                follows &= isfinite(syn.curr_F[k]) &&
                                           isfinite(syn.curr_BW[k]);
                                if (k)
                                    follows &=
                                        syn.curr_F[k] > syn.curr_F[k - 1];
                            }
                            if (a != b)
                                follows &= moved;
                            cases++;
                        }
    synth_init(&syn, NULL);
    SegRun start = {0};
    SegPros pr = {.dur = 80, .f0a = 200, .f0b = 200};
    start.k = &synth_phones[PH_M];
    start.prev_index = -1;
    start.next_index = PH_AA;
    start.sub_v1 = start.sub_v2 = -1;
    initial &= phoneme_setup(&syn, &start, &pr, SECONDARY) && syn.inited;
    for (int k = 0; k < 6; k++)
        initial &= syn.curr_F[k] > 0 && syn.curr_BW[k] > 0;
    printf("      nasal tract continuity: %d contexts across both sources, "
           "voice settings and three speeds\n",
           cases);
    TEST_ASSERT_TRUE(positions);
    TEST_ASSERT_TRUE(bandwidths);
    TEST_ASSERT_TRUE(follows);
    TEST_ASSERT_TRUE(initial);
    return 0;
}

static void source_fixture(struct synth *s, SegRun *r, SegPros *pr, int source,
                           int pitch)
{
    struct voice v;
    synth_default_voice(&v);
    v.source = source;
    v.pitch = pitch;
    v.breath = v.flutter = v.jitter = v.shimmer = v.declination = 0;
    synth_init(s, &v);
    memset(r, 0, sizeof *r);
    r->k = &synth_phones[PH_AA];
    r->prev_index = -1;
    r->next_index = PH_AA;
    r->sub_v1 = r->sub_v2 = -1;
    *pr = (SegPros){.dur = 100, .f0a = pitch, .f0b = pitch};
    phoneme_setup(s, r, pr, SECONDARY);
    segment_sources(s, r);
}

static int test_pulse_variation(void)
{
    for (int source = SYNTH_SOURCE_KLATT; source <= SYNTH_SOURCE_LF; ++source) {
        struct synth a, b;
        SegRun r;
        SegPros pr;
        source_fixture(&a, &r, &pr, source, 180);
        source_cycle(&a, &r);
        TEST_ASSERT_TRUE(a.source_oq == r.open_quotient &&
                         a.motion.cycle_drift == 0.0f);
        b = a;
        b.v.jitter = 0.25f;
        b.v.shimmer = 0.1f;
        float lo = 1, hi = 0;
        for (int i = 0; i < 128; i++) {
            source_cycle(&a, &r);
            source_cycle(&b, &r);
            TEST_ASSERT_TRUE(a.prng == b.prng &&
                             a.source_oq == r.open_quotient);
            TEST_ASSERT_TRUE(fabsf(b.motion.cycle_drift) <= 0.04f &&
                             b.tilt.b >= 0.0f && b.tilt.b < 1.0f);
            lo = fminf(lo, b.source_oq);
            hi = fmaxf(hi, b.source_oq);
        }
        TEST_ASSERT_TRUE(hi - lo > 0.01f);
        synth_reset(&b);
        TEST_ASSERT_TRUE(b.motion.cycle_drift == 0.0f);
    }
    return 0;
}

static int test_pressure_at_cycle_boundary(void)
{
    for (int source = SYNTH_SOURCE_KLATT; source <= SYNTH_SOURCE_LF; ++source) {
        struct synth a;
        SegRun r;
        SegPros pr;
        source_fixture(&a, &r, &pr, source, 180);
        advance_source(&a, 180, &r);
        float oq = a.source_oq, tilt = a.tilt.b;
        r.air.pressure = 0.4f;
        advance_source(&a, 180, &r);
        TEST_ASSERT_TRUE(a.source_oq == oq && a.tilt.b == tilt);
        a.phase = 0.999f;
        advance_source(&a, 180, &r);
        TEST_ASSERT_TRUE(a.source_oq > oq && a.tilt.b > tilt);
        /* Exercise the clamp independently of the preset's open fraction. */
        r.open_quotient = Breath.oq_max - 0.05f;
        r.air.pressure = 1;
        source_cycle(&a, &r);
        TEST_ASSERT_TRUE(a.source_oq == Breath.oq_max && a.tilt.b < 1);
        r.air.pressure = 0;
        r.open_quotient = synth_timing.oq_min;
        a.motion.cycle_drift = -0.02f;
        source_cycle(&a, &r);
        TEST_ASSERT_TRUE(a.source_oq == synth_timing.oq_min && a.tilt.b >= 0);
    }
    return 0;
}

static int test_open_interval_breath(void)
{
    for (int i = 1; i <= 8; ++i) {
        float oq = i * 0.1f, inv = 1 / oq;
        float floor_gain = breath_window(0, inv, 1);
        TEST_ASSERT_TRUE(floor_gain > 0 && floor_gain < 1);
        TEST_ASSERT_TRUE(breath_window(-0.02f, inv, 1) == floor_gain &&
                         breath_window(oq, inv, 1) == floor_gain &&
                         breath_window(1, inv, 1) == floor_gain);
        TEST_ASSERT_TRUE(breath_window(oq * 0.5f, inv, 1) > 1);
        for (int j = 0; j <= 100; ++j)
            TEST_ASSERT_TRUE(breath_window(j * 0.01f, inv, 0) == 1);
    }
    return 0;
}

#if SYNTH_NCAS >= 13 &&                                                        \
    (SYNTH_SAMPLE_RATE == 22050 || SYNTH_SAMPLE_RATE == 48000)
static int test_cascade_color(void)
{
    /* Freeze six moving poles, then include every active upper pole. The
     * reference is the 22.05 kHz transfer function evaluated in double. */
    const int formant[] = {300, 1300, 2800, 4000, 5000, 6000};
    const int hz[] = {1000, 3000, 4000, 6000};
    const double reference[] = {-7.964, -11.259, -4.782, -2.490};
    struct voice v;
    synth_default_voice(&v);
    v.throat = 92;
    synth_init(&syn, &v);
    TEST_ASSERT_TRUE(syn.ncas == (SYNTH_SAMPLE_RATE == 48000 ? 13 : 10));
    for (int i = 0; i < 6; ++i)
        setup_resonator(&syn.rcas[i], formant[i], 300);
    for (int j = 0; j < 4; ++j) {
        double w = 2.0 * SYNTH_PI * hz[j] / SYNTH_SR, db = 0;
        for (int i = 0; i < syn.ncas; ++i) {
            const Resonator *p = &syn.rcas[i];
            double re = 1 - p->b * cos(w) - p->c * cos(2 * w);
            double im = p->b * sin(w) + p->c * sin(2 * w);
            db += 20 * log10(p->a / hypot(re, im));
        }
        TEST_ASSERT_TRUE(fabs(db - reference[j]) < 0.5);
    }
    /* Never install just part of the correction. */
    v.nfc = 12;
    synth_init(&syn, &v);
    TEST_ASSERT_TRUE(syn.ncas == 10);
    return 0;
}
#endif

static int test_noise_follows_live_voicing(void)
{
    const Phoneme stops[] = {PH_B, PH_D, PH_G};
    for (int source = SYNTH_SOURCE_KLATT; source <= SYNTH_SOURCE_LF; source++) {
        for (int k = 0; k < 3; k++) {
            struct synth a, b;
            SegRun r, q;
            SegPros pr;
            source_fixture(&a, &r, &pr, source, 100);
            r.k = &synth_phones[stops[k]];
            phoneme_setup(&a, &r, &pr, SECONDARY);
            segment_sources(&a, &r);
            r.done = r.total_dur - (int)(r.burst_ms * SYNTH_SR / 2000.0f);
            r.todo = 8;
            r.AV_beg = r.AV_end;
            a.sounding = 1;
            a.prev_AV = r.AV_end;
            frame_shape(&a, &r, NULL);
            a.source_active = 1;
            a.source_oq = r.open_quotient;
            float gv, gf, gh;
            source_gates(r.done * 1000.0f / SYNTH_SR, r.seg_ms, r.is_plos,
                         r.is_affric, r.burst_ms, 1, r.asp_ms, 0, r.out_fade,
                         &gv, &gf, &gh);
            TEST_ASSERT_TRUE(gv == 0 && gf > 0 && r.AV_end > 0);
            b = a;
            q = r;
            a.phase = 0.1f;
            b.phase = 0.6f;
            int16_t x[8] = {0}, y[8] = {0};
            a.out = x;
            b.out = y;
            a.out_cap = b.out_cap = 8;
            render_frame_samples(&a, &r);
            render_frame_samples(&b, &q);
            TEST_ASSERT_TRUE(a.asp_lp == b.asp_lp &&
                             memcmp(x, y, sizeof x) == 0);
            int audible = 0;
            for (int i = 0; i < 8; i++)
                audible |= x[i] != 0;
            TEST_ASSERT_TRUE(audible);
        }
        float ratios[3];
        for (int step = 0; step < 3; step++) {
            struct synth a, b;
            SegRun r, q;
            SegPros pr;
            source_fixture(&a, &r, &pr, source, 100);
            r.AV_beg = r.AV_end;
            r.breath = 0.2f;
            r.done =
                (int)((step + 1) * synth_timing.onset_ms * SYNTH_SR / 4000.0f);
            r.todo = 1;
            a.source_active = 1;
            a.source_oq = r.open_quotient;
            b = a;
            q = r;
            /* Sample at maximum opening and after closure. */
            a.phase = 0.5f * a.source_oq - 100.0f / SYNTH_SR;
            b.phase = 0.90f;
            render_frame_samples(&a, &r);
            render_frame_samples(&b, &q);
            ratios[step] = a.asp_lp != 0.0f ? b.asp_lp / a.asp_lp : -1.0f;
        }
        for (int step = 0; step < 3; step++) {
            float gv = 0.5f - 0.5f * cosf((step + 1) * SYNTH_PI / 4);
            float ratio = (1 - 0.55f * gv) / (1 + 7.45f * gv);
            TEST_ASSERT_TRUE(fabsf(ratios[step] - ratio) < 0.003f);
        }
    }
    return 0;
}

static int test_source_continuity(void)
{
    struct synth a, b;
    SegRun r, q;
    SegPros pr;
    for (int source = SYNTH_SOURCE_KLATT; source <= SYNTH_SOURCE_LF; source++) {
        for (int pitch = 100; pitch <= 200; pitch += 100) {
            source_fixture(&a, &r, &pr, source, pitch);
            int first = -1;
            for (r.done = 0; r.done < SYNTH_SAMPLE_RATE / 40; r.done++) {
                r.todo = 1;
                render_frame_samples(&a, &r);
                if (first < 0 && fabsf(a.tilt.y1) > 1e-10f)
                    first = r.done;
            }
            TEST_ASSERT_TRUE(first >= 0 && first < SYNTH_SAMPLE_RATE / 1000);
        }
        source_fixture(&a, &r, &pr, source, 100);
        a.v.jitter = 2;
        a.v.shimmer = 1;
        a.prev_AV = r.AV_beg = r.AV_end;
        a.sounding = 1;
        r.todo = 1;
        render_frame_samples(&a, &r);
        uint32_t rng = a.prng;
        float jitter = a.jit;
        phoneme_setup(&a, &r, &pr, SECONDARY);
        segment_sources(&a, &r);
        r.todo = 1;
        render_frame_samples(&a, &r);
        TEST_ASSERT_TRUE(a.prng == rng && a.jit == jitter);

        a.tilt.a = 1;
        a.tilt.b = a.tilt.c = 0;
        r.done = SYNTH_SAMPLE_RATE / 100;
        r.AV_beg = r.AV_end = 1;
        b = a;
        q = r;
        q.AV_beg = q.AV_end = 0.5f;
        render_frame_samples(&a, &r);
        render_frame_samples(&b, &q);
        TEST_ASSERT_TRUE(fabsf(a.tilt.y1) > 1e-8f &&
                         fabsf(b.tilt.y1 - 0.5f * a.tilt.y1) < 1e-6f);
    }
    source_fixture(&a, &r, &pr, SYNTH_SOURCE_KLATT, 100);
    uint32_t rng = a.prng;
    r.AV_beg = r.AV_end = 0;
    r.todo = 1;
    render_frame_samples(&a, &r);
    TEST_ASSERT_TRUE(a.prng == rng && a.phase == 0);
    r.k = &synth_phones[PH_M];
    r.next_index = PH_N;
    segment_sources(&a, &r);
    TEST_ASSERT_TRUE(r.out_fade == 0);
    return 0;
}

static int test_source_shape_continuity(void)
{
    for (int source = SYNTH_SOURCE_KLATT; source <= SYNTH_SOURCE_LF; source++) {
        for (int change = 0; change < 3; change++) {
            struct synth a, b;
            SegRun r, q;
            SegPros pr, pq;
            source_fixture(&a, &r, &pr, source, 100);
            a.v.tilt = 15;
            a.prev_AV = r.AV_beg = r.AV_end;
            a.sounding = 1;
            r.todo = SYNTH_SAMPLE_RATE / 500;
            render_frame_samples(&a, &r);
            r.done += r.todo;
            b = a;
            q = r;
            pq = pr;
            pq.avd = change == 0 ? 0 : -8;
            q.pr = &pq;
            phoneme_setup(&b, &q, &pq, change == 1 ? SECONDARY : PRIMARY);
            segment_sources(&b, &q);
            q.AV_beg = q.AV_end = r.AV_end;
            int same = 1;
            for (int i = 0; i < SYNTH_SAMPLE_RATE / 1000; i++) {
                r.todo = q.todo = 1;
                render_frame_samples(&a, &r);
                render_frame_samples(&b, &q);
                r.done++;
                q.done++;
                same &= a.phase == b.phase && a.tilt.y1 == b.tilt.y1;
            }
            TEST_ASSERT_TRUE(same);
            for (int i = 0; i < SYNTH_SAMPLE_RATE / 50; i++) {
                r.todo = q.todo = 1;
                render_frame_samples(&a, &r);
                render_frame_samples(&b, &q);
                r.done++;
                q.done++;
            }
            TEST_ASSERT_TRUE(a.tilt.y1 != b.tilt.y1);
        }
    }
    return 0;
}

static int test_source_clock(void)
{
    struct synth whole, split;
    SegRun r, q;
    SegPros pr, pq;
    for (int source = SYNTH_SOURCE_KLATT; source <= SYNTH_SOURCE_LF; source++) {
        source_fixture(&whole, &r, &pr, source, 100);
        source_fixture(&split, &q, &pq, source, 100);
        whole.v.jitter = split.v.jitter = 2;
        whole.v.shimmer = split.v.shimmer = 1;
        int cut = SYNTH_SAMPLE_RATE * 13 / 1000;
        int same = 1;
        for (int i = 0; i < 2 * cut; i++) {
            r.done = i;
            q.done = i;
            if (i == cut) {
                split.prev_AV = q.AV_end;
                split.sounding = 1;
                phoneme_setup(&split, &q, &pq, SECONDARY);
                segment_sources(&split, &q);
            }
            if (i >= cut)
                q.done = i - cut;
            r.todo = q.todo = 1;
            render_frame_samples(&whole, &r);
            render_frame_samples(&split, &q);
            same &= whole.phase == split.phase && whole.prng == split.prng &&
                    whole.tilt.y1 == split.tilt.y1;
        }
        TEST_ASSERT_TRUE(same);

        source_fixture(&whole, &r, &pr, source, 100);
        r.todo = 1;
        render_frame_samples(&whole, &r);
        TEST_ASSERT_TRUE(whole.source_active && whole.phase > 0 &&
                         whole.tilt.y1 == 0);
        uint32_t rng = whole.prng;
        r.AV_beg = r.AV_end = 0;
        render_frame_samples(&whole, &r);
        TEST_ASSERT_TRUE(!whole.source_active && whole.phase == 0 &&
                         whole.prng == rng);
        r.AV_end = 1;
        r.done = 1;
        render_frame_samples(&whole, &r);
        TEST_ASSERT_TRUE(whole.source_active && whole.phase > 0 &&
                         whole.prng != rng);
    }
    return 0;
}

static int test_jitter_and_shimmer(void)
{
    struct voice v;
    synth_default_voice(&v);
    TEST_ASSERT_TRUE(v.jitter > 0 && v.jitter < 2 && v.shimmer > 0 &&
                     v.shimmer < 1);
    v.flutter = v.declination = 0;
    /* Breath noise moves the zero crossings used by cycles(). Check the
     * audible mix, then isolate the pulse for the quantitative ratio. */
    for (int isolated = 0; isolated <= 1; ++isolated) {
        double r0, s0, r1, s1;
        if (isolated)
            v.breath = 0;
        v.jitter = v.shimmer = 0;
        cycles(&v, &r0, &s0);
        v.jitter = 2;
        v.shimmer = 1;
        cycles(&v, &r1, &s1);
        printf("      held vowel (breath %.2f): jitter %.2f -> %.2f %%, "
               "shimmer %.2f -> %.2f %%\n",
               v.breath, r0, r1, s0, s1);
        TEST_ASSERT_TRUE(r1 > 2 * r0 && s1 > 2 * s0 + 0.5);
        if (isolated)
            TEST_ASSERT_TRUE(r1 > 3 * r0);
    }
    return 0;
}

static double window_db(int a, int b, double ref)
{
    double e = 0;
    int i;

    for (i = a; i < b; i++)
        e += (double)pcm[i] * pcm[i];
    return e > 0 ? 10 * log10(e / (b - a)) - 20 * log10(ref) : -99;
}

static double consonant_ms(const char *text, int *a, int *b, double *vowel)
{
    struct event ev[8];
    int m;

    synth_init(&syn, NULL);
    syn.on_phone = mark;
    synth_speak(&syn, ev, events(text, ev), pcm, sizeof pcm / sizeof pcm[0]);
    m = (seg0[2] + seg1[2]) / 2;
    *vowel = sqrt(pow(10, window_db(m - 320, m + 320, 1) / 10));
    *a = seg0[1];
    *b = seg1[1];
    return (seg1[1] - seg0[1]) * 1000.0 / SYNTH_SAMPLE_RATE;
}

static int test_voiceless_stops_are_aspirated(void)
{
    static const char *stop[] = {"AH0 P AA1 SIL", "AH0 T AA1 SIL",
                                 "AH0 K AA1 SIL"};
    double vowel, h, asp;
    int a, b, i, q = SYNTH_SAMPLE_RATE / 100;

    consonant_ms("AH0 HH AA1 SIL", &a, &b, &vowel);
    h = window_db(a + (b - a) / 4, b - (b - a) / 4, vowel);
    for (i = 0; i < 3; i++) {
        consonant_ms(stop[i], &a, &b, &vowel);

        struct utt u;
        SegPos p;
        Stop c;
        float burst, tail;
        utterance(stop[i], &u);
        analyse(&u, 1, &p);
        stop_context(&u, 1, u.ix[1], &c);
        stop_release(&synth_phones[u.ix[1]], &c, p.stress == UNSTRESSED, &burst,
                     &tail);
        int voice = b + (int)((burst + tail) * SYNTH_SR / 1000.0f);
        asp = window_db(voice - 3 * q, voice - q, vowel);
        printf("      %c aspiration %.1f dB re vowel, /h/ %.1f\n", stop[i][4],
               asp, h);
        TEST_ASSERT_TRUE(asp > h - 15);
    }
    return 0;
}

static int test_voiced_stops_have_no_silent_gap(void)
{
    static const char *stop[] = {"AH0 B AA1 SIL", "AH0 D AA1 SIL",
                                 "AH0 G AA1 SIL"};
    double vowel, quiet;
    int a, b, i, j, w = SYNTH_SAMPLE_RATE / 500;

    for (i = 0; i < 3; i++) {
        consonant_ms(stop[i], &a, &b, &vowel);
        for (quiet = 0, j = b - 8 * w; j < b; j += w)
            if (window_db(j, j + w, vowel) < quiet)
                quiet = window_db(j, j + w, vowel);
        TEST_ASSERT_TRUE(quiet > -60);
    }
    return 0;
}

static Stop stop_at(const char *text, int i, float *burst, float *asp)
{
    struct utt u;
    SegPos p;
    Stop c;

    utterance(text, &u);
    analyse(&u, i, &p);
    stop_context(&u, i, u.ix[i], &c);
    stop_release(&synth_phones[u.ix[i]], &c, p.stress == UNSTRESSED, burst,
                 asp);
    return c;
}

static int test_stops_before_consonants_are_not_aspirated(void)
{
    float b, a;

    stop_at("AE1 K T N AW1 SIL", 1, &b, &a);
    TEST_ASSERT_TRUE(b == 0 && a == 0);
    stop_at("IH1 T S AA1 N SIL", 1, &b, &a);
    TEST_ASSERT_TRUE(b > 0 && a == 0);
    stop_at("HH AA1 T D AO1 G SIL", 2, &b, &a);
    TEST_ASSERT_TRUE(b == 0 && a == 0);
    stop_at("AH0 T AA1 SIL", 1, &b, &a);
    TEST_ASSERT_TRUE(a >= 30);
    stop_at("T AA1 P SIL", 2, &b, &a);
    TEST_ASSERT_TRUE(b > 0 && a > 0);
    stop_at("T R IY1 SIL", 0, &b, &a);
    TEST_ASSERT_TRUE(a > 0);
    return 0;
}

static int test_rule_words_keep_full_vowels(void)
{
    TEST_ASSERT_TRUE(!words_find("ENTHRONE", dict));
    TEST_ASSERT_TRUE(strcmp(labels("enthrone"), "EH1 N TH R OW2 N SIL") == 0);
    TEST_ASSERT_TRUE(strstr(labels("about"), "AX0") != 0);
    return 0;
}

static float vowel_onset(const char *text, float f1_before, float d[3],
                         float shape[3])
{
    struct utt u;
    SegPos p;
    SegRun r;
    float b[3];

    utterance(text, &u);
    analyse(&u, 2, &p);
    memset(&r, 0, sizeof r);
    speak_look(&u, 2, p, u.ix[2], &r);
    r.stress = p.stress;
    r.ts[0] = r.ts[1] = r.ts[2] = 1;
    r.seg_ms = 200;
    synth_init(&syn, NULL);
    syn.inited = 1;
    syn.curr_F[0] = f1_before;
    seed_curr_formants(&syn, &r);
    shape_target(&r, d, b);
    memcpy(shape, d, sizeof(float) * 3);

    float voiced_at = 0.0f;
    if (p.prev >= 0) {
        Stop c;
        SegPos pp;
        float burst, asp;
        analyse(&u, p.prev, &pp);
        stop_context(&u, p.prev, u.ix[p.prev], &c);
        if (release_follows(&u, p.prev, &c)) {
            stop_release(&synth_phones[u.ix[p.prev]], &c,
                         pp.stress == UNSTRESSED, &burst, &asp);
            voiced_at = burst + asp;
        }
    }
    coarticulate(&r, d, voiced_at, r.seg_ms - voiced_at);
    return syn.curr_F[0];
}

static int test_f1_at_stop_release(void)
{
    float d[3], s[3], f1;

    f1 = vowel_onset("AH0 D AA1 SIL", 220, d, s);
    TEST_ASSERT_TRUE(f1 == 220 && d[0] < s[0]);
    f1 = vowel_onset("AH0 T AA1 SIL", 450, d, s);
    TEST_ASSERT_TRUE(f1 == synth_phones[PH_AA].f1 && d[0] == s[0]);
    f1 = vowel_onset("AH0 M AA1 SIL", 535, d, s);
    TEST_ASSERT_TRUE(f1 == 535 && d[0] == s[0]);
    vowel_onset("AH0 HH AA1 SIL", 780, d, s);
    TEST_ASSERT_TRUE(d[0] == s[0] && d[1] == s[1] && d[2] == s[2]);
    return 0;
}

static int test_raw_burst_gate(void)
{
    static const char *stop[] = {"AH0 P AA1 SIL", "AH0 T AA1 SIL",
                                 "AH0 K AA1 SIL"};
    float burst, asp, gv, gf, gh, seg = 150, t_b;

    for (int i = 0; i < 3; i++) {
        stop_at(stop[i], 1, &burst, &asp);
        t_b = seg - burst - asp;
        source_gates(t_b + 1000.0f / SYNTH_SAMPLE_RATE, seg, 1, 0, burst, 0,
                     asp, 0, 0, &gv, &gf, &gh);
        TEST_ASSERT_TRUE(gf > 0.95f);
    }
    return 0;
}

static int test_final_frication_is_not_faded(void)
{
    double vowel, first, last;
    int a, b, q;

    consonant_ms("SIL S AA1 S SIL", &a, &b, &vowel);
    q = (b - a) / 4;
    first = window_db(a + q, b - q, 1);
    a = seg0[3];
    b = seg1[3];
    q = (b - a) / 4;
    last = window_db(a + q, b - q, 1);
    printf("      phrase-final /s/ %.1f dB re initial /s/\n", last - first);
    TEST_ASSERT_TRUE(last - first > -3);
    return 0;
}

static int test_weak_fricative_levels_match_jongman(void)
{
    double f = level_re_vowel("AA1 F AA1 SIL"),
           th = level_re_vowel("AA1 TH AA1 SIL");

    printf("      re vowel: /f/ %.1f dB, /th/ %.1f dB (Jongman 2000: -20.8, "
           "-21.9)\n",
           f, th);
    TEST_ASSERT_TRUE(f > -23.8 && f < -17.8);
    TEST_ASSERT_TRUE(th > -24.9 && th < -18.9);
    return 0;
}

static int test_unstressed_vowels_keep_their_quality(void)
{
    SegRun r;
    float d[3], b[3];

    memset(&r, 0, sizeof r);
    r.next_index = r.prev_index = -1;
    r.stress = UNSTRESSED;
    r.total_dur = 100;
    r.k = &synth_phones[PH_IY];
    shape_target(&r, d, b);
    TEST_ASSERT_TRUE(d[0] == synth_phones[PH_IY].f1 &&
                     d[1] == synth_phones[PH_IY].f2);
    r.k = &synth_phones[PH_AH];
    shape_target(&r, d, b);
    TEST_ASSERT_TRUE(d[1] != synth_phones[PH_AH].f2);
    return 0;
}

static int test_word_boundaries(void)
{
    struct utt u;
    struct event ev[16];
    float b, this_pot, the_spot;
    Stop c;

    stop_at("DH IH1 S #P AA1 T SIL", 3, &b, &this_pot);
    stop_at("DH AX0 #S P AA1 T SIL", 3, &b, &the_spot);
    TEST_ASSERT_TRUE(this_pot > the_spot);
    c = stop_at("N AY1 T #R EY1 T SIL", 2, &b, &b);
    TEST_ASSERT_TRUE(!c.tr_affric && c.coda);
    c = stop_at("N AY1 T R EY2 T SIL", 2, &b, &b);
    TEST_ASSERT_TRUE(c.tr_affric);
    TEST_ASSERT_TRUE(near(rules_of("S IY1 #S AE1 M SIL", 1).r9, 1.06f) &&
                     near(rules_of("S IY1 S AE1 M SIL", 1).r9, 0.91f));
    utterance("G EH1 T #AW1 T SIL", &u);
    TEST_ASSERT_TRUE(u.ix[2] == DX);
    utterance("G EH1 T AW1 T SIL", &u);
    TEST_ASSERT_TRUE(u.ix[2] == PH_T);
    utterance("P L IY1 Z #S EH1 T SIL", &u);
    TEST_ASSERT_TRUE(u.ix[3] == PH_Z);
    utterance("P L IY1 Z S EH1 T SIL", &u);
    TEST_ASSERT_TRUE(u.ix[3] == PH_S);
    text_to_phonemes("this pot", ev, 16);
    TEST_ASSERT_TRUE(ev[0].word_start && !ev[2].word_start && ev[3].word_start);
    prepare(ev, text_to_phonemes("Please set", ev, 16), &u);
    TEST_ASSERT_TRUE(u.ix[3] == PH_Z && u.ws[4]);
    return 0;
}

static struct utt pu;
static SegPros ppr[SYNTH_MAX_SEQ];
static SegPos ppos;
static SegRun prun;

static void probe_prosody(struct utt *u, int pitch, SegPros *pr)
{
    struct voice v;
    synth_default_voice(&v);
    v.pitch = pitch;
    plan_prepared(&v, u, pr);
}

static void probe_seg(const char *text, int seg)
{
    struct voice v;

    synth_default_voice(&v);
    utterance(text, &pu);
    plan_prepared(&v, &pu, ppr);
    analyse(&pu, seg, &ppos);
    synth_plan_segment(&pu, seg, &prun);
    prun.pr = &ppr[seg];
}

static float tracked_f2_at(const char *text, int seg, float frac)
{
    SegRun release = {0};
    synth_init(&syn, NULL);
    for (int i = 0; i <= seg; i++) {
        probe_seg(text, i);
        if (i < seg) {
            render_phoneme(&syn, &prun, &ppr[i], ppos.stress, &release);
            continue;
        }
        if (!phoneme_setup(&syn, &prun, &ppr[i], ppos.stress))
            return -1;
        float span = prun.seg_ms;
        if (prun.is_plos && !prun.is_affric)
            span -= prun.burst_ms + prun.asp_ms;
        int target = (int)(frac * span * SYNTH_SR / 1000.0f);
        while (prun.done < target) {
            prun.todo = SYNTH_FRAME;
            if (prun.done + prun.todo > target)
                prun.todo = target - prun.done;
            frame_shape(&syn, &prun, NULL);
            prun.done += prun.todo;
        }
        return syn.curr_F[1];
    }
    return -1;
}

static void frame_target_pair(const char *text, int seg, float before[3],
                              float after[3])
{
    float b[3];

    probe_seg(text, seg);
    prun.seg_ms = 100;
    prun.total_dur = 100 * SYNTH_SR / 1000;
    prun.done = prun.total_dur / 2;
    shape_target(&prun, before, b);
    memcpy(after, before, 3 * sizeof(float));
    apply_substrate(&prun, after);
}

static int test_substrate_glides_between_vowels(void)
{
    float s[3], e[3];

    probe_seg("AY1 Z AH0", 1);
    prun.done = 0;
    vowel_substrate(&prun, s);
    TEST_ASSERT_TRUE(near(s[1], synth_phones[PH_AY].e2));
    prun.done = prun.run_len;
    vowel_substrate(&prun, e);
    TEST_ASSERT_TRUE(e[1] < s[1]);

    probe_seg("AA1 Z AH0", 1);
    prun.done = 0;
    vowel_substrate(&prun, s);
    TEST_ASSERT_TRUE(near(s[1], synth_phones[PH_AA].f2));
    return 0;
}

static int test_substrate_locus_blend_for_labials(void)
{
    float iy = tracked_f2_at("IY1 B IY1", 1, 0.5f);
    float uw = tracked_f2_at("UW1 B UW1", 1, 0.5f);

    printf("      mid-closure tracked F2: /b/ after IY %.0f Hz, after UW "
           "%.0f Hz\n",
           iy, uw);
    TEST_ASSERT_TRUE(iy - uw >= 300);
    return 0;
}

static int test_substrate_hh_glides_between_vowels(void)
{
    float f25 = tracked_f2_at("AA1 HH IY1", 1, 0.25f);
    float f75 = tracked_f2_at("AA1 HH IY1", 1, 0.75f);

    printf("      tracked F2 inside /h/: %.0f Hz at 25%%, %.0f Hz at 75%%\n",
           f25, f75);
    TEST_ASSERT_TRUE(f75 > f25);
    return 0;
}

static int test_substrate_leaves_other_consonants_alone(void)
{
    static const char *text[] = {"IY1 L UW1",  "IY1 R UW1", "IY1 W UW1",
                                 "IY1 Y UW1",  "IY1 K UW1", "IY1 G UW1",
                                 "IY1 NG UW1", "IY1 SH UW1"};
    static const char *name[] = {"L", "R", "W", "Y", "K", "G", "NG", "SH"};

    int bad = 0;

    for (int i = 0; i < 8; i++) {
        float before[3], after[3];
        int same = 1;

        frame_target_pair(text[i], 1, before, after);
        if (!strcmp(name[i], "NG")) {
            TEST_ASSERT_TRUE(near(before[0], after[0]));
            TEST_ASSERT_TRUE(!near(before[1], after[1]) &&
                             !near(before[2], after[2]));
            continue;
        }
        for (int n = 0; n < 3; n++)
            same &= near(after[n], before[n]);
        if (!same) {
            printf("      %s frame target moved by the substrate\n", name[i]);
            bad++;
        }
    }
    TEST_ASSERT_TRUE(!bad);
    return 0;
}

static int test_transition_runs_during_aspiration(void)
{
    struct utt u;
    SegPos p;
    SegRun r;
    const PhoneK80 *sh;
    float d[3], s[3], b[3], p2, p3, bs, as;

    vowel_onset("AH0 T AA1 SIL", 450, d, s);
    locus_f23(&synth_phones[PH_T], s[1], 0, &p2, &p3);
    TEST_ASSERT_TRUE(fabs(d[1] - s[1]) < 0.25 * fabs(p2 - s[1]));
    vowel_onset("AH0 D AA1 SIL", 220, d, s);
    locus_f23(&synth_phones[PH_D], s[1], 0, &p2, &p3);
    TEST_ASSERT_TRUE(fabs(d[1] - s[1]) > 0.25 * fabs(p2 - s[1]));
    utterance("AH0 T AA1 SIL", &u);
    analyse(&u, 1, &p);
    memset(&r, 0, sizeof r);
    speak_look(&u, 1, p, u.ix[1], &r);
    r.stress = p.stress;
    r.is_plos = 1;
    r.seg_ms = 100;
    stop_release(r.k, &r.c, p.stress == UNSTRESSED, &r.burst_ms, &r.asp_ms);
    sh = shape_target(&r, d, b);
    probe_stop_shape(&r, d, &sh, r.seg_ms - r.asp_ms / 2, &bs, &as);
    TEST_ASSERT_TRUE(d[1] < synth_phones[PH_T].f2 &&
                     d[1] > synth_phones[PH_AA].f2);
    return 0;
}

static double pulse_alternation(const struct voice *v, const char *text,
                                int seg)
{
    struct event ev[16];
    double c = exp(-2 * SYNTH_PI * 400.0 / SYNTH_SAMPLE_RATE), y1 = 0, y2 = 0;
    double prev = 0, peak = 0, amp[64], d = 0, sum = 0;
    int i, n = 0, end;

    synth_init(&syn, v);
    syn.on_phone = mark;
    synth_speak(&syn, ev, events(text, ev), pcm, sizeof pcm / sizeof pcm[0]);
    end = seg0[seg] + SYNTH_SAMPLE_RATE / 25;
    for (i = seg0[seg] - SYNTH_SAMPLE_RATE / 50; i < end; i++) {
        y1 = (1 - c) * pcm[i] + c * y1;
        y2 = (1 - c) * y1 + c * y2;
        if (y2 > peak)
            peak = y2;
        if (prev < 0 && y2 >= 0) {
            if (i > seg0[seg] && n < 64)
                amp[n++] = peak;
            peak = 0;
        }
        prev = y2;
    }
    for (i = 1; i < n; i++) {
        d += fabs(amp[i] - amp[i - 1]);
        sum += amp[i];
    }
    return n > 1 ? d / sum : 0;
}

static int test_word_initial_vowel_is_laryngealized(void)
{
    struct utt u;
    SegPos p;
    SegRun r;
    struct voice v;
    synth_default_voice(&v);
    for (int isolated = 0; isolated <= 1; ++isolated) {
        /* Separate regular changes in pulse amplitude from random noise. */
        if (isolated)
            v.breath = v.jitter = v.shimmer = v.flutter = 0;
        double creak = pulse_alternation(&v, "S IY1 #IY1 V SIL", 2);
        double plain = pulse_alternation(&v, "S IY1 IY1 V SIL", 2);
        printf("      vowel onset (breath %.2f): see Eve %.2f, one word %.2f\n",
               v.breath, creak, plain);
        TEST_ASSERT_TRUE(creak > 2 * plain && creak > plain + 0.1);
        if (isolated)
            TEST_ASSERT_TRUE(creak > 2 * plain + 0.1);
    }
    utterance("DH IH1 S #AE1 P SIL", &u);
    analyse(&u, 3, &p);
    memset(&r, 0, sizeof r);
    speak_look(&u, 3, p, u.ix[3], &r);
    TEST_ASSERT_TRUE(!r.creak);
    return 0;
}

static int test_formants_stay_ordered(void)
{
    struct voice v;
    struct event ev[4];

    synth_default_voice(&v);
    v.f4 = 3500;
    v.f5 = 3000;
    synth_init(&syn, &v);
    synth_speak(&syn, ev, events("AA1 SIL", ev), pcm,
                sizeof pcm / sizeof pcm[0]);
    TEST_ASSERT_TRUE(syn.curr_F[4] >= syn.curr_F[3] + Shape.min_gap - 1);
    return 0;
}

static double band_db(int t0, int n, double lo, double hi)
{
    double e = 0, re, im;
    int i;

    for (double f = lo; f <= hi; f += 25) {
        re = im = 0;
        for (i = 0; i < n; i++) {
            re += pcm[t0 + i] * cos(2 * SYNTH_PI * f * i / SYNTH_SAMPLE_RATE);
            im -= pcm[t0 + i] * sin(2 * SYNTH_PI * f * i / SYNTH_SAMPLE_RATE);
        }
        e += re * re + im * im;
    }
    return 10 * log10(e + 1e-30);
}

static int test_word_final_z_voicing(void)
{
    struct event ev[8];
    int win = SYNTH_SAMPLE_RATE / 50;
    double z, s;

    synth_init(&syn, NULL);
    syn.on_phone = mark;
    synth_speak(&syn, ev, events("P L IY1 Z #S EH1 T SIL", ev), pcm,
                sizeof pcm / sizeof pcm[0]);
    z = band_db((seg0[3] + seg1[3] - win) / 2, win, 100, 800);
    s = band_db((seg0[4] + seg1[4] - win) / 2, win, 100, 800);
    printf("      please set: word-final /z/ low-band %+.1f dB re /s/\n",
           z - s);
    TEST_ASSERT_TRUE(z - s >= 12.0);
    return 0;
}

static double stop_vot_ms(const char *text, float *burst, float *asp,
                          double *closure_db, double *vowel_db)
{
    struct event ev[8];
    struct utt u;
    SegPos p;
    Stop c;
    double vl = 0, clo = 0;
    int va, vb, rel, onset = -1, t, i, k = 0, n = 0, hop, win;

    utterance(text, &u);
    analyse(&u, 1, &p);
    stop_context(&u, 1, u.ix[1], &c);
    stop_release(&synth_phones[u.ix[1]], &c, p.stress == UNSTRESSED, burst,
                 asp);

    synth_init(&syn, NULL);
    syn.on_phone = mark;
    synth_speak(&syn, ev, events(text, ev), pcm, sizeof pcm / sizeof pcm[0]);
    va = seg0[2];
    vb = seg1[2];
    int overlap = release_follows(&u, 1, &c);
    int release = (int)((*burst + *asp) * SYNTH_SAMPLE_RATE / 1000.0f);
    rel = overlap ? seg1[1] : seg1[1] - release;
    if (overlap)
        va += release;
    win = SYNTH_SAMPLE_RATE / 400;
    hop = SYNTH_SAMPLE_RATE / 2000;
    for (t = va + (vb - va) / 2; t + win <= vb; t += win / 2) {
        vl += band_db(t, win, 60, 800);
        n++;
    }
    vl = n ? vl / n : 0;
    *vowel_db = vl;
    for (t = seg0[1] + 5 * SYNTH_SAMPLE_RATE / 1000;
         t + win < rel - 2 * SYNTH_SAMPLE_RATE / 1000; t += hop) {
        clo += band_db(t, win, 60, 800);
        k++;
    }
    *closure_db = k ? clo / k : -300;
    for (t = va;
         t + 4 * hop + win <= vb && t < va + 60 * SYNTH_SAMPLE_RATE / 1000;
         t += hop) {
        int ok = 1;
        for (i = 0; i < 4; i++)
            if (band_db(t + i * hop, win, 60, 800) < vl - 9) {
                ok = 0;
                break;
            }
        if (ok) {
            onset = t;
            break;
        }
    }
    return onset >= 0 ? (onset - rel) * 1000.0 / SYNTH_SAMPLE_RATE : -1;
}

static int test_stop_vot_and_closure_voicing(void)
{
    static const char *stop[] = {"AH0 P AA1 SIL", "AH0 T AA1 SIL",
                                 "AH0 K AA1 SIL", "AH0 B AA1 SIL",
                                 "AH0 D AA1 SIL", "AH0 G AA1 SIL"};
    static const char nm[] = {'P', 'T', 'K', 'B', 'D', 'G'};
    static const float lo[] = {50, 60, 70, 1, 5, 20};
    static const float hi[] = {80, 90, 100, 20, 25, 35};
    float burst, asp;
    double vot[6], clo[6], vdb[6];
    int i;

    for (i = 0; i < 6; i++) {
        vot[i] = stop_vot_ms(stop[i], &burst, &asp, &clo[i], &vdb[i]);
        printf("      %c VOT %.1f ms (Lisker & Abramson 1964: %g to %g), "
               "closure %+.1f dB re vowel\n",
               nm[i], vot[i], lo[i], hi[i], clo[i] - vdb[i]);
        if (i < 3)
            TEST_ASSERT_TRUE(clo[i] - vdb[i] < -50);
        else
            TEST_ASSERT_TRUE(clo[i] - vdb[i] > -40);
    }
    TEST_ASSERT_TRUE(vot[1] >= 60 && vot[1] <= 90);
    TEST_ASSERT_TRUE(vot[2] >= 70 && vot[2] <= 100);
    TEST_ASSERT_TRUE(vot[3] >= 1 && vot[3] <= 20);
    TEST_ASSERT_TRUE(vot[4] >= 5 && vot[4] <= 25);
    return 0;
}

static int test_velar_burst_before_front_vowel(void)
{
    double vowel, f2, f3;
    float burst, asp;
    int a, b, t0, n;

    stop_at("AH0 K IY1 SIL", 1, &burst, &asp);
    consonant_ms("AH0 K IY1 SIL", &a, &b, &vowel);
    t0 = b;
    n = (int)(burst * SYNTH_SAMPLE_RATE / 1000);
    f2 = band_db(t0, n, 1600, 2500);
    f3 = band_db(t0, n, 2700, 3400);
    printf("      K before IY burst: F3 band %+.1f dB re F2 band\n", f3 - f2);
    TEST_ASSERT_TRUE(f3 > f2);
    return 0;
}

static int test_phrase_tunes(void)
{
    static const int want[] = {TUNE_CONTINUE, TUNE_FALL, TUNE_RISE, TUNE_FALL};
    struct event ev[32];
    struct utt u;
    SegPros pr[8];
    float end[3];
    int i, n, k = 0, ok = 1;

    n = text_to_phonemes("Yes, no. Why? Go", ev, 32);
    for (i = 0; i < n; i++)
        if (ev[i].ph == PH_SIL)
            ok &= k < 4 && ev[i].tune == want[k++];
    TEST_ASSERT_TRUE(ok && k == 4);
    utterance("AA1 SIL,", &u);
    TEST_ASSERT_TRUE(segment_duration(&u, 1) == synth_pros.pause_continue);
    utterance("AA1 SIL", &u);
    TEST_ASSERT_TRUE(segment_duration(&u, 1) == synth_pros.pause_stop);
    utterance("M AA1 SIL", &u);
    probe_prosody(&u, 165, pr);
    end[0] = pr[1].f0b;
    utterance("M AA1 SIL,", &u);
    probe_prosody(&u, 165, pr);
    end[1] = pr[1].f0b;
    utterance("M AA1 SIL?", &u);
    probe_prosody(&u, 165, pr);
    end[2] = pr[1].f0b;
    TEST_ASSERT_TRUE(end[0] < end[1] && end[1] < end[2]);
    return 0;
}

static int test_phrase_emphasis(void)
{
    struct utt u;
    SegPros pr[16];
    float strong = 185 * synth_pros.accent;
    float weak = strong / (1 + 2 * synth_pros.accent_k);
    utterance("AA1 M IY1 D EH1 AX0 SIL B IY1 SIL", &u);
    for (int tune = TUNE_FALL; tune <= TUNE_RISE; ++tune) {
        u.tune[6] = tune;
        probe_prosody(&u, 185, pr);
        int late = tune == TUNE_FALL;
        TEST_ASSERT_TRUE(near(pr[0].imp, late ? weak : strong));
        TEST_ASSERT_TRUE(near(pr[2].imp, strong / (1 + synth_pros.accent_k)));
        TEST_ASSERT_TRUE(near(pr[4].imp, late ? strong : weak));
        TEST_ASSERT_TRUE(pr[5].imp == 0 && near(pr[8].imp, strong));
    }
    utterance("AH0 SIL S SIL", &u);
    probe_prosody(&u, 185, pr);
    TEST_ASSERT_TRUE(pr[0].imp == 0 && pr[2].imp == 0);
    return 0;
}

static int test_modal_vowel_timing(void)
{
    for (int source = SYNTH_SOURCE_KLATT; source <= SYNTH_SOURCE_LF; ++source) {
        SegRun r;
        SegPros pr;
        source_fixture(&syn, &r, &pr, source, 185);
        float base = syn.v.oq * 0.01f;
        /* AA has a 553 Hz F1/F2 gap. */
        float scale = 0.62f + 0.10f * 347 / 350;
        TEST_ASSERT_TRUE(near(r.open_quotient, source == SYNTH_SOURCE_KLATT
                                                   ? scale * base
                                                   : base));
        r.k = &synth_phones[PH_IY];
        TEST_ASSERT_TRUE(phoneme_setup(&syn, &r, &pr, SECONDARY));
        TEST_ASSERT_TRUE(near(r.open_quotient, source == SYNTH_SOURCE_KLATT
                                                   ? 0.80f * base
                                                   : base));
        r.k = &synth_phones[PH_Z];
        TEST_ASSERT_TRUE(phoneme_setup(&syn, &r, &pr, SECONDARY));
        TEST_ASSERT_TRUE(near(r.open_quotient, base));
    }
    return 0;
}

static int test_final_t_release(void)
{
    Stop c = {.coda = 1, .coda_th = 1};
    float b, a;
    stop_budget(&synth_phones[PH_T], &c, 0, 0, &b, &a);
    TEST_ASSERT_TRUE(a == synth_allo.coda_t_asp);
    stop_budget(&synth_phones[PH_T], &c, 0, 1, &b, &a);
    TEST_ASSERT_TRUE(b == synth_allo.burst_t && a == 38);
    SegRun r = {.k = &synth_phones[PH_T],
                .c = c,
                .phrase_final = 1,
                .seg_ms = 32 + b + a,
                .burst_ms = b,
                .asp_ms = a};
    r.air.at_release = r.air.pressure = 1;
    float gv = 0, af = 1, ah = 1;
    oral_flow(&r, 32, &gv, &af, &ah);
    TEST_ASSERT_TRUE(af == 0);
    af = ah = 1;
    oral_flow(&r, 34, &gv, &af, &ah);
    TEST_ASSERT_TRUE(af > 1 && ah > 1);
    af = ah = 1;
    oral_flow(&r, r.seg_ms - 1, &gv, &af, &ah);
    TEST_ASSERT_TRUE(ah < 0.01f);
    c.unreleased = 1;
    stop_budget(&synth_phones[PH_T], &c, 0, 1, &b, &a);
    TEST_ASSERT_TRUE(b == 0 && a == 0);
    return 0;
}

static int test_phrase_prominence(void)
{
    struct utt u;
    SegPros pr[16];
    utterance("AA1 M IY1 D EH1 SIL AA1 M IY1 D EH1 SIL? AA1 SIL", &u);
    probe_prosody(&u, 185, pr);
    TEST_ASSERT_TRUE(pr[0].dur < segment_duration(&u, 0));
    TEST_ASSERT_TRUE(pr[4].dur > segment_duration(&u, 4));
    TEST_ASSERT_TRUE(pr[6].dur > segment_duration(&u, 6));
    TEST_ASSERT_TRUE(pr[12].dur == segment_duration(&u, 12));
    TEST_ASSERT_TRUE(pr[0].f0a > pr[6].f0a && pr[4].f0b < pr[10].f0b);
    u.tune[0] = u.tune[2] = TUNE_FOCUS;
    probe_prosody(&u, 185, pr);
    TEST_ASSERT_TRUE(pr[0].dur < segment_duration(&u, 0));
    TEST_ASSERT_TRUE(pr[2].dur > segment_duration(&u, 2));
    TEST_ASSERT_TRUE(pr[4].imp < 0.5f * pr[2].imp);
    TEST_ASSERT_TRUE(pr[6].dur > segment_duration(&u, 6));
    return 0;
}

static int test_gesture_timing(void)
{
    StopTiming closed = stop_timing(30, 0, 0);
    TEST_ASSERT_TRUE(closed.release == 30 && closed.burst == 0 &&
                     closed.aspiration == 0);
    StopTiming t = stop_timing(20, 5, 35);
    TEST_ASSERT_TRUE(t.release == 0 && t.burst == 2.5f &&
                     t.aspiration == 17.5f);
    OralGesture last = oral_gesture(0);
    TEST_ASSERT_TRUE(last.jaw == 0 && last.tongue == 0);
    for (int i = 1; i <= 100; i++) {
        OralGesture g = oral_gesture(i / 100.0f);
        TEST_ASSERT_TRUE(g.jaw >= last.jaw && g.tongue >= last.tongue);
        if (i == 50)
            TEST_ASSERT_TRUE(g.tongue > g.jaw);
        last = g;
    }
    TEST_ASSERT_TRUE(last.jaw == 1 && last.tongue == 1);
    return 0;
}

static int test_phonation_timing(void)
{
    SegRun r = {0};
    r.k = &synth_phones[PH_EH];
    r.render_dur = SYNTH_SAMPLE_RATE / 5;
    r.prev_index = PH_S;
    Phonation s = phonation_onset(&r);
    r.prev_index = PH_Z;
    Phonation z = phonation_onset(&r);
    TEST_ASSERT_TRUE(s.rise_ms > z.rise_ms && z.rise_ms > 0);
    TEST_ASSERT_TRUE(s.opening > z.opening && z.opening > 0);
    r.prev_index = -1;
    TEST_ASSERT_TRUE(phonation_onset(&r).rise_ms == 0);
    r.prev_index = PH_P;
    r.voice_start = SYNTH_SAMPLE_RATE / 20;
    TEST_ASSERT_TRUE(phonation_onset(&r).rise_ms > 0);
    r.voice_start = r.render_dur - 1;
    TEST_ASSERT_TRUE(phonation_onset(&r).rise_ms == 0);
    return 0;
}

static int test_velum_motion(void)
{
    SegRun r = {0};
    r.k = &synth_phones[PH_AE];
    r.seg_ms = 100;
    r.prev_index = r.next_index = -1;
    TEST_ASSERT_TRUE(velum_opening(&r, 0, 100) == 0);
    r.prev_index = PH_N;
    r.next_index = PH_M;
    TEST_ASSERT_TRUE(velum_opening(&r, 0, 100) == 1);
    TEST_ASSERT_TRUE(near(velum_opening(&r, 16, 84), 0.5f));
    TEST_ASSERT_TRUE(velum_opening(&r, 50, 50) == 0);
    TEST_ASSERT_TRUE(near(velum_opening(&r, 87, 13), 0.5f));
    TEST_ASSERT_TRUE(velum_opening(&r, 100, 0) == 1);
    r.seg_ms = 12;
    TEST_ASSERT_TRUE(velum_opening(&r, 6, 6) > 0);
    r.k = &synth_phones[PH_NG];
    TEST_ASSERT_TRUE(velum_opening(&r, 6, 6) == 1);
    return 0;
}

static int test_pressure_release(void)
{
    SegRun r = {0};
    r.k = &synth_phones[PH_P];
    r.phrase_final = 1;
    r.seg_ms = 72;
    r.burst_ms = 5;
    r.asp_ms = 35;
    double area = 0, magnitude = 0;
    for (int i = 0; i < 0.072f * SYNTH_SR; ++i) {
        float ms = i * 1000.0f / SYNTH_SR;
        float gv = 0, af = 1, ah = 1, before = r.air.pressure;
        float pulse = oral_flow(&r, ms, &gv, &af, &ah);
        TEST_ASSERT_TRUE(r.air.pressure >= 0 && r.air.pressure <= 1);
        TEST_ASSERT_TRUE(ms < 32 ? r.air.pressure >= before
                                 : r.air.pressure <= before);
        if (ms < 32 || ms >= 50)
            TEST_ASSERT_TRUE(pulse == 0);
        area += pulse;
        magnitude += fabs(pulse);
    }
    TEST_ASSERT_TRUE(magnitude > 0 && fabs(area) < 0.0001 * magnitude);
    TEST_ASSERT_TRUE(r.air.at_release > 0.9f && r.air.pressure < 0.01f);
    float gv = 0, af = 1, ah = 1;
    r.phrase_final = 0;
    TEST_ASSERT_TRUE(oral_flow(&r, 36, &gv, &af, &ah) == 0);
    r.phrase_final = r.c.unreleased = 1;
    TEST_ASSERT_TRUE(oral_flow(&r, 36, &gv, &af, &ah) == 0);
    r.k = &synth_phones[PH_B];
    gv = 1;
    TEST_ASSERT_TRUE(oral_flow(&r, 10, &gv, &af, &ah) == 0 && gv < 1);
    return 0;
}

static int test_focus_and_motion(void)
{
    struct utt u;
    SegPros plain[8], marked[8];
    utterance("AA1 M IY0 D EH1 SIL?", &u);
    probe_prosody(&u, 185, plain);
    u.tune[2] = TUNE_FOCUS;
    probe_prosody(&u, 185, marked);
    TEST_ASSERT_TRUE(marked[2].imp == plain[0].imp && marked[0].imp == 0);
    TEST_ASSERT_TRUE(marked[4].f0b == plain[4].f0b && u.st[2] == UNSTRESSED);
    TEST_ASSERT_TRUE(marked[2].dur > plain[2].dur &&
                     marked[2].dur <= plain[2].dur + 36);
    TEST_ASSERT_TRUE(marked[4].imp < plain[4].imp);
    TEST_ASSERT_TRUE(marked[2].avd > plain[2].avd);
    TEST_ASSERT_TRUE(marked[0].dur < plain[0].dur);
    TEST_ASSERT_TRUE(marked[5].dur == plain[5].dur);
    TEST_ASSERT_TRUE(accent_envelope(0) == 0 && accent_envelope(1) == 0);
    TEST_ASSERT_TRUE(near(accent_envelope(0.32f), 1) &&
                     accent_envelope(0.65f) < 0.6f);
    float v = 0, w = 0;
    float one = gesture_step(600, &v, 1200, 1, 0.2f);
    float half = gesture_step(600, &w, 1200, 0.5f, 0.2f);
    float two = gesture_step(half, &w, 1200, 0.5f, 0.2f);
    TEST_ASSERT_TRUE(600 < half && half < two && two < 1200 && w > 0);
    TEST_ASSERT_TRUE(fabsf(one - two) < 0.001f && fabsf(v - w) < 0.001f);
    return 0;
}

static int test_friction_and_pressure_carry(void)
{
    const char *cases[] = {"S EH1 SIL",  "Z EH1 SIL", "SH EH1 SIL",
                           "ZH EH1 SIL", "F EH1 SIL", "TH EH1 SIL"};
    for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
        struct utt u;
        SegPros pr[3];
        struct event ev[3];
        SegRun r, release = {0};
        synth_init(&syn, NULL);
        events(cases[i], ev);
        synth_plan_utterance(&syn.v, ev, 3, &u, pr);
        synth_plan_segment(&u, 0, &r);
        render_phoneme(&syn, &r, pr, r.stress, &release);
        float pressure = syn.motion.pressure;
        TEST_ASSERT_TRUE(pressure > 0.3f && pressure < 0.7f);
        synth_plan_segment(&u, 1, &r);
        TEST_ASSERT_TRUE(phoneme_setup(&syn, &r, pr + 1, r.stress));
        segment_sources(&syn, &r);
        int voiced = ev[0].ph == PH_Z || ev[0].ph == PH_ZH;
        float expected = voiced ? 16.25f : 26.25f;
        TEST_ASSERT_TRUE(r.tail_ms == expected);
        TEST_ASSERT_TRUE(r.tail_gain[5] != 0 || r.tail_ab != 0);
        r.todo = SYNTH_FRAME;
        frame_shape(&syn, &r, NULL);
        render_frame_samples(&syn, &r);
        TEST_ASSERT_TRUE(syn.motion.pressure > pressure * 0.7f &&
                         syn.motion.pressure < pressure);
        synth_plan_segment(&u, 2, &r);
        render_phoneme(&syn, &r, pr + 2, r.stress, &release);
        TEST_ASSERT_TRUE(syn.motion.pressure == 0 && syn.motion.opening == 0 &&
                         syn.motion.velum == 0 && syn.motion.velocity[1] == 0);
    }
    return 0;
}

static int test_labial_transients(void)
{
    struct voice v;
    tts_voice_from_controls(&v, NULL);
    const char *words[] = {"a bear", "a pear", "sip", "zip"};
    for (int j = 0; j < 4; ++j) {
        struct event ev[8];
        struct utt u;
        SegPros pr[8];
        int n = text_to_phonemes(words[j], ev, 8);
        TEST_ASSERT_TRUE(n == 5 || n == 4);
        int count = synth_plan_utterance(&v, ev, n, &u, pr);
        synth_init(&syn, &v);
        TEST_ASSERT_TRUE(
            synth_speak(&syn, ev, n, pcm, sizeof pcm / sizeof pcm[0]) == count);
        int span = SYNTH_SAMPLE_RATE / 200;
        int start = j == 0 ? u.offset[2] - span : u.offset[2];
        if (j >= 2) {
            SegRun p;
            synth_plan_segment(&u, 2, &p);
            TEST_ASSERT_TRUE(phoneme_setup(&syn, &p, pr + 2, p.stress));
            start =
                u.offset[3] - (int)((p.burst_ms + p.asp_ms) * SYNTH_SR / 1000);
        }
        int peak = 0;
        for (int i = start; i < start + span; ++i) {
            int delta = pcm[i] - pcm[i - 1];
            if (delta < 0)
                delta = -delta;
            if (delta > peak)
                peak = delta;
        }
        /* Keep the release audible. Silence would also pass a step limit. */
        TEST_ASSERT_TRUE(mid_rms(start, start + span) > 60 && peak > 0);
        if (SYNTH_SAMPLE_RATE == 22050)
            TEST_ASSERT_TRUE(peak < (j < 2 ? 850 : 200));
    }
    return 0;
}

static int test_liquid_context(void)
{
    struct utt u;
    SegPros pr[8];
    utterance("B EH1 R SIL", &u);
    probe_prosody(&u, 185, pr);
    TEST_ASSERT_TRUE(pr[1].dur < segment_duration(&u, 1) && pr[1].dur >= 95);
    TEST_ASSERT_TRUE(pr[2].dur < segment_duration(&u, 2) && pr[2].dur >= 80);
    utterance("S EH1 L SIL", &u);
    probe_prosody(&u, 185, pr);
    TEST_ASSERT_TRUE(pr[2].dur < segment_duration(&u, 2));
    TEST_ASSERT_TRUE(pr[1].dur + pr[2].dur ==
                     segment_duration(&u, 1) + segment_duration(&u, 2));
    utterance("B EH1 R IY0 SIL", &u);
    probe_prosody(&u, 185, pr);
    TEST_ASSERT_TRUE(pr[2].dur >= 50 && pr[2].dur > segment_duration(&u, 2));
    utterance("R EH1 #R IY0 SIL", &u);
    probe_prosody(&u, 185, pr);
    for (int i = 0; i < u.n; ++i)
        TEST_ASSERT_TRUE(pr[i].dur == segment_duration(&u, i));
    return 0;
}

static int test_sonorant_drives(void)
{
    const int phones[] = {PH_R, PH_L, PH_N, PH_M, PH_NG, PH_Y, PH_W};
    for (size_t i = 0; i < sizeof phones / sizeof *phones; ++i) {
        SegRun r = {0};
        r.k = &synth_phones[phones[i]];
        r.prev_index = PH_EH;
        r.next_index = -1;
        r.seg_ms = 90;
        TEST_ASSERT_TRUE(sonorant_span(&r) == (r.k->fnp ? 24
                                               : i < 2  ? 48
                                                        : 40));
        r.prev_index = phones[i];
        r.k = &synth_phones[PH_EH];
        TEST_ASSERT_TRUE(sonorant_span(&r) >= 20);
        r.voice_start = 1;
        TEST_ASSERT_TRUE(sonorant_span(&r) == 0);
    }
    SegRun r = {0};
    r.k = &synth_phones[PH_EH];
    r.seg_ms = 100;
    r.phrase_final = 1;
    synth_init(&syn, NULL);
    float av = 1, af = 0, ah = 1;
    couple_excitation(&syn, &r, 96, 1, 0, 1, &av, &af, &ah);
    TEST_ASSERT_TRUE(av < 0.3f && ah > 2 && syn.motion.opening > 0);
    ah = 0;
    couple_excitation(&syn, &r, 98, 1, 0, 1, &av, &af, &ah);
    TEST_ASSERT_TRUE(ah == 0);
    const int stops[] = {PH_B, PH_D, PH_G};
    for (int i = 0; i < 3; ++i) {
        r.k = &synth_phones[stops[i]];
        r.air.pressure = 0;
        float gv = 1;
        oral_flow(&r, 0, &gv, &af, &ah);
        TEST_ASSERT_TRUE(gv > 0.9f);
        for (int j = 1; j < SYNTH_SR / 25; ++j) {
            gv = 1;
            oral_flow(&r, j * 1000.0f / SYNTH_SR, &gv, &af, &ah);
        }
        TEST_ASSERT_TRUE(gv > 0.02f && gv < 0.1f && r.air.at_release > 0.65f);
    }
    return 0;
}

static int test_liquid_audio(void)
{
    const char *words[] = {"a bear", "sell"};
    for (int i = 0; i < 2; ++i) {
        struct voice v;
        struct event ev[8];
        tts_voice_from_controls(&v, NULL);
        int n = text_to_phonemes(words[i], ev, 8);
        synth_init(&syn, &v);
        syn.on_phone = mark;
        TEST_ASSERT_TRUE(
            synth_speak(&syn, ev, n, pcm, sizeof pcm / sizeof pcm[0]) > 0);
        int j = n - 2, t = seg0[j], ms = SYNTH_SR / 100;
        /* A phrase release uses the first part of an existing pause. */
        int pause = seg1[j];
        TEST_ASSERT_TRUE(pause == seg0[j + 1]);
        TEST_ASSERT_TRUE(mid_rms(pause + ms, pause + 2 * ms) > 20);
        TEST_ASSERT_TRUE(mid_rms(pause + 12 * ms, pause + 14 * ms) < 1);
        double change =
            window_db(t + ms, t + 3 * ms, 1) - window_db(t - 2 * ms, t, 1);
        int win = 32 * SYNTH_SR / 1000;
        int start = (t + seg1[j] - win) / 2;
        for (int k = 0; k < win; ++k)
            pcm[start + k] *= 0.5 - 0.5 * cos(2 * SYNTH_PI * k / (win - 1));
        double share =
            band_db(start, win, 2000, 3975) - band_db(start, win, 100, 4975);
        printf("      %s transition %+.1f dB, mid-liquid upper band %.1f dB\n",
               words[i], change, share);
        TEST_ASSERT_TRUE(change > -8 && change < 4);
        TEST_ASSERT_TRUE(share > -43 && share < -15);
    }
    return 0;
}

static int test_phrase_tail_budget(void)
{
    struct event ev[8];
    struct utt u;
    SegPros pr[8];
    SegRun r;
    struct voice v;
    synth_default_voice(&v);
    const char *cases[] = {"EH1 R",     "EH1 R SIL,", "EH1 S SIL",
                           "EH1 P SIL", "EH1 N SIL",  "B IY1 SIL"};
    for (int i = 0; i < 6; ++i) {
        int n = events(cases[i], ev);
        int count = synth_plan_utterance(&v, ev, n, &u, pr);
        synth_plan_segment(&u, 1, &r);
        int tail = i == 1 || i == 4 || i == 5;
        TEST_ASSERT_TRUE((r.release_room > 0) == tail);
        if (tail)
            TEST_ASSERT_TRUE(r.release_room <= (u.offset[3] - u.offset[2]) / 2);
        synth_init(&syn, &v);
        syn.on_phone = mark;
        TEST_ASSERT_TRUE(
            synth_speak(&syn, ev, n, pcm, sizeof pcm / sizeof pcm[0]) == count);
        for (int j = 0; j < n; ++j)
            TEST_ASSERT_TRUE(seg0[j] == u.offset[j] &&
                             seg1[j] == u.offset[j + 1]);
    }
    return 0;
}

static int test_final_p_vent(void)
{
    const char *words[] = {"sip", "zip", "cup", "soap", "top", "pipe"};
    struct voice v;
    tts_voice_from_controls(&v, NULL);
    for (int i = 0; i < 6; ++i) {
        struct event ev[12];
        int n = text_to_phonemes(words[i], ev, 12);
        TEST_ASSERT_TRUE(n >= 3 && ev[n - 2].ph == PH_P);
        synth_init(&syn, &v);
        syn.on_phone = mark;
        TEST_ASSERT_TRUE(
            synth_speak(&syn, ev, n, pcm, sizeof pcm / sizeof pcm[0]) > 0);
        int end = seg1[n - 2], win = SYNTH_SAMPLE_RATE / 100;
        int release = end - 60 * SYNTH_SAMPLE_RATE / 1000;
        int closure = release - seg0[n - 2];
        TEST_ASSERT_TRUE(closure >= 5 * win && closure <= 7 * win);
        TEST_ASSERT_TRUE(mid_rms(release - 2 * win, release - win) < 1);
        double puff = window_db(release, release + win, 1);
        double air = window_db(end - 3 * win, end - 2 * win, 1);
        double tail = window_db(end - win, end, 1);
        TEST_ASSERT_TRUE(puff > 40 && air > 15 && air < puff - 5 &&
                         tail < air - 8);
        if (SYNTH_SAMPLE_RATE == 22050) {
            for (int j = release; j < release + win / 2; ++j)
                TEST_ASSERT_TRUE(abs(pcm[j] - pcm[j - 1]) < 100);
        }
    }
    Stop c = {.coda = 1, .unreleased = 1};
    float b, a;
    stop_budget(&synth_phones[PH_P], &c, 0, 1, &b, &a);
    TEST_ASSERT_TRUE(b == 0 && a == 0);
    c.unreleased = 0;
    stop_budget(&synth_phones[PH_P], &c, 0, 0, &b, &a);
    TEST_ASSERT_TRUE(a == synth_allo.coda_asp);
    return 0;
}

static int test_contextual_drive(void)
{
    SegRun r = {.k = &synth_phones[PH_N],
                .seg_ms = 90,
                .prev_index = PH_AE,
                .next_index = PH_AH};
    float medial = sonorant_span(&r);
    TEST_ASSERT_TRUE(nasal_drive(&r) < 0.9f);
    r.next_index = -1;
    r.phrase_final = 1;
    float open = nasal_drive(&r);
    TEST_ASSERT_TRUE(sonorant_span(&r) > medial && open > 0.5f);
    r.prev_index = PH_UW;
    TEST_ASSERT_TRUE(nasal_drive(&r) > open);
    r.k = &synth_phones[PH_L];
    r.prev_index = PH_IY;
    TEST_ASSERT_TRUE(liquid_support(&r) > 0);
    r.prev_index = PH_EH;
    TEST_ASSERT_TRUE(liquid_support(&r) == 0);
    r.k = &synth_phones[PH_B];
    r.air.pressure = 0.50f;
    float gv = 1, af = 1, ah = 1;
    oral_flow(&r, 10, &gv, &af, &ah);
    TEST_ASSERT_TRUE(gv > 0.7f);
    struct utt u;
    SegPros pr[5];
    utterance("B EH1 R IY0 SIL", &u);
    probe_prosody(&u, 185, pr);
    TEST_ASSERT_TRUE(pr[2].dur >= 65);
    return 0;
}

static int test_tap_contact(void)
{
    for (int i = 0; i < ROWS; ++i)
        TEST_ASSERT_TRUE(is_liquid_glide(&synth_phones[i]) ==
                         (i == PH_R || i == PH_L || i == PH_W || i == PH_Y));

    const char *cases[] = {"B AH1 T ER0 SIL", "L AE1 D ER0 SIL",
                           "G EH1 T #AW1 T SIL"};
    for (int j = 0; j < 3; ++j) {
        struct event ev[8];
        struct utt u;
        SegPros pr[8];
        SegRun r, release = {0};
        int n = events(cases[j], ev);
        synth_init(&syn, NULL);
        int size = synth_plan_utterance(&syn.v, ev, n, &u, pr);
        TEST_ASSERT_TRUE(size == synth_measure(&syn.v, ev, n));
        TEST_ASSERT_TRUE(u.ix[2] == DX && pr[2].dur == 20.0f);
        for (int i = 0; i <= 2; ++i) {
            synth_plan_segment(&u, i, &r);
            render_phoneme(&syn, &r, &pr[i], r.stress, &release);
            if (i == 1)
                TEST_ASSERT_TRUE(r.out_fade == 0 && syn.source_active);
        }
        TEST_ASSERT_TRUE(r.is_tap && syn.source_active && r.AV_end > 0 &&
                         r.AV_end < r.AV_beg && !r.AF_end && !r.release_next);
        synth_plan_segment(&u, 3, &r);
        TEST_ASSERT_TRUE(phoneme_setup(&syn, &r, &pr[3], r.stress));
        TEST_ASSERT_TRUE(phonation_onset(&r).rise_ms > 0);
    }
    return 0;
}

static int test_nasal_vowel_motion(void)
{
    const char *cases[] = {"M AA1 SIL", "N IY1 SIL", "NG AE1 SIL"};
    for (int i = 0; i < 3; ++i) {
        struct event ev[3];
        struct utt u;
        SegPros pr[3];
        SegRun r, release = {0};
        synth_init(&syn, NULL);
        TEST_ASSERT_TRUE(events(cases[i], ev) == 3);
        synth_plan_utterance(&syn.v, ev, 3, &u, pr);
        synth_plan_segment(&u, 0, &r);
        render_phoneme(&syn, &r, pr, r.stress, &release);
        float f1 = syn.curr_F[0], bw = syn.curr_BW[0];
        synth_plan_segment(&u, 1, &r);
        TEST_ASSERT_TRUE(phoneme_setup(&syn, &r, pr + 1, r.stress));
        TEST_ASSERT_TRUE(syn.curr_F[0] == f1 && syn.curr_BW[0] == bw);
        segment_sources(&syn, &r);
        r.todo = SYNTH_FRAME;
        frame_shape(&syn, &r, NULL);
        TEST_ASSERT_TRUE(fabsf(syn.curr_F[0] - f1) < 20 &&
                         syn.motion.velum > 0.9f);
        for (int j = 1; j <= 50; ++j) {
            r.done = j * SYNTH_FRAME;
            frame_shape(&syn, &r, NULL);
        }
        TEST_ASSERT_TRUE(syn.motion.velum < 0.01f &&
                         fabsf(syn.curr_F[0] - f1) > 40);
    }
    return 0;
}

static int test_labial_onset_path(void)
{
    for (int voiced = 0; voiced <= 1; ++voiced) {
        SegRun r = {.k = &synth_phones[voiced ? PH_B : PH_P],
                    .next_index = PH_EH,
                    .release_next = !voiced,
                    .seg_ms = voiced ? 35 : 70,
                    .burst_ms = 5,
                    .asp_ms = voiced ? 0 : 35};
        r.air.at_release = r.air.pressure = 0.7f;
        float gv = 0, af = 1, ah = 1;
        TEST_ASSERT_TRUE(oral_flow(&r, 31, &gv, &af, &ah) > 0);
        TEST_ASSERT_TRUE(oral_flow(&r, voiced ? 34 : 40, &gv, &af, &ah) < 0);
        r.c.coda = 1;
        TEST_ASSERT_TRUE(oral_flow(&r, 31, &gv, &af, &ah) == 0);
    }
    return 0;
}

static int test_vowels_match_hillenbrand_women(void)
{
    static const struct {
        Phoneme ph;
        float f[3];
    } women[] = {
        {PH_IY, {437, 2761, 3373}}, {PH_IH, {484, 2369, 3057}},
        {PH_EY, {535, 2526, 3050}}, {PH_EH, {727, 2063, 2952}},
        {PH_AE, {676, 2335, 2973}}, {PH_AA, {921, 1526, 2832}},
        {PH_AO, {804, 1188, 2824}}, {PH_OW, {555, 1036, 2828}},
        {PH_UH, {519, 1229, 2829}}, {PH_UW, {460, 1106, 2735}},
        {PH_AH, {760, 1416, 2901}}, {PH_ER, {524, 1588, 1930}},
    };
    float s = (100.0f - 85) / Tract.step, ts[3], worst = 0, e;
    int i, k;

    ts[0] = 1 + s * Tract.f1;
    ts[1] = 1 + s * Tract.f2;
    ts[2] = 1 + s * Tract.f3;
    for (i = 0; i < 12; i++)
        for (k = 0; k < 3; k++) {
            const PhoneK80 *v = &synth_phones[women[i].ph];
            e = fabsf((k == 0   ? v->f1
                       : k == 1 ? v->f2
                                : v->f3) *
                          ts[k] / women[i].f[k] -
                      1);
            if (e > worst)
                worst = e;
        }
    printf(
        "      female vowel targets vs Hillenbrand 1995 women: worst %.0f %%\n",
        100 * worst);
    TEST_ASSERT_TRUE(worst < 0.10);
    return 0;
}

static int test_measure_matches_render(void)
{
    static const int speeds[] = {10, 104, 167, 1000};
    struct voice v;
    struct event ev[64];
    int n = events("AA1 N T #IY1 SIL, AE1 K T #N AW1 SIL? S P IY1 D SIL", ev);

    synth_default_voice(&v);
    for (int i = 0; i < 4; i++) {
        v.speed = speeds[i];
        synth_init(&syn, &v);
        TEST_ASSERT_TRUE(synth_measure(&v, ev, n) ==
                         synth_speak(&syn, ev, n, NULL, 0));
        TEST_ASSERT_TRUE(
            tts_measure("Hello, world! Is it morning? Act now.", &v) ==
            tts_speak(&syn, "Hello, world! Is it morning? Act now.", &v, NULL,
                      0));
    }
    TEST_ASSERT_TRUE(tts_measure("", NULL) == 0);
    TEST_ASSERT_TRUE(synth_measure(NULL, ev, SYNTH_MAX_SEQ + 1) == -1);
    return 0;
}

static int test_reset_preserves_voice_calibration(void)
{
    static struct synth other;
    static int16_t expected[SYNTH_SAMPLE_RATE * 4];
    struct event ev[16];
    struct voice v;
    int n = events("S IY1 #IY1 V SIL", ev), count, repeated;

    synth_default_voice(&v);
    for (int k = 0; k < 2; k++) {
        v.bpar[2] *= 1.2f;
        v.pitch += 20;
        synth_init(&syn, &v);
        count = synth_speak(&syn, ev, n, expected,
                            sizeof expected / sizeof expected[0]);
        synth_reset(&syn);
        synth_init(&other, &v);
        TEST_ASSERT_TRUE(memcmp(syn.par_ref_lut, other.par_ref_lut,
                                sizeof syn.par_ref_lut) == 0);
        repeated = synth_speak(&syn, ev, n, pcm, sizeof pcm / sizeof pcm[0]);
        TEST_ASSERT_TRUE(count == repeated &&
                         memcmp(expected, pcm, count * sizeof *pcm) == 0);
        synth_speak(&other, ev, n, pcm, 1);
        synth_init(&syn, &syn.v);
        TEST_ASSERT_TRUE(syn.v.pitch == v.pitch);
    }
    return 0;
}

static int test_target_composition(void)
{
    struct event ev[3];
    struct utt u;
    SegPros pr[3];
    struct voice v;
    synth_default_voice(&v);
    int cases = 0;
    for (int current = 0; current < PH_COUNT; current++)
        for (int neighbour = 0; neighbour < PH_COUNT; neighbour++)
            for (int side = 0; side < 2; side++) {
                ev[0] = (struct event){.ph = side ? PH_IY : (Phoneme)neighbour,
                                       .stress = 1};
                ev[1] = (struct event){.ph = (Phoneme)current,
                                       .stress = neighbour % 3};
                ev[2] = (struct event){.ph = side ? (Phoneme)neighbour : PH_UW,
                                       .stress = 0};
                synth_plan_utterance(&v, ev, 3, &u, pr);
                SegRun r;
                synth_plan_segment(&u, 1, &r);
                if (r.k->flags & F_PAUSE)
                    continue;
                r.pr = &pr[1];
                if (!synth_seg_timing(&v, &r))
                    continue;
                r.seg_ms = (float)r.total_dur * 1000.0f / SYNTH_SR;
                r.out_ms = 40.0f;
                for (int frame = 0; frame < 11; frame++) {
                    r.done = frame * (r.total_dur - 1) / 10;
                    TractTarget t = tract_target(&r);
                    float d[3], b[3], burst, asp;
                    const PhoneK80 *sh = shape_target(&r, d, b);
                    apply_substrate(&r, d);
                    float nasal = coarticulate(&r, d, t.ms_in,
                                               (float)(r.total_dur - r.done) *
                                                   1000.0f / SYNTH_SR);
                    if (r.next_index != PH_NG)
                        d[0] += Shape.nasal_f1 * nasal;
                    int snap =
                        oracle_stop_shape(&r, d, &sh, t.ms_in, &burst, &asp);
                    TEST_ASSERT_TRUE(!memcmp(d, t.f, sizeof d) &&
                                     !memcmp(b, t.bw, sizeof b) &&
                                     t.nasal == nasal && t.asp_ms == asp &&
                                     t.f1_snap == snap && t.shape == sh);
                    cases++;
                }
            }
    printf("      target ownership matches legacy composition: %d frames\n",
           cases);
    TEST_ASSERT_TRUE(cases > 20000);
    return 0;
}

static int test_wind_pronunciation(void)
{
    static const struct {
        const char *text;
        int word;
        Phoneme vowel;
    } cases[] = {{"The warm wind moved gently through the garden.", 2, PH_IH},
                 {"A cold wind blows.", 2, PH_IH},
                 {"Strong winds shake the trees.", 1, PH_IH},
                 {"The wind's strength surprised us.", 1, PH_IH},
                 {"Can wind damage the roof?", 1, PH_IH},
                 {"We walked to wind farms.", 3, PH_IH},
                 {"The warm wind up here is cold.", 2, PH_IH},
                 {"The wind down the valley is cold.", 1, PH_IH},
                 {"Wind energy is useful.", 0, PH_IH},
                 {"Wind the clock.", 0, PH_AY},
                 {"Please wind a watch.", 1, PH_AY},
                 {"She winds her watch every morning.", 1, PH_AY},
                 {"Please wind up the toy.", 1, PH_AY},
                 {"He winds up his clock.", 1, PH_AY},
                 {"Wind rope around the pole.", 0, PH_AY},
                 {"We wind the thread slowly.", 1, PH_AY},
                 {"WIND THE CLOCK!", 0, PH_AY},
                 {"wind\tthe\nclock", 0, PH_AY},
                 {"wind, the clock", 0, PH_IH},
                 {"wind up, the clock", 0, PH_IH},
                 {"wind the; clock", 0, PH_IH},
                 {"wind", 0, PH_IH},
                 {"wind up", 0, PH_IH},
                 {"wind down", 0, PH_IH},
                 {"wind the old clock", 0, PH_IH},
                 {"wind the", 0, PH_IH},
                 {"wind up the", 0, PH_IH},
                 {"wind'", 0, PH_IH},
                 {"wind's clock", 0, PH_IH}};
    struct event ev[128], prefix[128];
    int cases_ok = 1, prefix_ok = 1;
    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        int n = text_to_phonemes(cases[c].text, ev, 128), found = 0, wi = -1;
        for (int i = 0; i + 1 < n && i + 1 < 128; i++)
            if (ev[i].word_start && ++wi == cases[c].word) {
                found = ev[i].ph == PH_W && ev[i + 1].ph == cases[c].vowel &&
                        ev[i + 1].stress == 1;
                break;
            }
        if (!found)
            printf("      wrong WIND sense: %s\n", cases[c].text);
        cases_ok &= found;
        prefix_ok &= text_to_phonemes(cases[c].text, NULL, 0) == n;
        for (int cap = 0; cap <= n && cap < 128; cap++) {
            memset(prefix, 0x5a, sizeof prefix);
            prefix_ok &= text_to_phonemes(cases[c].text, prefix, cap) == n;
            for (int i = 0; i < cap; i++)
                prefix_ok &= prefix[i].ph == ev[i].ph &&
                             prefix[i].stress == ev[i].stress &&
                             prefix[i].word_start == ev[i].word_start &&
                             prefix[i].tune == ev[i].tune;

            const unsigned char *guard = (const unsigned char *)&prefix[cap];
            for (size_t i = 0; i < sizeof prefix[cap]; i++)
                prefix_ok &= guard[i] == 0x5a;
        }
    }
    TEST_ASSERT_TRUE(cases_ok);
    TEST_ASSERT_TRUE(prefix_ok);

    unsigned char a[WORDS_MAX_PH], b[WORDS_MAX_PH];
    int ok =
        words_find("WIND", a) == 4 && (a[1] & 63) == PH_IH &&
        words_find_variant("WIND", WORDS_WINDING, a) == 4 && a[0] == PH_W &&
        a[1] == (PH_AY | 1 << 6) && a[2] == PH_N && a[3] == PH_D &&
        words_find_variant("WINDS", WORDS_WINDING, a) == 5 && a[4] == PH_Z &&
        words_find_variant("WINDS", WORDS_DEFAULT, a) == 5 &&
        (a[1] & 63) == PH_IH;
    memset(a, 0xa5, sizeof a);
    memcpy(b, a, sizeof a);
    ok &= words_find_variant("CLOCK", WORDS_WINDING, a) == 0 &&
          words_find_variant("WIND", 99, a) == 0 &&
          words_find_variant("XYZZYQ", WORDS_DEFAULT, a) == 0 &&
          memcmp(a, b, sizeof a) == 0;
    TEST_ASSERT_TRUE(ok);

    char long_text[100];
    const char *heads[] = {"wind ", "wind up ", "wind the ", "wind up the "};
    ok = 1;
    for (size_t i = 0; i < sizeof heads / sizeof heads[0]; i++) {
        size_t k = strlen(heads[i]);
        strcpy(long_text, heads[i]);
        memset(long_text + k, 'a', 64);
        long_text[k + 64] = '\0';
        ok &= text_to_phonemes(long_text, NULL, 0) == -1 &&
              text_to_phonemes(long_text, ev, 128) == -1 &&
              text_to_phonemes(long_text, prefix, 1) == -1;
    }
    TEST_ASSERT_TRUE(ok);
    return 0;
}

/* Numerical integration is independent of the calibration variance formula. */
static int test_aspiration_source_calibration(void)
{
    const double sr = 22050.0;
    double a = exp(-2.0 * SYNTH_PI * Noise.common_hz / sr);
    double b = exp(-2.0 * SYNTH_PI * Noise.asp_hz / sr);
    double sum = 0.0;
    const int bins = 32768;
    for (int i = 0; i < bins; i++) {
        double c = cos(SYNTH_PI * (i + 0.5) / bins);
        sum += ((1 - a) * (1 - a) / (1 + a * a - 2 * a * c)) *
               ((1 - b) * (1 - b) / (1 + b * b - 2 * b * c));
    }
    double gain = SYNTH_NOISE_RMS * sqrt(sr / 10000.0) * Noise.asp_ratio *
                  sqrt((1 + b) / (1 - b));
    double expected = gain * gain * sum / bins;
    struct synth v;
    synth_init(&v, NULL);
    double power = 0.0, mean = 0.0;
    int samples = SYNTH_SAMPLE_RATE * 10, warm = SYNTH_SAMPLE_RATE / 4;
    for (int i = -warm; i < samples; i++) {
        float n = noise_filtered(&v.ng, noise_raw(&v.ng));
        v.asp_lp = (1 - v.asp_pole) * n + v.asp_pole * v.asp_lp;
        double y = v.asp_cal * v.asp_lp;
        if (i >= 0) {
            power += y * y;
            mean += y;
        }
    }
    power = power / samples - (mean / samples) * (mean / samples);
    double error = 10 * log10(power / expected);
    printf(
        "      aspiration source power vs 22050 baseline: %+.3f dB at %d Hz\n",
        error, SYNTH_SAMPLE_RATE);
    if (SYNTH_SAMPLE_RATE >= 14000)
        TEST_ASSERT_TRUE(isfinite(error) && fabs(error) < 0.25);
    else
        TEST_ASSERT_TRUE(v.asp_cal ==
                         v.noise_cal * Noise.asp_ratio *
                             sqrtf((1 + v.asp_pole) / (1 - v.asp_pole)));
    return 0;
}

static int test_breath_bandwidth_floor(void)
{
    struct synth v;
    struct voice voice;
    SegRun r = {0};
    const PhoneK80 *k = &synth_phones[PH_EH];
    float d[3] = {k->f1, k->f2, k->f3}, b[3] = {k->b1, k->b2, k->b3};
    synth_default_voice(&voice);
    synth_init(&v, &voice);
    r.k = k;
    r.ts[0] = r.ts[1] = r.ts[2] = 1;
    r.speed = 1;
    r.bw3 = 1;
    int ok = 1;
    for (int stress = 0; stress < 3; stress++) {
        r.bw12 = 2 * (stress == UNSTRESSED ? synth_timing.unstr_bw : 1);
        for (int breath = 0; breath <= 10; breath++) {
            r.breath = breath / 10.0f;
            set_tract(&v, &r, k, d, b, 0, 0, 0, 0, k);
            ok &= fabsf(v.curr_BW[0] - k->b1 * r.bw12) < 0.001f &&
                  fabsf(v.curr_BW[1] - k->b2 * r.bw12) < 0.001f;
        }
    }
    TEST_ASSERT_TRUE(ok);
    r.bw12 = 1;
    r.breath = 1;
    set_tract(&v, &r, k, d, b, 0, 0, 0, 0, k);
    TEST_ASSERT_TRUE(v.curr_BW[0] > k->b1 && v.curr_BW[1] > k->b2);
    return 0;
}

static int test_contextual_nasal(void)
{
    float f2, f3, prev = 0;
    for (int f = 1100; f <= 2100; f += 100) {
        locus_f23(&synth_phones[PH_NG], f, 0, &f2, &f3);
        TEST_ASSERT_TRUE(f2 > prev && f3 > f2);
        prev = f2;
    }
    float last = 0;
    const int nasal[] = {PH_M, PH_N, PH_NG};
    for (int i = 0; i < 3; i++) {
        synth_init(&syn, NULL);
        SegPros pr = {.dur = 100, .f0a = 185, .f0b = 185};
        SegRun r = {.k = &synth_phones[nasal[i]],
                    .prev_index = PH_IH,
                    .next_index = -1,
                    .sub_v1 = PH_IH,
                    .sub_v2 = -1};
        render_phoneme(&syn, &r, &pr, PRIMARY, &(SegRun){0});
        TEST_ASSERT_TRUE(syn.motion.nasal_zero > last &&
                         syn.motion.velum > 0.95f);
        last = syn.motion.nasal_zero;
    }
    return 0;
}
static int test_vowel_balance(void)
{
    synth_init(&syn, NULL);
    SegPros pr = {.dur = 100, .f0a = 185, .f0b = 185};
    SegRun front = {.k = &synth_phones[PH_AE],
                    .prev_index = -1,
                    .next_index = -1},
           back = front;
    back.k = &synth_phones[PH_UH];
    TEST_ASSERT_TRUE(phoneme_setup(&syn, &front, &pr, PRIMARY));
    TEST_ASSERT_TRUE(phoneme_setup(&syn, &back, &pr, PRIMARY));
    TEST_ASSERT_TRUE(back.tilt_pole < front.tilt_pole && back.tilt_pole >= 0);
    return 0;
}
static int test_text_context(void)
{
    const char *a[] = {"I have 3 cats.", "42", "105", "09",
                       "don’t",          "16", "80"};
    const char *b[] = {"I have three cats.",
                       "forty two",
                       "one zero five",
                       "zero nine",
                       "don't",
                       "sixteen",
                       "eighty"};
    struct event ev[64], other[64];
    for (size_t j = 0; j < sizeof a / sizeof a[0]; ++j) {
        int n = text_to_phonemes(a[j], ev, 64);
        TEST_ASSERT_TRUE(n > 0 && n <= 64 &&
                         n == text_to_phonemes(b[j], other, 64));
        for (int i = 0; i < n; ++i)
            TEST_ASSERT_TRUE(ev[i].ph == other[i].ph &&
                             ev[i].stress == other[i].stress &&
                             ev[i].word_start == other[i].word_start &&
                             ev[i].tune == other[i].tune);
    }
    TEST_ASSERT_TRUE(strstr(labels("I read it every day."), "R IY1 D") != NULL);
    TEST_ASSERT_TRUE(strstr(labels("I read it yesterday."), "R EH1 D") != NULL);
    TEST_ASSERT_TRUE(strstr(labels("I want to record a record."),
                            "R AX0 K AO1 R D AX0 R EH1 K ER0 D") != NULL);
    const char *sentences[] = {
        "What did you see?", "Will you see the blue moon?",
        "We KNOW the way home.", "We know the way HOME."};
    const int wanted[] = {PH_IY, PH_UW, PH_OW, PH_OW};
    const int words[] = {4, 6, 2, 5};
    for (int j = 0; j < 4; j++) {
        struct utt u;
        int n = text_to_phonemes(sentences[j], ev, 64);
        TEST_ASSERT_TRUE(n > 0 && n <= 64);
        prepare(ev, n, &u);
        Phrase phrase = phrase_at(&u, 0);
        int k = phrase.focus, word = 0;
        TEST_ASSERT_TRUE(k >= 0 && u.ix[k] == wanted[j]);
        for (int i = 0; i <= k; i++)
            word += u.ws[i];
        TEST_ASSERT_TRUE(word == words[j]);
        TEST_ASSERT_TRUE((u.tune[k] == TUNE_FOCUS) == (j >= 2));
        TEST_ASSERT_TRUE(u.tune[n - 1] == (j == 1 ? TUNE_RISE : TUNE_FALL));
    }
    return 0;
}

static int test_cascade_ramp(void)
{
    synth_init(&syn, NULL);
    CascadeRamp ramp[6];
    syn.ncas = 1;
    syn.curr_F[0] = 400;
    syn.curr_BW[0] = 100;
    prepare_cascade(&syn, ramp);
    Resonator *p = &syn.rcas[0], old = *p;
    TEST_ASSERT_TRUE(ramp[0].db == 0 && ramp[0].dc == 0);
    syn.curr_F[0] = 900;
    syn.curr_BW[0] = 180;
    p->y1 = 0.3f;
    p->y2 = -0.5f;
    prepare_cascade(&syn, ramp);
    TEST_ASSERT_TRUE(p->b != old.b && p->c != old.c);
    float b = 0.5f * (old.b + p->b), c = 0.5f * (old.c + p->c);
    float expected = (1 - b - c) + 0.3f * b - 0.5f * c;
    float mid = run_cascade(&syn, 1, ramp, 0.5f);
    TEST_ASSERT_TRUE(fabsf(mid - expected) < 1e-6f);
    TEST_ASSERT_TRUE(p->y1 == mid && p->y2 == 0.3f);
    Resonator target = *p;
    TEST_ASSERT_TRUE(run_cascade(&syn, 1, ramp, 0) ==
                     run_resonator(&target, 1));
    return 0;
}

/* A global low-pass can hide clicks while also erasing consonants.
 * Guard the high-band share of /s/ and both carried releases. */
#if SYNTH_SAMPLE_RATE == 22050 || SYNTH_SAMPLE_RATE == 48000
static int test_consonant_treble(void)
{
    const char *seq[] = {"AH0 S IY1 SIL", "AH0 K IY1 SIL", "AH0 T IY1 SIL"};
    for (int j = 0; j < 3; j++) {
        struct voice v;
        struct event ev[8];
        tts_voice_from_controls(&v, NULL);
        synth_init(&syn, &v);
        syn.on_phone = mark;
        int n = synth_speak(&syn, ev, events(seq[j], ev), pcm,
                            sizeof pcm / sizeof *pcm);
        TEST_ASSERT_TRUE(n > 0);
        int start = (seg0[1] + seg1[1]) / 2, length = SYNTH_SAMPLE_RATE / 50;
        if (j > 0) {
            float burst, asp;
            stop_at(seq[j], 1, &burst, &asp);
            start = seg1[1];
            length = (int)(burst * SYNTH_SR / 1000);
        }
        TEST_ASSERT_TRUE(length > 0 && start + length <= n);
        double high = band_db(start, length, 4000, 8000);
        double full = band_db(start, length, 100, 8000);
        printf("      %s upper band %+.1f dB re full\n", seq[j], high - full);
        TEST_ASSERT_TRUE(full > 0 && high - full > (j == 0 ? -5 : -16));
    }
    return 0;
}
#endif

/* Fold rapid changes by position in the actual control frame. Discard
 * incoming stop releases, the first frame and any partial final frame. */
static int test_transition_noise(void)
{
    const char *texts[] = {"Make a wish.", "Can you hear the birds sing?",
                           "A cup of tea in the kitchen.",
                           "The warm wind moved gently through the garden."};
    struct voice v;
    tts_voice_from_controls(&v, NULL);
    for (int j = 0; j < 4; ++j) {
        struct event ev[64];
        int n = text_to_phonemes(texts[j], ev, 64);
        TEST_ASSERT_TRUE(n > 0 && n <= 64);
        synth_init(&syn, &v);
        struct utt u;
        int count = synth_plan_utterance(&v, ev, n, &u, syn.pros);
        syn.out = pcm;
        syn.out_cap = sizeof pcm / sizeof *pcm;
        TEST_ASSERT_TRUE(count > 0 && count <= syn.out_cap);
        double energy[SYNTH_FRAME] = {0};
        SegRun r, carry = {0};
        int warm = 0;
        for (int i = 0; i < n; ++i) {
            synth_plan_segment(&u, i, &r);
            int start = syn.out_len;
            render_phoneme(&syn, &r, &syn.pros[i], r.stress, &carry);
            if (!is_sonorant(r.k))
                continue;
            if (j == 3 && id(r.k) == PH_R && r.prev_index == PH_AO) {
                TEST_ASSERT_TRUE(start + 3 * SYNTH_FRAME <= syn.out_len);
                for (int a = start + 1; a < start + 3 * SYNTH_FRAME; ++a) {
                    int d = abs(pcm[a] - pcm[a - 1]);
                    if (d > warm)
                        warm = d;
                }
            }
            for (int a = start + r.voice_start + SYNTH_FRAME;
                 a + SYNTH_FRAME <= syn.out_len; a += SYNTH_FRAME)
                for (int k = 0; k < SYNTH_FRAME; ++k) {
                    int t = a + k;
                    double d =
                        pcm[t] - 3 * pcm[t - 1] + 3 * pcm[t - 2] - pcm[t - 3];
                    energy[k] += d * d;
                }
        }
        TEST_ASSERT_TRUE(syn.out_len == count);
        for (int i = 1; i < SYNTH_FRAME; ++i)
            for (int k = i; k > 0 && energy[k] < energy[k - 1]; --k) {
                double swap = energy[k - 1];
                energy[k - 1] = energy[k];
                energy[k] = swap;
            }
        double median =
            0.5 * (energy[SYNTH_FRAME / 2] + energy[(SYNTH_FRAME - 1) / 2]);
        TEST_ASSERT_TRUE(median > 0);
        double db = 10 * log10(energy[SYNTH_FRAME - 1] / median);
        printf("      frame concentration %.2f dB, %s\n", db, texts[j]);
        TEST_ASSERT_TRUE(db < 6.0);
        if (j == 3) {
            printf("      warm AO-R peak step %d\n", warm);
            TEST_ASSERT_TRUE(warm > 100 && warm < 6000);
        }
    }
    return 0;
}

static int test_release_drive(void)
{
    /* Test the actual drive after the gate. Preserve the noise clock even
     * when the first samples are almost inaudible. */
    const int phones[] = {PH_G, PH_K, PH_D, PH_T};
    for (int i = 0; i < 4; ++i) {
        SegRun r = {.k = &synth_phones[phones[i]],
                    .seg_ms = 80,
                    .burst_ms = 16,
                    .is_velar = i < 2};
        float rise = i < 2 ? 4 : 2;
        for (int j = 0; j < 3; j++) {
            float gv = 0, af = 1, ah = 0;
            oral_flow(&r, 64 + j * rise / 2, &gv, &af, &ah);
            TEST_ASSERT_TRUE(fabsf(af - j * 0.45f) < 0.001f);
        }
    }
    TEST_ASSERT_TRUE(velar_backness(1100) == 1 && velar_backness(1900) == 0);
    TEST_ASSERT_TRUE(near(velar_backness(1500), 0.5f));
    float prev = 1;
    for (int f = 1200; f <= 1800; ++f) {
        float w = velar_backness(f);
        TEST_ASSERT_TRUE(w <= prev && prev - w < 0.003f);
        prev = w;
    }
    return 0;
}

static int test_pulse_balance(void)
{
    /* At constant drive the internal tilt has unity DC gain. Only the
     * Klatt pulse should be attenuated with the shelf fully engaged. */
    for (int source = 0; source <= 1; ++source) {
        struct voice v;
        synth_default_voice(&v);
        v.source = source;
        synth_init(&syn, &v);
        float y = 0;
        for (int i = 0; i < SYNTH_SAMPLE_RATE / 50; ++i)
            y = shape_pulse(&syn, 1, 0.94f);
        TEST_ASSERT_TRUE(fabsf(y - (source == SYNTH_SOURCE_LF ? 1 : 0.0708f)) <
                         0.001f);
        render_silence(&syn, SYNTH_SAMPLE_RATE / 50);
        TEST_ASSERT_TRUE(fabsf(syn.motion.pulse_low) < 1e-5f);
        synth_reset(&syn);
        TEST_ASSERT_TRUE(syn.motion.pulse_low == 0);
    }
    return 0;
}

static int test_place_transitions(void)
{
    /* Track the glottal clock separately from radiated waveform peaks. */
    SegRun r;
    SegPros pr;
    source_fixture(&syn, &r, &pr, SYNTH_SOURCE_KLATT, 200);
    syn.v.jitter = syn.v.shimmer = 0;
    int periods = 0;
    for (int i = 0; i < SYNTH_SAMPLE_RATE / 10; ++i) {
        float phase = syn.phase;
        advance_source(&syn, 200, &r);
        periods += syn.phase < phase;
    }
    TEST_ASSERT_TRUE(fabsf(periods + syn.phase - 20) < 0.002f);
    const PhoneK80 *ae = &synth_phones[PH_AE], *eh = &synth_phones[PH_EH];
    TEST_ASSERT_TRUE(ae->f2 - eh->f2 > 200 && eh->f1 - ae->f1 > 35);
    r = (SegRun){.k = ae,
                 .stress = PRIMARY,
                 .total_dur = 100,
                 .done = 50,
                 .prev_index = PH_B,
                 .next_index = PH_T};
    float oral[3], nasal[3], bw[3];
    shape_target(&r, oral, bw);
    /* The oral target used to be fully open by halfway. Check the
     * midpoint and then the contrast once the new movement completes. */
    float middle = oral[0];
    TEST_ASSERT_TRUE(middle * (1.0f + Tract.f1) > 730 &&
                     middle * (1.0f + Tract.f1) < 810);
    r.done = 80;
    shape_target(&r, oral, bw);
    TEST_ASSERT_TRUE(oral[0] > middle + 30);
    r.next_index = PH_N;
    shape_target(&r, nasal, bw);
    TEST_ASSERT_TRUE(oral[0] > nasal[0] + 100 && oral[1] < nasal[1]);
    TEST_ASSERT_TRUE(oral[0] > eh->f1 + 100);
    r = (SegRun){.k = &synth_phones[PH_IH],
                 .seg_ms = 100,
                 .prev_index = -1,
                 .next_index = PH_NG};
    float early = velum_opening(&r, 70, 30);
    r.next_index = PH_N;
    TEST_ASSERT_TRUE(early > 0.10f && velum_opening(&r, 70, 30) == 0);
    for (int i = 0; i < 2; ++i) {
        r.k = &synth_phones[i ? PH_Y : PH_W];
        r.next_index = PH_AA;
        r.next_stress = PRIMARY;
        float start[] = {r.k->f1, r.k->f2, r.k->f3};
        const PhoneK80 *v = &synth_phones[PH_AA];
        float goal[] = {v->f1, v->f2, v->f3};
        coarticulate(&r, start, 100, 0);
        cv_transition(r.k, goal, 0, Shape.cv_ms, locus_weight(r.k, v->f2, 0));
        for (int j = 0; j < 3; j++)
            TEST_ASSERT_TRUE(fabsf(start[j] - goal[j]) < 0.01f);
    }
    return 0;
}

static int test_voiced_transition_room(void)
{
    SegRun r = {0};
    const PhoneK80 *k = &synth_phones[PH_K];
    r.k = &synth_phones[PH_IY];
    r.seg_ms = 200;
    TEST_ASSERT_TRUE(cv_span(&r, k, 40) == 40);
    r.voice_start = SYNTH_SAMPLE_RATE / 20;
    TEST_ASSERT_TRUE(fabsf(cv_span(&r, k, 40) - 80) < 0.1f);
    TEST_ASSERT_TRUE(cv_span(&r, &synth_phones[PH_G], 40) == 40);
    r.out_ms = 135;
    TEST_ASSERT_TRUE(cv_span(&r, &synth_phones[PH_T], 40) == 65);
    r.out_ms = 0;
    r.seg_ms = 70;
    TEST_ASSERT_TRUE(fabsf(cv_span(&r, k, 40) - 60) < 0.1f);
    r.k = &synth_phones[PH_R];
    TEST_ASSERT_TRUE(cv_span(&r, k, 40) == 40);
    return 0;
}

static int test_velar_spacing(void)
{
    const PhoneK80 *k = &synth_phones[PH_K];
    float f2, f3;
    locus_f23(k, 2300, 0, &f2, &f3);
    TEST_ASSERT_TRUE(f2 > k->f2 && f3 < k->f3 && f3 > f2);
    locus_f23(k, 2300, 1, &f2, &f3);
    TEST_ASSERT_TRUE(f2 == synth_allo.k_f2 && f3 == synth_allo.k_f3);
    return 0;
}

static int test_vowel_nucleus(void)
{
    struct voice v;
    tts_voice_from_controls(&v, NULL);
    synth_init(&syn, &v);
    SegPros pr = {.dur = 120, .f0a = 185, .f0b = 185};
    SegRun r = {.k = &synth_phones[PH_EH],
                .prev_index = PH_B,
                .next_index = PH_R,
                .sub_v1 = -1,
                .sub_v2 = -1};
    TEST_ASSERT_TRUE(phoneme_setup(&syn, &r, &pr, PRIMARY));
    TEST_ASSERT_TRUE(r.out_ms > 0 && r.out_ms <= 0.41f * r.seg_ms);
    TEST_ASSERT_TRUE(r.bw12 < v.bwscale);
    /* Start at the consonant. Check the moving filters, not just the table. */
    syn.curr_F[0] = 200;
    syn.curr_F[1] = 850;
    syn.curr_F[2] = 2500;
    r.todo = SYNTH_FRAME;
    while (r.done < r.render_dur / 2) {
        frame_shape(&syn, &r, NULL);
        r.done += r.todo;
    }
    TEST_ASSERT_TRUE(fabsf(syn.curr_F[0] - 727) < 60);
    TEST_ASSERT_TRUE(fabsf(syn.curr_F[1] - 2063) < 90);
    TEST_ASSERT_TRUE(fabsf(syn.curr_F[2] - 2952) < 100);
#if SYNTH_SAMPLE_RATE >= 14000
    TEST_ASSERT_TRUE(syn.curr_F[3] > 4000 && syn.curr_F[3] < 4400);
    TEST_ASSERT_TRUE(syn.curr_F[4] > syn.curr_F[3] + 500);
    TEST_ASSERT_TRUE(syn.curr_F[5] > syn.curr_F[4] + 900);
#endif
    return 0;
}

static int test_pulse_depth_handoff(void)
{
    synth_init(&syn, NULL);
    syn.curr_F[0] = 700;
    SegRun r = {.k = &synth_phones[PH_EH], .todo = SYNTH_FRAME};
    float depth = 0;
    for (int i = 0; i < 30; ++i)
        depth = pulse_depth(&syn, &r);
    TEST_ASSERT_TRUE(depth > 0.9f);
    r.k = &synth_phones[PH_NG];
    r.todo = 1;
    float next = pulse_depth(&syn, &r);
    TEST_ASSERT_TRUE(next < depth && next > 0.98f * depth);
    r.todo = SYNTH_FRAME;
    for (int i = 0; i < 30; ++i)
        next = pulse_depth(&syn, &r);
    TEST_ASSERT_TRUE(next < 0.02f);
    synth_reset(&syn);
    TEST_ASSERT_TRUE(syn.motion.pulse_depth == 0);
    return 0;
}

#if SYNTH_SAMPLE_RATE >= 14000
static int test_wideband_vowel_source(void)
{
    SegRun r;
    SegPros pr;
    for (int src = SYNTH_SOURCE_KLATT; src <= SYNTH_SOURCE_LF; ++src) {
        source_fixture(&syn, &r, &pr, src, 185);
        r.k = &synth_phones[PH_IY];
        TEST_ASSERT_TRUE(phoneme_setup(&syn, &r, &pr, PRIMARY));
        float base = syn.v.oq * 0.01f * synth_timing.oq_primary;
        float scale = src == SYNTH_SOURCE_KLATT ? 0.80f : 1.0f;
        TEST_ASSERT_TRUE(near(r.open_quotient, scale * base));
        float pole = r.tilt_pole;
        TEST_ASSERT_TRUE(phoneme_setup(&syn, &r, &pr, UNSTRESSED));
        TEST_ASSERT_TRUE(src == SYNTH_SOURCE_KLATT ? pole < r.tilt_pole
                                                   : near(pole, r.tilt_pole));
        r.k = &synth_phones[PH_EH];
        TEST_ASSERT_TRUE(phoneme_setup(&syn, &r, &pr, PRIMARY));
        scale = src == SYNTH_SOURCE_KLATT ? 0.57f : 1.0f;
        TEST_ASSERT_TRUE(near(r.open_quotient, scale * base));
    }
    r.ts[2] = 1;
    float width[2];
    for (int i = 0; i < 2; ++i) {
        float target[3] = {i ? 750 : 350, 2200, 2800};
        float f[6] = {0}, b[6] = {60, 100, 400};
        vowel_resonances(&r, target, f, b);
        TEST_ASSERT_TRUE(b[2] > 150 && (i ? b[2] == 400 : b[2] < 200));
        width[i] = b[3];
    }
    TEST_ASSERT_TRUE(width[0] > 0 && width[0] < width[1]);
    return 0;
}
#endif

static int test_velar_jet_context(void)
{
    SegRun r = {.k = &synth_phones[PH_K],
                .next_index = PH_UW,
                .release_next = 1,
                .asp_ms = 12};
    TEST_ASSERT_TRUE(velar_jet(&r) == 1);
    r.next_index = PH_IY;
    TEST_ASSERT_TRUE(velar_jet(&r) == 0);
    r.next_index = PH_L;
    TEST_ASSERT_TRUE(velar_jet(&r) == 0);
    r.next_index = PH_UW;
    r.c.unreleased = 1;
    TEST_ASSERT_TRUE(velar_jet(&r) == 0);
    r.c.unreleased = 0;
    r.release_next = 0;
    TEST_ASSERT_TRUE(velar_jet(&r) == 0);
    r.release_next = 1;
    r.k = &synth_phones[PH_P];
    TEST_ASSERT_TRUE(velar_jet(&r) == 0);
    return 0;
}

/* A release can outlive its segment, so keep every copied row alive
 * until the pause. Include AX resolution and an intervocalic tap. */
static int test_render_copied_rows(void)
{
    enum { N = 4, CAP = sizeof pcm / sizeof pcm[0] / 2 };
    synth_init(&syn, NULL);
    for (int row = 0; row < ROWS; ++row) {
        struct event ev[N] = {
            {PH_IY, 1, 1, 0},
            {row == DX ? PH_T : (Phoneme)row, row != PH_AX, 0, 0},
            {PH_UW, row != DX, 0, 0},
            {PH_SIL, 0, 0, 0}};
        synth_reset(&syn);
        int n = synth_speak(&syn, ev, N, pcm, CAP);
        TEST_ASSERT_TRUE(n > 0 && n <= CAP);

        struct utt u;
        PhoneK80 copy[N];
        SegRun release = {0};
        synth_reset(&syn);
        TEST_ASSERT_EQUAL_INT(
            n, synth_plan_utterance(&syn.v, ev, N, &u, syn.pros));
        TEST_ASSERT_EQUAL_INT(row == PH_AX ? PH_AH : row, u.ix[1]);
        syn.out = pcm + CAP;
        syn.out_cap = CAP;
        syn.out_len = 0;
        for (int i = 0; i < N; ++i) {
            SegRun r;
            synth_plan_segment(&u, i, &r);
            copy[i] = *r.k;
            r.k = &copy[i];
            render_phoneme(&syn, &r, &syn.pros[i], r.stress, &release);
        }
        TEST_ASSERT_EQUAL_INT(n, syn.out_len);
        TEST_ASSERT_TRUE(memcmp(pcm, pcm + CAP, n * sizeof pcm[0]) == 0);
    }
    return 0;
}

static int test_acoustic_features(void)
{
    /* Change one articulatory property at a time on an independent row. */
    PhoneK80 k = {.flags = F_PLOSIVE, .place = P_VELAR};
    TEST_ASSERT_TRUE(is_velar_stop(&k) && is_voiceless_stop(&k));
    k.flags |= F_VOICED;
    TEST_ASSERT_TRUE(is_velar_stop(&k) && !is_voiceless_stop(&k));
    k.place = P_ALVEOLAR;
    TEST_ASSERT_TRUE(is_alveolar_stop(&k) && !is_velar_stop(&k));
    k.flags = F_AFFRIC | F_PLOSIVE;
    TEST_ASSERT_TRUE(voiceless_plosive(k.flags) && !is_oral_stop(&k));
    k.flags = F_FRICATIVE;
    TEST_ASSERT_TRUE(is_fricative_at(&k, P_ALVEOLAR) && !is_sonorant(&k));
    k.flags = F_VOICED | F_GLIDE;
    TEST_ASSERT_TRUE(is_sonorant(&k) && !carries_release(&k));
    k.flags = F_VOICED | F_LATERAL;
    TEST_ASSERT_TRUE(is_liquid(&k) && carries_release(&k));

    k = (PhoneK80){.flags = F_VOWEL | F_VOICED, .reduce_pct = 50};
    float d[3] = {700, 1100, 2800};
    reduce_vowel(&k, PRIMARY, d);
    TEST_ASSERT_TRUE(d[0] == 700 && d[1] == 1100);
    reduce_vowel(&k, UNSTRESSED, d);
    TEST_ASSERT_TRUE(d[0] == 600 && d[1] == 1300 && d[2] == 2800);
    return 0;
}

static int test_overlapping_envelopes(void)
{
    for (int length = 1; length <= 20; ++length) {
        float prev = 0, peak = 0;
        for (int j = 0; j <= length * 10; ++j) {
            float v, f, h;
            source_gates(j * 0.1f, length, 0, 0, 0, 1, 0, 1, 10, &v, &f, &h);
            TEST_ASSERT_TRUE(v == f && v == h && v >= 0 && v <= 1);
            TEST_ASSERT_TRUE(fabsf(v - prev) < 0.021f);
            if (j == 0 || j == length * 10)
                TEST_ASSERT_TRUE(v == 0);
            prev = v;
            peak = fmaxf(peak, v);
        }
        TEST_ASSERT_TRUE(peak > 0);
    }
    /* A closure shorter than the attack plus decay has no plateau. */
    TEST_ASSERT_TRUE(near(gate(0.99f, 0, -3, 1, 6), 2.01f / 6));
    TEST_ASSERT_TRUE(near(gate(1.00f, 0, -3, 1, 6), 2.00f / 6));
    return 0;
}

static int test_partial_frame_clock(void)
{
    PhoneK80 k = {
        .flags = F_VOICED, .f6 = 4500, .b4 = 300, .b5 = 300, .b6 = 500};
    SegRun r = {.k = &k,
                .ts = {1, 1, 1},
                .seg_ms = 100,
                .bw12 = 1,
                .bw3 = 1,
                .prev_index = -1,
                .next_index = -1};
    float f[] = {500, 1600, 2700}, bw[] = {70, 110, 150};
    synth_init(&syn, NULL);
    configure_motion(&r);
    for (int i = 0; i < 6; i++) {
        syn.curr_F[i] = 400 + i * 650;
        syn.curr_BW[i] = 100;
    }
    struct synth split = syn;
    r.todo = SYNTH_FRAME;
    set_tract(&syn, &r, &k, f, bw, 0, 0, 0, 0, &k);
    r.todo = 1;
    for (int j = 0; j < SYNTH_FRAME; ++j)
        set_tract(&split, &r, &k, f, bw, 0, 0, 0, 0, &k);
    for (int i = 0; i < 6; i++) {
        TEST_ASSERT_TRUE(fabsf(syn.curr_F[i] - split.curr_F[i]) < 0.02f);
        TEST_ASSERT_TRUE(fabsf(syn.curr_BW[i] - split.curr_BW[i]) < 0.002f);
    }
    return 0;
}

static int test_pause_isolates_filters(void)
{
    enum { CAP = sizeof pcm / sizeof pcm[0] / 2 };
    struct event prefix[10], next[10];
    int n = events("S IY1 NG SIL", prefix);
    int m = events("AH1 T AA1 SIL", next);
    for (int source = SYNTH_SOURCE_KLATT; source <= SYNTH_SOURCE_LF; ++source) {
        struct voice v;
        synth_default_voice(&v);
        v.flutter = 0;
        v.source = source;
        synth_init(&syn, &v);
        struct synth fresh = syn;
        TEST_ASSERT_TRUE(synth_speak(&syn, prefix, n, NULL, 0) > 0);
        TEST_ASSERT_TRUE(fresh.ng.rng != syn.ng.rng && fresh.prng != syn.prng);
        /* Compare identical draws while preserving randomness across pauses. */
        fresh.ng.rng = syn.ng.rng;
        fresh.prng = syn.prng;
        int size = synth_speak(&fresh, next, m, pcm, CAP);
        TEST_ASSERT_TRUE(size > 0 && size <= CAP);
        TEST_ASSERT_EQUAL_INT(size, synth_speak(&syn, next, m, pcm + CAP, CAP));
        TEST_ASSERT_TRUE(!memcmp(pcm, pcm + CAP, size * sizeof pcm[0]));
    }
    return 0;
}

static int test_nonpositive_pitch(void)
{
    SegRun r;
    SegPros pr;
    source_fixture(&syn, &r, &pr, SYNTH_SOURCE_KLATT, 185);
    TEST_ASSERT_TRUE(advance_source(&syn, 185, &r) > 0);
    TEST_ASSERT_TRUE(advance_source(&syn, -0.3f, &r) == 0);
    TEST_ASSERT_TRUE(!syn.source_active && syn.phase == 0);
    TEST_ASSERT_TRUE(advance_source(&syn, 0, &r) == 0 && !syn.source_active);
    TEST_ASSERT_TRUE(advance_source(&syn, 185, &r) > 0 && syn.source_active);
    return 0;
}

static int test_acoustics(void)
{
    TEST_VERIFY(test_overlapping_envelopes);
    TEST_VERIFY(test_partial_frame_clock);
    TEST_VERIFY(test_pause_isolates_filters);
    TEST_VERIFY(test_nonpositive_pitch);
    TEST_VERIFY(test_acoustic_features);
    TEST_VERIFY(test_render_copied_rows);
#if SYNTH_SAMPLE_RATE >= 14000
    TEST_VERIFY(test_wideband_vowel_source);
#endif
    TEST_VERIFY(test_velar_jet_context);
    TEST_VERIFY(test_vowel_nucleus);
    TEST_VERIFY(test_pulse_depth_handoff);
    TEST_VERIFY(test_voiced_transition_room);
    TEST_VERIFY(test_velar_spacing);
    TEST_VERIFY(test_release_drive);
    TEST_VERIFY(test_pulse_balance);
    TEST_VERIFY(test_place_transitions);
    TEST_VERIFY(test_cascade_ramp);
#if SYNTH_SAMPLE_RATE == 22050 || SYNTH_SAMPLE_RATE == 48000
    TEST_VERIFY(test_consonant_treble);
#endif
    TEST_VERIFY(test_transition_noise);
    TEST_VERIFY(test_contextual_nasal);
    TEST_VERIFY(test_vowel_balance);
    TEST_VERIFY(test_text_context);
    TEST_ASSERT_TRUE(sizeof(SegPros) == 5 * sizeof(float));
    TEST_VERIFY(test_pause_only_at_punctuation);
    TEST_VERIFY(test_no_doubled_consonants);
    TEST_VERIFY(test_common_words_come_from_the_dictionary);
    TEST_VERIFY(test_dictionary_holds_forty_thousand_words);
    TEST_VERIFY(test_apostrophes);
    TEST_VERIFY(test_wind_pronunciation);
    TEST_VERIFY(test_aspiration_source_calibration);
    TEST_VERIFY(test_breath_bandwidth_floor);
    TEST_VERIFY(test_ing_suffix_is_unstressed_in_rule_words);
    TEST_VERIFY(test_function_words_are_unstressed);
    TEST_VERIFY(test_speaking_rate);
    TEST_VERIFY(test_speaking_pitch_is_a_young_woman);
    TEST_VERIFY(test_f0_follows_the_fujisaki_accent_response);
    TEST_VERIFY(test_accent_schedule);
    TEST_VERIFY(test_long_text_is_not_cut);
    TEST_VERIFY(test_target_composition);
    TEST_VERIFY(test_measure_matches_render);
    TEST_VERIFY(test_reset_preserves_voice_calibration);
    TEST_VERIFY(test_rule9_looks_past_a_sonorant);
    TEST_VERIFY(test_rule9_factors);
    TEST_VERIFY(test_rule2_covers_the_rhyme);
    TEST_VERIFY(test_flap_has_its_own_duration);
    TEST_VERIFY(test_diphthong_offglide_b1);
    TEST_VERIFY(test_sibilant_levels_match_jongman);
    TEST_VERIFY(test_parallel_calibration);
    TEST_VERIFY(test_rate_normalized_parallel_f6);
    TEST_VERIFY(test_glottal_aliasing);
    TEST_VERIFY(test_lf_source);
    TEST_VERIFY(test_lf_shape_parameters_control_the_spectrum);
    TEST_VERIFY(test_lf_voice_render);
    TEST_VERIFY(test_jitter_and_shimmer);
    TEST_VERIFY(test_pulse_variation);
    TEST_VERIFY(test_pressure_at_cycle_boundary);
    TEST_VERIFY(test_open_interval_breath);
#if SYNTH_NCAS >= 13 &&                                                        \
    (SYNTH_SAMPLE_RATE == 22050 || SYNTH_SAMPLE_RATE == 48000)
    TEST_VERIFY(test_cascade_color);
#endif
    TEST_VERIFY(test_noise_follows_live_voicing);
    TEST_VERIFY(test_source_continuity);
    TEST_VERIFY(test_source_clock);
    TEST_VERIFY(test_source_shape_continuity);
    TEST_VERIFY(test_nasal_source_continuity);
    TEST_VERIFY(test_nasal_tract_continuity);
    TEST_VERIFY(test_voiceless_stops_are_aspirated);
    TEST_VERIFY(test_voiced_stops_have_no_silent_gap);
    TEST_VERIFY(test_stop_vot_and_closure_voicing);
    TEST_VERIFY(test_stops_before_consonants_are_not_aspirated);
    TEST_VERIFY(test_rule_words_keep_full_vowels);
    TEST_VERIFY(test_f1_at_stop_release);
    TEST_VERIFY(test_substrate_glides_between_vowels);
    TEST_VERIFY(test_substrate_locus_blend_for_labials);
    TEST_VERIFY(test_substrate_hh_glides_between_vowels);
    TEST_VERIFY(test_substrate_leaves_other_consonants_alone);
    TEST_VERIFY(test_raw_burst_gate);
    TEST_VERIFY(test_final_frication_is_not_faded);
    TEST_VERIFY(test_weak_fricative_levels_match_jongman);
    TEST_VERIFY(test_unstressed_vowels_keep_their_quality);
    TEST_VERIFY(test_word_boundaries);
    TEST_VERIFY(test_word_final_z_voicing);
    TEST_VERIFY(test_transition_runs_during_aspiration);
    TEST_VERIFY(test_word_initial_vowel_is_laryngealized);
    TEST_VERIFY(test_formants_stay_ordered);
    TEST_VERIFY(test_velar_burst_before_front_vowel);
    TEST_VERIFY(test_phrase_tunes);
    TEST_VERIFY(test_phrase_emphasis);
    TEST_VERIFY(test_modal_vowel_timing);
    TEST_VERIFY(test_final_t_release);
    TEST_VERIFY(test_phrase_prominence);
    TEST_VERIFY(test_gesture_timing);
    TEST_VERIFY(test_phonation_timing);
    TEST_VERIFY(test_velum_motion);
    TEST_VERIFY(test_pressure_release);
    TEST_VERIFY(test_focus_and_motion);
    TEST_VERIFY(test_friction_and_pressure_carry);
    TEST_VERIFY(test_labial_transients);
    TEST_VERIFY(test_liquid_context);
    TEST_VERIFY(test_sonorant_drives);
    TEST_VERIFY(test_liquid_audio);
    TEST_VERIFY(test_phrase_tail_budget);
    TEST_VERIFY(test_final_p_vent);
    TEST_VERIFY(test_contextual_drive);
    TEST_VERIFY(test_tap_contact);
    TEST_VERIFY(test_nasal_vowel_motion);
    TEST_VERIFY(test_labial_onset_path);
    TEST_VERIFY(test_vowels_match_hillenbrand_women);
    return 0;
}

int main(void)
{
    TEST_VERIFY(test_acoustics);
    printf("%d tests passed\n", tests_run);
    return tests_failed != 0;
}
