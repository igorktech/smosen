/* Independent scan oracle for the cached planner. */
#include "../src/synth_plan.c"
#include "test.h"
#include <stdio.h>
static int oracle_vowel(const struct utt *u, int i, int d)
{
    for (int j = i + d; j >= 0 && j < u->n; j += d) {
        unsigned f = seg_flags(u, j);
        if (f & F_PAUSE)
            return -1;
        if (f & F_VOWEL)
            return j;
    }
    return -1;
}

static void oracle_analyse(const struct utt *u, int i, SegPos *p)
{
    p->idx = u->ix[i];
    p->stress = u->st[i];
    p->syllabic = (seg_flags(u, i) & F_VOWEL) != 0;
    if (!p->syllabic) {
        int v = oracle_vowel(u, i, +1);
        if (v < 0)
            v = oracle_vowel(u, i, -1);
        if (v >= 0)
            p->stress = u->st[v];
    }
    p->prev = seg_neighbour(u, i, -1);
    p->next = seg_neighbour(u, i, +1);
    p->phrase_initial = p->prev < 0;
    p->final_rhyme = oracle_vowel(u, i, +1) < 0;

    int fs = 0;
    p->foot_initial = 1;
    for (int j = i; j >= 0; j--) {
        unsigned g = seg_flags(u, j);
        if (j < i && (g & F_PAUSE))
            break;
        if (j < i)
            p->foot_initial = 0;
        if ((g & F_VOWEL) && (j < i || p->syllabic)) {
            fs++;
            if (u->st[j] == PRIMARY)
                break;
        }
    }
    if (!p->foot_initial && !p->syllabic) {
        int v = oracle_vowel(u, i, +1);
        p->foot_initial = v >= 0 && u->st[v] == PRIMARY;
    }
    p->foot_final = 1;
    for (int j = i + 1; j < u->n; j++) {
        unsigned g = seg_flags(u, j);
        if (g & F_PAUSE)
            break;
        if (g & F_VOWEL) {
            if (u->st[j] == PRIMARY)
                break;
            fs++;
            p->foot_final = 0;
        }
    }
    p->foot_syl = fs < 1 ? 1 : fs;
}

static void oracle_substrate(const struct utt *u, const int *len, int i,
                             SegRun *r)
{
    r->run_off = r->run_len = 0;
    if (seg_flags(u, i) & (F_VOWEL | F_PAUSE)) {
        r->sub_v1 = r->sub_v2 = r->sub_s1 = r->sub_s2 = -1;
        return;
    }
    int v1 = oracle_vowel(u, i, -1);
    int v2 = oracle_vowel(u, i, +1);
    int left = v1 >= 0 ? v1 + 1 : 0;
    int right = v2 >= 0 ? v2 - 1 : u->n - 1;

    if (v1 < 0)
        for (int j = i - 1; j >= 0; j--)
            if (seg_flags(u, j) & F_PAUSE) {
                left = j + 1;
                break;
            }
    if (v2 < 0)
        for (int j = i + 1; j < u->n; j++)
            if (seg_flags(u, j) & F_PAUSE) {
                right = j - 1;
                break;
            }

    r->sub_v1 = v1 >= 0 ? u->ix[v1] : -1;
    r->sub_v2 = v2 >= 0 ? u->ix[v2] : -1;
    r->sub_s1 = v1 >= 0 ? u->st[v1] : -1;
    r->sub_s2 = v2 >= 0 ? u->st[v2] : -1;
    for (int j = left; j <= right; j++) {
        r->run_len += len[j];
        if (j < i)
            r->run_off += len[j];
    }
}

static int oracle_coda(const struct utt *u, int i, int row)
{
    int j = i + 1;
    while (j < u->n && u->ix[j] != row)
        j++;
    return j < u->n && oracle_vowel(u, j, +1) < 0;
}

static void oracle_look(const struct utt *u, int i, SegPos pos, int idx,
                        SegRun *r)
{
    int nxt = -1, nj = -1, nv = 0, seen = 0;
    for (int j = i + 1; j < u->n; j++) {
        int ni = u->ix[j];
        unsigned f = synth_phones[ni].flags;
        if (f & F_PAUSE)
            break;
        if (synth_phones[ni].f1 > 0)
            nxt = ni, nj = j;
        if (!seen)
            nv = (nxt >= 0) && !(f & F_VOICED), seen = 1;
        if ((f & F_SHAPELESS) && nxt >= 0)
            continue;
        break;
    }
    int pf = seg_neighbour(u, i, +1) < 0;
    int next_coda =
        nxt >= 0 && is_oral_stop(&synth_phones[nxt]) && oracle_coda(u, i, nxt);
    int next_dark_l = nxt == PH_L && oracle_coda(u, i, nxt);
    stop_context(u, i, idx, &r->c);
    r->k = &synth_phones[idx];
    r->next_index = nxt;
    r->next_voiceless = nv;
    r->phrase_final = pf;
    r->next_coda = next_coda;
    r->next_dark_l = next_dark_l;
    r->prev_index = pos.prev >= 0 ? u->ix[pos.prev] : -1;
    r->next_stress = nj >= 0 ? u->st[nj] : UNSTRESSED;
    r->creak = (synth_phones[idx].flags & F_VOWEL) && u->ws[i] &&
               pos.prev >= 0 && (seg_flags(u, pos.prev) & F_VOWEL);
    r->cv_lead = 0.0f;
    if (r->prev_index >= 0 && is_oral_stop(&synth_phones[r->prev_index]) &&
        !(synth_phones[r->prev_index].flags & F_VOICED)) {
        SegPos pp;
        Stop c;
        float burst;
        oracle_analyse(u, pos.prev, &pp);
        stop_context(u, pos.prev, r->prev_index, &c);
        if (!release_follows(u, pos.prev, &c))
            stop_release(&synth_phones[r->prev_index], &c,
                         pp.stress == UNSTRESSED, &burst, &r->cv_lead);
    }
}

