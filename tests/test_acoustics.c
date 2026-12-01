#include "test.h"
#include "../src/synth_plan.c"
#include "../src/synth.c"
#include "../src/tts.h"
#include "../src/words.h"
#include <ctype.h>
#include <stdio.h>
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
    double t, want, worst = 0;
    int k, n = 0;

    s.f0_smooth = 0;
    smooth_f0(&s, 100);
    for (k = 0; k < 4; k++) {
        for (; n < ms[k] * SYNTH_SAMPLE_RATE / 1000; n++)
            smooth_f0(&s, 200);
        t = ms[k] / 1000.0;
        want = 100 + 100 * (1 - (1 + 20 * t) * exp(-20 * t));
        if (fabs(s.f0_smooth - want) > worst)
            worst = fabs(s.f0_smooth - want);
        printf("      step 100 -> 200 Hz after %3d ms: %.1f Hz (Fujisaki: "
               "%.1f)\n",
               ms[k], s.f0_smooth, want);
    }
    TEST_ASSERT_TRUE(worst <= 1.0);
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

static double par_ref_at(float F, float BW, float sr)
{
    if (sr == 10000.0f)
        return 1.0;
    return sqrt(res_band_power(F, BW, 10000.0f) /
                (res_band_power(F, BW, sr) + SYNTH_EPS));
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
            r.done =
                (int)((step + 1) * synth_timing.onset_ms * SYNTH_SR / 4000.0f);
            r.todo = 1;
            a.source_active = 1;
            a.source_oq = r.open_quotient;
            b = a;
            q = r;
            a.phase = 0.1f;
            b.phase = 0.6f;
            render_frame_samples(&a, &r);
            render_frame_samples(&b, &q);
            ratios[step] = a.asp_lp != 0.0f ? b.asp_lp / a.asp_lp : -1.0f;
        }
        TEST_ASSERT_TRUE(fabsf(ratios[0] - 0.9267767f) < 0.002f &&
                         fabsf(ratios[1] - 0.75f) < 0.002f &&
                         fabsf(ratios[2] - 0.5732233f) < 0.002f);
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
    double r0, s0, r1, s1;

    synth_default_voice(&v);
    TEST_ASSERT_TRUE(v.jitter > 0 && v.jitter < 2 && v.shimmer > 0 &&
                     v.shimmer < 1);
    v.flutter = v.declination = 0;
    v.jitter = v.shimmer = 0;
    cycles(&v, &r0, &s0);
    v.jitter = 2;
    v.shimmer = 1;
    cycles(&v, &r1, &s1);
    printf("      held vowel, cycle to cycle: jitter %.2f -> %.2f %%, shimmer "
           "%.2f -> %.2f %%\n",
           r0, r1, s0, s1);
    TEST_ASSERT_TRUE(r1 > 3 * r0);
    TEST_ASSERT_TRUE(s1 > 2 * s0 + 0.5);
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
    TEST_ASSERT_TRUE(f1 == synth_phones[PH_AA].f1 && d[0] == s[0]);
    vowel_onset("AH0 HH AA1 SIL", 780, d, s);
    TEST_ASSERT_TRUE(d[0] == s[0] && d[1] == s[1] && d[2] == s[2]);
    return 0;
}

static int test_burst_onset_is_abrupt(void)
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

static void probe_seg(const char *text, int seg)
{
    struct voice v;

    synth_default_voice(&v);
    utterance(text, &pu);
    compute_prosody(&pu, v.declination, v.pitch, ppr);
    pu.offset[0] = 0;
    for (int i = 0; i < pu.n; i++)
        pu.offset[i + 1] = pu.offset[i] + seg_samples(&v, &pu, i, ppr);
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

static double pulse_alternation(const char *text, int seg)
{
    struct event ev[16];
    double c = exp(-2 * SYNTH_PI * 400.0 / SYNTH_SAMPLE_RATE), y1 = 0, y2 = 0;
    double prev = 0, peak = 0, amp[64], d = 0, sum = 0;
    int i, n = 0, end;

    synth_init(&syn, NULL);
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
    double creak, plain;

    creak = pulse_alternation("S IY1 #IY1 V SIL", 2);
    plain = pulse_alternation("S IY1 IY1 V SIL", 2);
    printf("      pulse-to-pulse change at the vowel onset: see Eve %.2f, "
           "one word %.2f\n",
           creak, plain);
    TEST_ASSERT_TRUE(creak > 2 * plain + 0.1);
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
    compute_prosody(&u, 18, 165, pr);
    end[0] = pr[1].f0b;
    utterance("M AA1 SIL,", &u);
    compute_prosody(&u, 18, 165, pr);
    end[1] = pr[1].f0b;
    utterance("M AA1 SIL?", &u);
    compute_prosody(&u, 18, 165, pr);
    end[2] = pr[1].f0b;
    TEST_ASSERT_TRUE(end[0] < end[1] && end[1] < end[2]);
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

static int test_acoustics(void)
{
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
    TEST_VERIFY(test_rate_normalized_parallel_f6);
    TEST_VERIFY(test_glottal_aliasing);
    TEST_VERIFY(test_lf_source);
    TEST_VERIFY(test_lf_shape_parameters_control_the_spectrum);
    TEST_VERIFY(test_lf_voice_render);
    TEST_VERIFY(test_jitter_and_shimmer);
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
    TEST_VERIFY(test_burst_onset_is_abrupt);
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
    TEST_VERIFY(test_vowels_match_hillenbrand_women);
    return 0;
}

int main(void)
{
    TEST_VERIFY(test_acoustics);
    printf("%d tests passed\n", tests_run);
    return tests_failed != 0;
}
