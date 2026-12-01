#include "synth_internal.h"
#include <math.h>
#include <limits.h>
#include <string.h>

// clang-format off
const PhoneK80 synth_phones[ROWS] = {
    [PH_IY] = {F_VOWEL|F_VOICED, P_NONE, 155, 55, 58, 0, 0, 343, 2323, 3001, DEF_F4, DEF_F5, DEF_F6, 45, 200, 400, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 321, 2380, 3001, 60, 200, 400},
    [PH_IH] = {F_VOWEL|F_VOICED, P_NONE, 135, 40, 57, 0, 0, 429, 2034, 2687, DEF_F4, DEF_F5, DEF_F6, 50, 100, 140, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 504, 1808, 2718, 50, 100, 140},
    [PH_EH] = {F_VOWEL|F_VOICED, P_NONE, 150, 70, 57, 0, 0, 588, 1803, 2604, DEF_F4, DEF_F5, DEF_F6, 60, 90, 200, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 688, 1642, 2635, 60, 90, 200},
    [PH_AE] = {F_VOWEL|F_VOICED, P_NONE, 230, 80, 59, 0, 0, 591, 1930, 2595, DEF_F4, DEF_F5, DEF_F6, 70, 150, 320, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 620, 1732, 2638, 70, 100, 320},
    [PH_AA] = {F_VOWEL|F_VOICED, P_NONE, 240, 100, 59, 0, 0, 756, 1309, 2535, DEF_F4, DEF_F5, DEF_F6, 130, 70, 160, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_AO] = {F_VOWEL|F_VOICED, P_NONE, 240, 100, 59, 0, 0, 656, 1023, 2521, DEF_F4, DEF_F5, DEF_F6, 90, 100, 80, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 689, 1075, 2551, 90, 100, 80},
    [PH_UH] = {F_VOWEL|F_VOICED, P_NONE, 160, 60, 57, 0, 0, 469, 1123, 2435, DEF_F4, DEF_F5, DEF_F6, 80, 100, 80, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 521, 1204, 2476, 80, 100, 80},
    [PH_UW] = {F_VOWEL|F_VOICED, P_NONE, 210, 70, 57, 0, 0, 380, 992, 2355, DEF_F4, DEF_F5, DEF_F6, 65, 110, 140, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 347, 714, 2355, 65, 110, 140},
    [PH_AH] = {F_VOWEL|F_VOICED, P_NONE, 140, 60, 57, 0, 0, 621, 1181, 2548, DEF_F4, DEF_F5, DEF_F6, 80, 50, 140, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_ER] = {F_VOWEL|F_VOICED, P_NONE, 180, 80, 58, 0, 0, 475, 1379, 1711, DEF_F4, DEF_F5, DEF_F6, 100, 60, 110, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 424, 1423, 1711, 100, 60, 110},
    [PH_EY] = {F_VOWEL|F_VOICED, P_NONE, 190, 100, 58, 0, 0, 476, 2090, 2692, DEF_F4, DEF_F5, DEF_F6, 70, 100, 200, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 327, 2454, 2777, 55, 100, 200},
    [PH_AY] = {F_VOWEL|F_VOICED, P_NONE, 250, 150, 59, 0, 0, 660, 1200, 2550, DEF_F4, DEF_F5, DEF_F6, 100, 70, 200, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 400, 1880, 2500, 70, 100, 200},
    [PH_OY] = {F_VOWEL|F_VOICED, P_NONE, 280, 150, 58, 0, 0, 550, 960, 2400, DEF_F4, DEF_F5, DEF_F6, 80, 50, 130, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 360, 1820, 2450, 60, 50, 160},
    [PH_AW] = {F_VOWEL|F_VOICED, P_NONE, 260, 100, 59, 0, 0, 640, 1230, 2550, DEF_F4, DEF_F5, DEF_F6, 80, 70, 140, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 420, 940, 2350, 80, 70, 80},
    [PH_OW] = {F_VOWEL|F_VOICED, P_NONE, 220, 80, 58, 0, 0, 498, 910, 2459, DEF_F4, DEF_F5, DEF_F6, 80, 70, 70, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 415, 745, 2459, 80, 70, 70},
    [PH_W] = {F_VOICED, P_LABIAL, 80, 60, 47, 0, 0, 290, 610, 2150, DEF_F4, DEF_F5, DEF_F6, 50, 80, 60, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_Y] = {F_VOICED, P_PALATAL, 80, 40, 47, 0, 0, 260, 2070, 3020, DEF_F4, DEF_F5, DEF_F6, 40, 250, 500, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_L] = {F_VOICED, P_ALVEOLAR, 80, 40, 47, 0, 0, 310, 1050, 2880, DEF_F4, DEF_F5, DEF_F6, 50, 100, 280, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_R] = {F_VOICED, P_ALVEOLAR, 80, 30, 47, 0, 0, 310, 1060, 1380, DEF_F4, DEF_F5, DEF_F6, 70, 100, 120, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},

    [PH_M] = {F_VOICED, P_LABIAL, 70, 60, 53, 0, 0, 480, 1270, 2130, DEF_F4, DEF_F5, DEF_F6, 40, 200, 200, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 270, 450, 0, 0, 0, 0, 0, 0},
    [PH_N] = {F_VOICED, P_ALVEOLAR, 60, 50, 52, 0, 0, 480, 1340, 2470, DEF_F4, DEF_F5, DEF_F6, 40, 300, 300, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 270, 450, 0, 0, 0, 0, 0, 0},
    [PH_NG] = {F_VOICED, P_VELAR, 95, 60, 52, 0, 0, 350, 1700, 2400, DEF_F4, DEF_F5, DEF_F6, 40, 300, 300, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 270, 450, 0, 0, 0, 0, 0, 0},
    [PH_F] = {F_FRICVL, P_LABIAL, 100, 80, 0, 57, 0, 340, 1100, 2080, DEF_F4, DEF_F5, DEF_F6, 200, 120, 150, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 57, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_TH] = {F_FRICVL, P_DENTAL, 90, 60, 0, 65, 0, 320, 1290, 2540, DEF_F4, DEF_F5, DEF_SIB_F6, 200, 90, 200, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 28, 48, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_S] = {F_FRICVL, P_ALVEOLAR, 95, 60, 0, 60, 0, 320, 1390, 2530, DEF_F4, DEF_F5, DEF_SIB_F6, 200, 80, 200, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 52, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_SH] = {F_FRICVL, P_PALATAL, 105, 80, 0, 55, 0, 300, 1840, 2750, DEF_F4, DEF_F5, DEF_SIB_F6, 200, 100, 300, DEF_B4, DEF_B5, DEF_B6, 0, 0, 57, 48, 48, 46, 0, 0, 0, 0, 0, 0, 0, 0, 0},

    [PH_HH] = {F_SHAPELESS, P_GLOTTAL, 80, 20, 0, 0, 55, 300, 1500, 2500, DEF_F4, DEF_F5, DEF_F6, 200, 200, 200, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_V] = {F_VOICED, P_LABIAL, 60, 40, 47, 50, 0, 220, 1100, 2080, DEF_F4, DEF_F5, DEF_F6, 60, 90, 120, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 57, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_DH] = {F_VOICED, P_DENTAL, 50, 30, 47, 50, 0, 270, 1290, 2540, DEF_F4, DEF_F5, DEF_SIB_F6, 60, 80, 170, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 28, 48, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_Z] = {F_VOICED, P_ALVEOLAR, 75, 40, 47, 50, 0, 240, 1390, 2530, DEF_F4, DEF_F5, DEF_SIB_F6, 70, 60, 180, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 52, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_ZH] = {F_VOICED, P_PALATAL, 70, 40, 47, 50, 0, 300, 1840, 2750, DEF_F4, DEF_F5, DEF_SIB_F6, 70, 60, 180, DEF_B4, DEF_B5, DEF_B6, 0, 0, 57, 48, 48, 46, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_P] = {F_PLOSIVE|F_STOPVL, P_LABIAL, 90, 50, 0, 60, 55, 400, 1100, 2150, DEF_F4, DEF_F5, DEF_F6, 300, 150, 220, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 63, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_T] = {F_PLOSIVE|F_STOPVL, P_ALVEOLAR, 75, 50, 0, 60, 55, 400, 1600, 2600, DEF_F4, DEF_F5, DEF_SIB_F6, 300, 120, 250, DEF_B4, DEF_B5, DEF_B6, 0, 0, 30, 45, 57, 63, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_K] = {F_VELAR|F_PLOSIVE|F_STOPVL, P_VELAR, 80, 60, 0, 60, 55, 300, 1990, 2850, DEF_F4, DEF_F5, DEF_SIB_F6, 250, 160, 330, DEF_B4, DEF_B5, DEF_B6, 0, 0, 53, 43, 45, 45, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_B] = {F_PLOSIVE|F_VOICED, P_LABIAL, 85, 60, 45, 60, 0, 200, 1100, 2150, DEF_F4, DEF_F5, DEF_F6, 60, 110, 130, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 63, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_D] = {F_PLOSIVE|F_VOICED, P_ALVEOLAR, 75, 50, 45, 60, 10, 200, 1600, 2600, DEF_F4, DEF_F5, DEF_SIB_F6, 60, 100, 170, DEF_B4, DEF_B5, DEF_B6, 0, 0, 47, 60, 62, 60, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_G] = {F_VELAR|F_PLOSIVE|F_VOICED, P_VELAR, 80, 60, 45, 60, 0, 200, 1990, 2850, DEF_F4, DEF_F5, DEF_SIB_F6, 60, 150, 280, DEF_B4, DEF_B5, DEF_B6, 0, 0, 53, 43, 45, 45, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_CH] = {F_AFFRIC|F_PLOSIVE|F_STOPVL, P_PALATAL, 70, 50, 0, 60, 0, 350, 1800, 2820, DEF_F4, DEF_F5, DEF_SIB_F6, 200, 90, 300, DEF_B4, DEF_B5, DEF_B6, 0, 0, 44, 60, 53, 53, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_JH] = {F_AFFRIC|F_PLOSIVE|F_VOICED, P_PALATAL, 70, 50, 47, 50, 0, 260, 1800, 2820, DEF_F4, DEF_F5, DEF_SIB_F6, 60, 80, 270, DEF_B4, DEF_B5, DEF_B6, 0, 0, 44, 60, 53, 53, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [DX] = {F_VOICED, P_ALVEOLAR, 30, 20, 45, 0, 0, 350, 1600, 2600, DEF_F4, DEF_F5, DEF_F6, 60, 100, 170, DEF_B4, DEF_B5, DEF_B6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    [PH_SIL] = {F_PAUSE, P_NONE, 200, 200, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
};
// clang-format on

const struct AlloConfig synth_allo = {
    .vot_vl = 40,
    .vot_deasp = 12,
    .vot_k = 65,
    .burst = 5,
    .burst_t = 22,
    .burst_d = 18,
    .burst_k = 16,
    .burst_k_coda = 8,
    .burst_pt = 18,
    .affric = 70,
    .tr_burst = 20,
    .tr_vot = 50,
    .clos_n = 14,
    .clos_coda = 32,
    .clos_pt = 18,
    .coda_asp = 35,
    .coda_k_asp = 32,
    .coda_t_asp = 16,
    .coda_ah = 55,
    .coda_t_ah = 48,
    .coda_k_ah = 60,
    .coda_k_av = 40,
    .coda_k_rise = 12,
    .coda_k_fade = 12,
    .pt_af = 60,

    .gf_t = SYNTH_SR < 14000.0f ? 0.48f : 0.30f,
    .bw3_k = 900,
    .vot_unstr = 6,
    .fade_into_t = 12,
    .af_s = 70,
    .af_weak = 12,
    .velar_bend = 72,
    .f1_hold = 180,
    .b1_h = 300,
    .k_f2 = 1200,
    .k_f3 = 2000,
    .k_w = 0.42f,
};

const struct ProsConfig synth_pros = {
    .hat = 0.189f,
    .accent = 0.267f,
    .accent_k = 0.25f,
    .fall = 0.79f,
    .pause_continue = 180,
    .pause_stop = 350,
    .smooth_ms = 50.0f,
    .pert_ms = 40.0f,
    .pert_vl = 0.06f,
    .pert_vd = -0.015f,
    .amp_decl = 5.3f,
    .co_ms = 40.0f,
    .diph_hold = 0.30f,
};

const struct TimingConfig synth_timing = {
    .onset_ms = 8,
    .affric_edge = 8,
    .burst_long = 14,
    .edge_long = 0.65f,
    .edge_short = 0.5f,
    .asp_tail = 0.6f,
    .vd_fall = 6,
    .dx_onset = 8,
    .kh_voice_span = 0.40f,
    .kh_voice_level = 0.55f,
    .ramp_ms = 5,
    .ramp_rate = 0.2f,
    .af_rise_frac = 0.55f,
    .imp_onset = 0.25f,
    .tau_plos = 8,
    .tau_r = 10,
    .tau_nasal = 10,
    .tau_vowel = 15,
    .tau_cons = 22,
    .tau_frac = 0.25f,
    .settle = 3,
    .out_liquid = 0.70f,
    .out_plos = 0.45f,
    .out_alv = 28,
    .fade_end = 10,
    .fade_fric = 8,
    .fade_vd = 5,
    .fade_vl = 2,
    .fade_dx = 8,
    .clos_unreleased = 14,
    .unstr_bw = 1.12f,
    .oq_primary = 0.85f,
    .oq_min = 0.10f,
    .creak_di = 0.8f,
    .creak_ms = 40,
};

struct rules {
    float r2, r3, r4, r5, r6, r7, r9, r10, mindur;
};

static void stop_release(const PhoneK80 *k, const Stop *c, int unstressed,
                         float *burst, float *asp)
{
    int is_affric = (k->flags & F_AFFRIC) != 0;
    int is_velar = (k->flags & F_VELAR) != 0;
    if (c->unreleased) {
        *burst = *asp = 0.0f;
        return;
    }
    if (is_affric)
        *burst = synth_allo.affric;
    else if (c->tr_affric)
        *burst = synth_allo.tr_burst;
    else if (c->cluster_p)
        *burst = synth_allo.burst_pt;
    else if (c->coda_kh)
        *burst = synth_allo.coda_k_rise;
    else if (is_velar)
        *burst = c->coda ? synth_allo.burst_k_coda : synth_allo.burst_k;
    else if (id(k) == PH_T)
        *burst = synth_allo.burst_t;
    else if (id(k) == PH_D)
        *burst = synth_allo.burst_d;
    else
        *burst = synth_allo.burst;
    *asp = 0.0f;
    if (is_affric || !(k->flags & F_PLOSIVE) || c->cluster_p || c->mid ||
        (k->flags & F_VOICED))
        return;
    if (c->deasp)
        *asp = synth_allo.vot_deasp;
    else if (c->tr_affric)
        *asp = synth_allo.tr_vot;
    else if (c->coda_th)
        *asp = synth_allo.coda_t_asp;
    else if (c->coda)
        *asp = is_velar ? synth_allo.coda_k_asp : synth_allo.coda_asp;
    else if (is_velar)
        *asp = synth_allo.vot_k;
    else
        *asp = synth_allo.vot_vl;

    if (unstressed && !c->coda && !c->coda_th && !c->coda_kh &&
        !(k->flags & F_VOICED) && !c->deasp && *asp > synth_allo.vot_unstr)
        *asp -= synth_allo.vot_unstr;
}

static unsigned seg_flags(const struct utt *u, int i)
{
    return i < 0 || i >= u->n ? 0 : synth_phones[u->ix[i]].flags;
}

static int seg_neighbour(const struct utt *u, int i, int d)
{
    int j = i + d;
    return j < 0 || j >= u->n || (seg_flags(u, j) & F_PAUSE) ? -1 : j;
}

static int vowel_in_phrase(const struct utt *u, int i, int d)
{
    return d < 0 ? u->vowel_prev[i] : u->vowel_next[i];
}

static void analyse(const struct utt *u, int i, SegPos *p)
{
    p->idx = u->ix[i];
    p->stress = u->st[i];
    p->syllabic = (seg_flags(u, i) & F_VOWEL) != 0;
    if (!p->syllabic) {
        int v = vowel_in_phrase(u, i, +1);
        if (v < 0)
            v = vowel_in_phrase(u, i, -1);
        if (v >= 0)
            p->stress = u->st[v];
    }
    p->prev = seg_neighbour(u, i, -1);
    p->next = seg_neighbour(u, i, +1);
    p->phrase_initial = p->prev < 0;
    p->final_rhyme = vowel_in_phrase(u, i, +1) < 0;

    p->foot_initial = p->prev < 0 || (p->syllabic && u->st[i] == PRIMARY);
    if (!p->foot_initial && !p->syllabic) {
        int v = vowel_in_phrase(u, i, +1);
        p->foot_initial = v >= 0 && u->st[v] == PRIMARY;
    }
    p->foot_final = u->foot_right[i] == 0;
    int fs = u->foot_left[i] + u->foot_right[i];
    p->foot_syl = fs < 1 ? 1 : fs;
}

static int coda_unreleased_at(const struct utt *u, int i)
{
    int idx = u->ix[i];
    if (idx < 0)
        return 0;
    const PhoneK80 *k = &synth_phones[idx];
    if (!is_oral_stop(k))
        return 0;
    int nx = seg_neighbour(u, i, +1);
    if (nx < 0)
        return 0;
    int ni = u->ix[nx];
    if (ni >= 0 && is_labial(k) && is_alveolar_stop(&synth_phones[ni]))
        return 0;
    return ni >= 0 && is_oral_stop(&synth_phones[ni]);
}

static int next_phone_is(const struct utt *u, int i, int row)
{
    int nx = seg_neighbour(u, i, +1);
    return nx >= 0 && u->ix[nx] == row;
}

static int recode(const struct utt *u, int i)
{
    int k = u->ix[i], nx = seg_neighbour(u, i, +1);
    if ((synth_phones[k].flags & F_SHAPELESS) || nx < 0)
        return k;
    int n = u->ix[nx];
    unsigned nf = synth_phones[n].flags;
    if (k == PH_Z && synth_phones[n].place == P_PALATAL)
        return PH_ZH;
    if (k == PH_S && synth_phones[n].place == P_PALATAL)
        return PH_SH;
    if (k == PH_Z && !u->ws[nx] && !(nf & F_VOICED) && !(nf & F_VOWEL))
        return PH_S;
    if (k == PH_T && n == PH_Y)
        return PH_CH;
    if (k == PH_D && n == PH_Y)
        return PH_JH;
    return k;
}

static void stop_context(const struct utt *u, int i, int row, Stop *c)
{
    const PhoneK80 *k = &synth_phones[row];
    int pv = seg_neighbour(u, i, -1), nx = seg_neighbour(u, i, +1);
    c->deasp = (k->flags & F_STOPVL) && !(k->flags & F_AFFRIC) && pv >= 0 &&
               u->ix[pv] == PH_S && !u->ws[i];
    c->unreleased = coda_unreleased_at(u, i) ||
                    (next_phone_is(u, i, PH_N) && is_alveolar_stop(k));
    c->tr_affric = !c->unreleased && !c->deasp && next_phone_is(u, i, PH_R) &&
                   is_alveolar_stop(k) && !u->ws[nx];
    int final_rhyme = vowel_in_phrase(u, i, +1) < 0;
    int nxi = nx >= 0 ? u->ix[nx] : -1;
    int before_c = nxi >= 0 && !(synth_phones[nxi].flags & F_VOWEL) &&
                   (!is_liquid_glide(&synth_phones[nxi]) || u->ws[nx]);
    c->coda = is_oral_stop(k) && (final_rhyme || before_c);
    c->mid = c->coda && !final_rhyme;
    c->cluster_p = !c->unreleased && c->coda && nx >= 0 && is_labial(k) &&
                   (seg_flags(u, nx) & F_PLOSIVE);
    c->coda_kh = !c->unreleased && c->coda && !c->mid && !c->cluster_p &&
                 (k->flags & F_VELAR) && !(k->flags & F_VOICED);
    c->coda_th = !c->unreleased && c->coda && !c->mid && !c->cluster_p &&
                 is_alveolar_stop(k) && !(k->flags & F_VOICED);
}

/* Klatt (1979, p.290): onset release occupies the following articulation. */
static int release_follows(const struct utt *u, int i, const Stop *c)
{
    const PhoneK80 *k = &synth_phones[u->ix[i]];
    int nx = seg_neighbour(u, i, +1);
    return is_oral_stop(k) && !(k->flags & F_VOICED) && !c->coda &&
           !c->unreleased && nx >= 0 &&
           carries_release(&synth_phones[u->ix[nx]]);
}

static float postvocalic(const PhoneK80 *c)
{
    unsigned f = c->flags;
    if (f & F_VOWEL)
        return 1.20f;
    if ((f & F_VOICED) && !(f & F_PLOSIVE))
        return c->af_db > 0 ? 1.60f : c->fnp > 0 ? 0.85f : 1.0f;
    if (f & F_VOICED)
        return 1.20f;
    if (f & (F_STOPVL | F_FRICVL))
        return 0.70f;
    return 1.0f;
}

static int sonorant_consonant(const PhoneK80 *c)
{
    return is_sonorant(c) && !(c->flags & F_VOWEL);
}

static float rule9(const struct utt *u, int i, int final)
{
    int nx = seg_neighbour(u, i, +1);
    float x = 1.20f;
    if (nx >= 0 && !u->ws[nx]) {
        const PhoneK80 *c = &synth_phones[u->base[nx]];
        int n2 = seg_neighbour(u, nx, +1);
        if (sonorant_consonant(c) && n2 >= 0 && !u->ws[n2] &&
            !is_sonorant(&synth_phones[u->base[n2]]))
            c = &synth_phones[u->base[n2]];
        x = postvocalic(c);
    }
    return final ? x : 1.0f + 0.3f * (x - 1.0f);
}

static void duration_rules(const struct utt *u, int i, const SegPos *p,
                           struct rules *f)
{
    const PhoneK80 *k = &synth_phones[p->idx];
    unsigned nf = p->next >= 0 ? synth_phones[u->ix[p->next]].flags : 0;
    int prev_vowel = p->prev >= 0 && (seg_flags(u, p->prev) & F_VOWEL);

    f->r2 = f->r3 = f->r4 = f->r5 = f->r6 = f->r7 = f->r9 = f->r10 = 1.0f;
    f->mindur = (float)k->mindur;
    if (!p->syllabic && p->final_rhyme && vowel_in_phrase(u, i, -1) >= 0)
        f->r2 = 1.40f;
    if (p->syllabic && !p->final_rhyme)
        f->r3 = 0.60f;
    else if (!p->syllabic && p->final_rhyme && p->prev >= 0 &&
             (is_liquid_glide(k) || k->fnp > 0))
        f->r3 = 1.40f;
    if (p->syllabic && !p->foot_final)
        f->r4 = 0.85f;
    if (p->syllabic && p->foot_syl > 1)
        f->r5 = 0.80f;
    if (!p->syllabic && !p->foot_initial)
        f->r6 = 0.85f;
    if (p->stress < PRIMARY) {
        f->mindur *= 0.5f;
        if (p->syllabic)
            f->r7 = (!p->foot_initial && !p->foot_final) ? 0.50f : 0.70f;
        else if (is_liquid_glide(k) && (nf & F_VOWEL))
            f->r7 = 0.10f;
        else
            f->r7 = 0.70f;
    }
    if (p->syllabic) {
        f->r9 = rule9(u, i, p->final_rhyme);
        if (nf & F_VOWEL)
            f->r10 = 1.20f;
        else if (prev_vowel)
            f->r10 = 0.70f;
    } else {
        int cl = p->prev >= 0 && !prev_vowel;
        int coda = prev_vowel && p->next >= 0 &&
                   !is_sonorant(&synth_phones[u->base[p->next]]);
        if (sonorant_consonant(k) && coda)
            f->r9 = rule9(u, i, p->final_rhyme);
        int cr = p->next >= 0 && !(nf & F_VOWEL);
        if (cl && cr)
            f->r10 = 0.50f;
        else if (cl || cr)
            f->r10 = 0.70f;
    }
}

static float segment_duration(const struct utt *u, int i)
{
    SegPos p;
    struct rules f;
    analyse(u, i, &p);
    const PhoneK80 *k = &synth_phones[p.idx];
    if (k->flags & F_PAUSE)
        return u->tune[i] == TUNE_CONTINUE ? synth_pros.pause_continue
                                           : synth_pros.pause_stop;
    duration_rules(u, i, &p, &f);
    float prcnt = f.r2 * f.r3 * f.r4 * f.r5 * f.r6 * f.r7 * f.r9 * f.r10;
    float dur = f.mindur + ((float)k->inhdur - f.mindur) * prcnt;
    if (p.prev >= 0 && (seg_flags(u, p.prev) & F_STOPVL) &&
        (k->flags & F_VOICED) && p.stress > UNSTRESSED)
        dur += 25.0f;
    if (dur < 0.0f)
        dur = 0.0f;
    if (k->flags & F_PLOSIVE) {
        Stop c;
        float bms, ams;
        stop_context(u, i, p.idx, &c);
        if (c.coda && p.final_rhyme && !p.phrase_initial &&
            !(k->flags & F_VOICED) && dur > synth_allo.clos_coda)
            dur = synth_allo.clos_coda;
        stop_release(k, &c, p.stress == UNSTRESSED, &bms, &ams);
        if (!release_follows(u, i, &c))
            dur += bms + ams;
    }
    return ceilf(dur / 5.0f) * 5.0f;
}

static void compute_prosody(const struct utt *u, float declination,
                            int pitch_hz, SegPros *pr)
{
    for (int i = 0; i < u->n; i++)
        pr[i].dur = segment_duration(u, i);

    float base = (float)pitch_hz;
    float decl = declination / 100.0f;
    float hat = base * synth_pros.hat;
    float sr = base * synth_pros.accent;
    for (int i = 0; i < u->n; i++) {
        pr[i].f0a = pr[i].f0b = base;
        pr[i].imp = pr[i].ph = pr[i].pt = pr[i].avd = 0.0f;
    }

    int b0 = 0;
    while (b0 < u->n) {
        int b1 = b0;
        while (b1 < u->n && !(seg_flags(u, b1) & F_PAUSE))
            b1++;

        float bspan = 0.0f;
        for (int i = b0; i < b1; i++)
            bspan += pr[i].dur;
        if (bspan <= 0.0f)
            bspan = 1.0f;
        float acc = 0.0f;

        int first_acc = -1, last_acc = -1;
        for (int i = b0; i < b1; i++)
            if ((seg_flags(u, i) & F_VOWEL) && u->st[i] == PRIMARY) {
                if (first_acc < 0)
                    first_acc = i;
                last_acc = i;
            }

        for (int i = b0; i < b1; i++) {
            float t0 = acc / bspan, t1 = (acc + pr[i].dur) / bspan;
            acc += pr[i].dur;
            float d0 = base * (1.0f - decl * t0),
                  d1 = base * (1.0f - decl * t1);
            int in_hat0 = (first_acc >= 0 && i >= first_acc && i <= last_acc);
            pr[i].f0a = d0 + (in_hat0 ? hat : 0.0f);
            pr[i].f0b = d1 + (in_hat0 && i < last_acc ? hat : 0.0f);
            float tm = 0.5f * (t0 + t1);
            pr[i].avd = -synth_pros.amp_decl * tm * tm;
        }

        int tune = b1 < u->n ? u->tune[b1] : TUNE_FALL;
        float end = tune == TUNE_FALL   ? synth_pros.fall
                    : tune == TUNE_RISE ? 1.0f / synth_pros.fall
                                        : 1.0f;
        for (int i = b1 - 1; i >= b0; i--)
            if (seg_flags(u, i) & F_VOWEL) {
                pr[i].f0b *= end;
                for (int j = i + 1; j < b1; j++) {
                    pr[j].f0a *= end;
                    pr[j].f0b *= end;
                }
                break;
            }

        int n = 0;
        for (int i = b0; i < b1; i++)
            if ((seg_flags(u, i) & F_VOWEL) && u->st[i] == PRIMARY)
                pr[i].imp = sr / (1.0f + synth_pros.accent_k * (float)n++);

        b0 = b1 + 1;
    }

    float pert_vl = base * synth_pros.pert_vl,
          pert_vd = base * synth_pros.pert_vd;
    for (int i = 0; i < u->n; i++) {
        if (!(seg_flags(u, i) & F_VOWEL))
            continue;
        float half = (u->st[i] == PRIMARY) ? 1.0f : 0.5f;
        int pv = seg_neighbour(u, i, -1);
        int nx = seg_neighbour(u, i, +1);
        if (pv >= 0) {
            unsigned f = seg_flags(u, pv);
            if (!(f & F_VOWEL))
                pr[i].ph = ((f & F_VOICED) ? pert_vd : pert_vl) * half;
        }
        if (nx >= 0) {
            unsigned f = seg_flags(u, nx);
            if (!(f & F_VOWEL))
                pr[i].pt = ((f & F_VOICED) ? pert_vd : pert_vl) * half;
        }
    }
}

static float clampf(float x, float lo, float hi)
{
    return !(x > lo) ? lo : (x > hi ? hi : x);
}

static int clampi(int x, int lo, int hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

void synth_clamp_voice(struct voice *v)
{
    v->pitch = clampi(v->pitch, 40, 500);
    v->speed = clampi(v->speed, 10, 1000);
    v->throat = clampi(v->throat, 50, 185);
    v->mouth = clampi(v->mouth, 0, 400);
    for (int i = 0; i < 2; i++)
        v->formant_scale[i] = clampf(v->formant_scale[i], 0.85f, 1.15f);
    v->flutter = clampf(v->flutter, 0.0f, 100.0f);
    v->jitter = clampf(v->jitter, 0.0f, 10.0f);
    v->shimmer = clampf(v->shimmer, 0.0f, 3.0f);
    v->tilt = clampf(v->tilt, 0.0f, 41.0f);
    v->oq = clampf(v->oq, 10.0f, 99.0f);
    v->breath = clampf(v->breath, 0.0f, 1.0f);
    v->bwscale = clampf(v->bwscale, 0.1f, 10.0f);
    for (int i = 0; i < 6; i++)
        v->bpar[i] = clampf(v->bpar[i], 20.0f, 3000.0f);
    v->declination = clampf(v->declination, 0.0f, 100.0f);
    v->gv = clampf(v->gv, 0.0f, 80.0f);
    v->gh = clampf(v->gh, 0.0f, 80.0f);
    v->gf = clampf(v->gf, 0.0f, 80.0f);
    v->bnp = clampf(v->bnp, 20.0f, 1000.0f);
    v->bnz = clampf(v->bnz, 20.0f, 1000.0f);
    v->f4 = clampf(v->f4, 2000.0f, SYNTH_FMAX);
    v->f5 = clampf(v->f5, 2000.0f, SYNTH_FMAX);
    v->nfc = clampi(v->nfc, 4, SYNTH_NCAS);
    v->source =
        v->source == SYNTH_SOURCE_LF ? SYNTH_SOURCE_LF : SYNTH_SOURCE_KLATT;
    v->lf_return = clampf(v->lf_return, 0.005f, 0.15f);
}

int synth_seg_timing(const struct voice *v, SegRun *r)
{
    float st_bw = (r->stress == UNSTRESSED) ? synth_timing.unstr_bw : 1.0f;
    r->bw12 = st_bw * v->bwscale;
    r->bw3 = st_bw;

    r->is_plos = (r->k->flags & F_PLOSIVE) != 0;
    r->is_affric = (r->k->flags & F_AFFRIC) != 0;
    r->is_velar = (r->k->flags & F_VELAR) != 0;
    stop_release(r->k, &r->c, r->stress == UNSTRESSED, &r->burst_ms,
                 &r->asp_ms);
    float vot_ms =
        r->is_plos && !r->release_next ? r->burst_ms + r->asp_ms : 0.0f;
    float clos_ms = (r->pr->dur - vot_ms) * (float)v->speed / 100.0f;
    if (r->is_plos && !r->is_affric && r->prev_index >= 0 &&
        synth_phones[r->prev_index].fnp > 0 && clos_ms > synth_allo.clos_n)
        clos_ms = synth_allo.clos_n;
    else if (r->c.coda && !(r->k->flags & F_VOICED) &&
             clos_ms > synth_allo.clos_coda)
        clos_ms = synth_allo.clos_coda;
    if (r->c.unreleased && r->next_index >= 0 &&
        (synth_phones[r->next_index].flags & F_PLOSIVE) &&
        clos_ms > synth_timing.clos_unreleased)
        clos_ms = synth_timing.clos_unreleased;
    if (!r->c.unreleased && r->is_plos && !r->is_affric && r->prev_index >= 0 &&
        is_oral_stop(&synth_phones[r->prev_index]) &&
        clos_ms > synth_allo.clos_pt)
        clos_ms = synth_allo.clos_pt;
    r->total_dur = (int)((clos_ms + vot_ms) * SYNTH_SR / 1000.0f);
    if (r->total_dur <= 0)
        return 0;
    return 1;
}

int synth_pause_ms(const struct voice *v, const SegPros *pr)
{
    return pr->dur > 0.5f ? (int)(pr->dur * (float)v->speed / 100.0f) : 0;
}

static void speak_look(const struct utt *u, int i, SegPos pos, int idx,
                       SegRun *r)
{
    int nj = u->look_next[i];
    int nxt = nj >= 0 ? u->ix[nj] : -1;
    int adjacent = seg_neighbour(u, i, +1);
    int nv = adjacent >= 0 && synth_phones[u->ix[adjacent]].f1 > 0 &&
             !(seg_flags(u, adjacent) & F_VOICED);
    int pf = seg_neighbour(u, i, +1) < 0;
    int next_coda = nxt >= 0 && is_oral_stop(&synth_phones[nxt]) &&
                    vowel_in_phrase(u, nj, +1) < 0;
    int next_dark_l = nxt == PH_L && vowel_in_phrase(u, nj, +1) < 0;
    stop_context(u, i, idx, &r->c);
    r->release_next = release_follows(u, i, &r->c);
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
        analyse(u, pos.prev, &pp);
        stop_context(u, pos.prev, r->prev_index, &c);
        r->release_in = release_follows(u, pos.prev, &c);
        if (!r->release_in)
            stop_release(&synth_phones[r->prev_index], &c,
                         pp.stress == UNSTRESSED, &burst, &r->cv_lead);
    }
}

static int seg_samples(const struct voice *v, const struct utt *u, int i,
                       const SegPros *pr)
{
    SegPos pos;
    SegRun r;
    memset(&r, 0, sizeof r);
    analyse(u, i, &pos);
    speak_look(u, i, pos, u->ix[i], &r);
    r.pr = pr + i;
    r.stress = pos.stress;
    if (r.k->flags & F_PAUSE)
        return (int)((float)synth_pause_ms(v, r.pr) * SYNTH_SR / 1000.0f);
    return synth_seg_timing(v, &r) ? r.total_dur : 0;
}

static void substrate_run(const struct utt *u, int i, SegRun *r)
{
    r->run_off = r->run_len = 0;
    if (seg_flags(u, i) & (F_VOWEL | F_PAUSE)) {
        r->sub_v1 = r->sub_v2 = r->sub_s1 = r->sub_s2 = -1;
        return;
    }
    int v1 = vowel_in_phrase(u, i, -1);
    int v2 = vowel_in_phrase(u, i, +1);
    int left = v1 >= 0 ? v1 + 1 : u->boundary_prev[i] + 1;
    int right = v2 >= 0 ? v2 : u->boundary_next[i];

    r->sub_v1 = v1 >= 0 ? u->ix[v1] : -1;
    r->sub_v2 = v2 >= 0 ? u->ix[v2] : -1;
    r->sub_s1 = v1 >= 0 ? u->st[v1] : -1;
    r->sub_s2 = v2 >= 0 ? u->st[v2] : -1;
    r->run_len = u->offset[right] - u->offset[left];
    r->run_off = u->offset[i] - u->offset[left];
}

static void resolve(const struct event *ev, int n, struct utt *u)
{
    static const int level[3] = {UNSTRESSED, PRIMARY, SECONDARY};
    u->n = n;
    for (int i = 0; i < n; i++) {
        Phoneme p = ev[i].ph;
        u->base[i] = u->ix[i] = p == PH_AX ? PH_AH : (int)p;
        u->ws[i] = ev[i].word_start != 0;
        u->tune[i] = ev[i].tune;
        u->st[i] = !phoneme_is_vowel(p) ? SECONDARY
                   : ev[i].stress > 2   ? UNSTRESSED
                                        : level[ev[i].stress];
    }
}

static int flaps(const struct utt *u, int i)
{
    int pv = seg_neighbour(u, i, -1), nx = seg_neighbour(u, i, +1);
    return is_alveolar_stop(&synth_phones[u->ix[i]]) && pv >= 0 && nx >= 0 &&
           is_sonorant(&synth_phones[u->ix[pv]]) &&
           (synth_phones[u->ix[nx]].flags & F_VOWEL) &&
           (u->st[nx] == UNSTRESSED || u->ws[nx]);
}

/* Store neighbours before visiting the current phone; only pauses may look
 * across boundaries. */
static void cache_context(struct utt *u)
{
    int vowel = -1, boundary = -1, foot = 0;
    for (int i = 0; i < u->n; i++) {
        unsigned f = seg_flags(u, i);
        u->vowel_prev[i] = vowel;
        u->boundary_prev[i] = boundary;
        if (f & F_VOWEL)
            foot = u->st[i] == PRIMARY ? 1 : foot + 1;
        u->foot_left[i] = foot;
        if (f & F_PAUSE) {
            vowel = -1;
            boundary = i;
            foot = 0;
        } else if (f & F_VOWEL)
            vowel = i;
    }
    vowel = -1;
    boundary = u->n;
    foot = 0;
    int look = -1;
    for (int i = u->n - 1; i >= 0; i--) {
        unsigned f = seg_flags(u, i);
        u->vowel_next[i] = vowel;
        u->boundary_next[i] = boundary;
        u->foot_right[i] = foot;
        u->look_next[i] = look;
        /* AX maps to AH; only shapeless HH needs look-through. */
        if (f & F_PAUSE)
            look = -1;
        else if (!(f & F_SHAPELESS) || look < 0)
            look = i;
        if (f & F_PAUSE) {
            vowel = -1;
            boundary = i;
            foot = 0;
        } else if (f & F_VOWEL) {
            vowel = i;
            foot = u->st[i] == PRIMARY ? 0 : foot + 1;
        }
    }
}

static void prepare(const struct event *ev, int n, struct utt *u)
{
    resolve(ev, n, u);
    for (int i = 0; i < n; i++)
        u->ix[i] = recode(u, i);
    for (int i = 0; i < n; i++)
        if (flaps(u, i))
            u->ix[i] = DX;
    cache_context(u);
}

int synth_valid_events(const struct event *ev, int n)
{
    if (n < 0 || n > SYNTH_MAX_SEQ || (n > 0 && !ev))
        return 0;
    for (int i = 0; i < n; i++)
        if ((unsigned)ev[i].ph >= PH_COUNT)
            return 0;
    return 1;
}

int synth_plan_utterance(const struct voice *v, const struct event *ev, int n,
                         struct utt *u, SegPros *pr)
{
    int total = 0;
    prepare(ev, n, u);
    compute_prosody(u, v->declination, v->pitch, pr);
    u->offset[0] = 0;
    for (int i = 0; i < n; i++) {
        int size = seg_samples(v, u, i, pr);
        if (size < 0 || size > INT_MAX - total)
            return -1;
        total += size;
        u->offset[i + 1] = total;
    }
    return total;
}

int synth_measure(const struct voice *voice, const struct event *ev, int n)
{
    struct voice v;
    struct utt u;
    SegPros pr[SYNTH_MAX_SEQ];

    if (!synth_valid_events(ev, n))
        return -1;
    if (n == 0)
        return 0;
    if (voice)
        v = *voice;
    else
        synth_default_voice(&v);
    synth_clamp_voice(&v);
    return synth_plan_utterance(&v, ev, n, &u, pr);
}

void synth_plan_segment(const struct utt *u, int i, SegRun *r)
{
    SegPos pos;
    analyse(u, i, &pos);
    memset(r, 0, sizeof *r);
    speak_look(u, i, pos, u->ix[i], r);
    substrate_run(u, i, r);
    r->stress = pos.stress;
    if (r->release_next) {
        /* Aspiration may span a short liquid into its vowel; constrictions and
         * pauses end it. */
        int end = i + 1;
        while (end < u->n && carries_release(&synth_phones[u->ix[end]]))
            end++;
        r->release_room = u->offset[end] - u->offset[i + 1];
    }
}