static unsigned rng = 7;
static unsigned random_value(void)
{
    rng = rng * 1664525u + 1013904223u;
    return rng;
}
static int test_plan(void)
{
    struct utt u;
    struct voice v;
    struct event ev[SYNTH_MAX_SEQ];
    SegPros pr[SYNTH_MAX_SEQ];
    int len[SYNTH_MAX_SEQ], segments = 0;
    synth_default_voice(&v);
    for (int i = 0; i < ROWS; i++)
        TEST_ASSERT_TRUE(i == PH_AX || (synth_phones[i].flags & F_PAUSE) ||
                         synth_phones[i].f1 > 0);
    for (int trial = 0; trial < 1000; trial++) {
        int n = trial < 8 ? SYNTH_MAX_SEQ
                          : 1 + (int)(random_value() % SYNTH_MAX_SEQ);
        for (int i = 0; i < n; i++) {
            unsigned value = random_value();
            ev[i].ph = (Phoneme)((value >> 8) % PH_COUNT);
            if (trial < 2)
                ev[i].ph = PH_S;
            if (trial == 2)
                ev[i].ph = PH_AA;
            if (trial == 3)
                ev[i].ph = PH_SIL;
            if (trial == 4 && i % 2)
                ev[i].ph = PH_SIL;
            if (trial == 5)
                ev[i].ph = i % 3 ? PH_N : PH_AA;
            if (trial == 6)
                ev[i].ph = PH_HH;
            if (trial == 7)
                ev[i].ph = i % 8 ? PH_HH : PH_T;
            ev[i].stress = (unsigned char)((value >> 16) % 4);
            ev[i].word_start = (value >> 20) & 1;
            ev[i].tune = (unsigned char)((value >> 24) % 3);
        }
        v.speed = 10 + trial % 991;
        int total = synth_plan_utterance(&v, ev, n, &u, pr);
        TEST_ASSERT_TRUE(total >= 0 && u.offset[0] == 0 &&
                         u.offset[n] == total);
        TEST_ASSERT_TRUE(synth_measure(&v, ev, n) == total);
        for (int i = 0; i < n; i++)
            len[i] = u.offset[i + 1] - u.offset[i];
        for (int i = 0; i < n; i++) {
            SegPos a, b;
            analyse(&u, i, &a);
            oracle_analyse(&u, i, &b);
            TEST_ASSERT_TRUE(memcmp(&a, &b, sizeof a) == 0);
            SegRun x = {0}, y = {0};
            speak_look(&u, i, a, u.ix[i], &x);
            oracle_look(&u, i, b, u.ix[i], &y);
            TEST_ASSERT_TRUE(x.k == y.k && memcmp(&x.c, &y.c, sizeof x.c) == 0);
            TEST_ASSERT_TRUE(x.next_index == y.next_index &&
                             x.next_voiceless == y.next_voiceless);
            TEST_ASSERT_TRUE(x.phrase_final == y.phrase_final &&
                             x.next_coda == y.next_coda);
            TEST_ASSERT_TRUE(x.next_dark_l == y.next_dark_l &&
                             x.prev_index == y.prev_index);
            TEST_ASSERT_TRUE(x.next_stress == y.next_stress &&
                             x.creak == y.creak && x.cv_lead == y.cv_lead);
            substrate_run(&u, i, &x);
            oracle_substrate(&u, len, i, &y);
            TEST_ASSERT_TRUE(x.sub_v1 == y.sub_v1 && x.sub_v2 == y.sub_v2);
            TEST_ASSERT_TRUE(x.sub_s1 == y.sub_s1 && x.sub_s2 == y.sub_s2);
            TEST_ASSERT_TRUE(x.run_off == y.run_off && x.run_len == y.run_len);
            segments++;
        }
    }
    printf("cached planner matches scan oracle: 1000 phrases, %d segments\n",
           segments);
    return 0;
}

int main(void)
{
    TEST_VERIFY(test_plan);
    printf("%d tests passed\n", tests_run);
    return tests_failed != 0;
}
