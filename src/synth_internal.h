#ifndef SMOSEN_SYNTH_INTERNAL_H
#define SMOSEN_SYNTH_INTERNAL_H

#include "synth.h"

#define SYNTH_SR ((float)SYNTH_SAMPLE_RATE)
#define SYNTH_FMAX (SYNTH_SR * 0.49f)

enum {
    F_VOWEL = 1 << 0,
    F_VOICED = 1 << 1,
    F_PLOSIVE = 1 << 2,
    F_PAUSE = 1 << 3,
    F_AFFRIC = 1 << 4,
    F_SHAPELESS = 1 << 5,
    F_FRICATIVE = 1 << 6,
    F_GLIDE = 1 << 7,
    F_LATERAL = 1 << 8,
    F_RHOTIC = 1 << 9,
    F_TAP = 1 << 10
};

enum { DX = PH_COUNT, ROWS };

enum { P_NONE, P_LABIAL, P_DENTAL, P_ALVEOLAR, P_PALATAL, P_VELAR, P_GLOTTAL };

enum { UNSTRESSED, SECONDARY, PRIMARY };

/* F4/F5 come from the voice. Group byte fields to keep each row at
 * 56 bytes, or 60 with the narrowband spectrum parameters. */
typedef struct {
    uint16_t flags, inhdur;
    uint16_t f1, f2, f3, f6;
    uint16_t b1, b2, b3, b4, b5, b6;
    uint16_t fnp, fnz;
    uint16_t e1, e2, e3, eb1, eb2, eb3;
    uint8_t place, mindur, v_db, af_db, ah_db;
    uint8_t a1, a2f, a3f, a4f, a5f, a6f, ab;
    /* Unstressed centralization, drive into a coda lateral and the
     * stressed oral trajectory relative to the base formants. */
    uint8_t reduce_pct, lateral_pct, open_f1_hz, retract_f2_hz;
#if SYNTH_SAMPLE_RATE < 14000
    int8_t lift_half_db;
    uint8_t b5_pct, b6_pct, width_pct;
#endif
} PhoneK80;

enum {
    DEF_F4 = 3300,
    /* Upper-tract damping calibrated at 22.05 kHz; retain narrow-band
       bandwidth. */
    DEF_B4 = SYNTH_SAMPLE_RATE >= 14000 ? 500 : 250,
    DEF_F5 = 3750,
    DEF_B5 = 200,
    DEF_F6 = 4900,
    DEF_SIB_F6 = 6000,

    DEF_B6 = 1000,
    DEF_FNZ_TAIL = 455,
    PALATAL_A3 = 57,
    PALATAL_A4 = 48,
    PALATAL_A5 = 48
};

/* Only phone IDs and small flags fit in a byte. Context indices need
 * both the -1 sentinel and the end boundary n. Offsets count samples. */
typedef uint8_t PlanCode;
typedef char phone_id_fits_byte[(DX <= UINT8_MAX) ? 1 : -1];
#if SYNTH_MAX_SEQ <= INT16_MAX
typedef int16_t PlanIndex;
#else
typedef int PlanIndex;
#endif

struct utt {
    int n;
    PlanCode base[SYNTH_MAX_SEQ], ix[SYNTH_MAX_SEQ], st[SYNTH_MAX_SEQ];
    PlanCode ws[SYNTH_MAX_SEQ], tune[SYNTH_MAX_SEQ];
    /* Nearest vowel or pause in either direction, or -1 / n at an edge. */
    PlanIndex anchor_prev[SYNTH_MAX_SEQ], anchor_next[SYNTH_MAX_SEQ];
    PlanIndex foot_left[SYNTH_MAX_SEQ], foot_right[SYNTH_MAX_SEQ];
    PlanIndex look_next[SYNTH_MAX_SEQ];
    int offset[SYNTH_MAX_SEQ + 1];
};

typedef struct {
    int idx;
    int stress;
    int syllabic;
    int phrase_initial;
    int final_rhyme;

    int foot_initial;
    int foot_final;
    int foot_syl;
    int prev, next;
} SegPos;

typedef struct {
    int deasp, unreleased, tr_affric, coda, cluster_p, coda_kh, coda_th, mid;
} Stop;

typedef struct {
    double te, alpha, omega, e0, epsilon, shift;
} LFSource;

typedef struct {
    float pressure, at_release;
} Airflow;

typedef struct {
    const PhoneK80 *k;
    const SegPros *pr;
    float ph, pt; /* Two active segments instead of two floats per event. */
    float ts[3];
    float burst_ms, asp_ms, seg_ms, out_ms, cv_lead;
    float voiced_only, open_quotient, sampled_oq, inv_oq, tilt_pole;
    float tau_ms, speed, bw12, bw3;
    Stop c;
    int stress, prev_index, next_index, next_stress, next_voiceless;
    int phrase_final;
    int next_coda, next_dark_l, creak;
    int is_plos, is_affric, is_velar;
    int sub_v1, sub_v2, sub_s1, sub_s2;
    int run_off, run_len;
    int total_dur, is_tap, par_sync;
    /* total_dur includes a retained stop release or phrase tail.
     * render_dur is the planned span. voice_start skips incoming release. */
    int release_next, release_in, release_room, render_dur, voice_start;
    int done, todo;
    float breath;
    float AV_beg, AV_end, AH_beg, AH_end, AF_beg, AF_end;
    float out_fade;
    int af_db, ah_db;
    LFSource lf;
    Airflow air;
    float lip_lp[2];
    float tail_ms, tail_gain[6], tail_ab;
} SegRun;

static inline int stressed_vowel(const SegRun *r)
{
    return (r->k->flags & F_VOWEL) && r->stress != UNSTRESSED;
}

extern const PhoneK80 synth_phones[ROWS];
struct AlloConfig {
    float vot_vl, vot_deasp, vot_k;
    float burst, burst_t, burst_d, burst_k, burst_k_coda, burst_pt;
    float affric, tr_burst, tr_vot;
    float clos_n, clos_coda, clos_pt;
    float coda_asp, coda_k_asp, coda_t_asp;
    float coda_ah, coda_t_ah, coda_k_ah, coda_k_av;
    float coda_k_rise, coda_k_fade, pt_af;
    float gf_t, vot_unstr;
    float fade_into_t;
    float af_s, af_weak;
    float velar_bend, f1_hold, b1_h;
    float k_f2, k_f3, k_w;
};
extern const struct AlloConfig synth_allo;

struct ProsConfig {
    float hat, accent, accent_k, fall, smooth_ms, pert_ms, pert_vl, pert_vd;
    float pause_continue, pause_stop;
    float amp_decl, co_ms, diph_hold;
};
extern const struct ProsConfig synth_pros;

struct TimingConfig {
    float onset_ms, affric_edge, burst_long, edge_long, edge_short;
    float asp_tail, vd_fall;
    float kh_voice_span, kh_voice_level, ramp_ms, ramp_rate;
    float af_rise_frac;
    float tau_plos, tau_r, tau_nasal, tau_vowel, tau_cons, tau_frac, settle;
    float out_liquid, out_plos, out_alv;
    float fade_end, fade_fric, fade_vd, fade_vl, fade_dx;
    float clos_unreleased, unstr_bw, oq_primary, oq_min;
    float creak_di, creak_ms;
};
extern const struct TimingConfig synth_timing;

/* Diagnostics only. The caller must pass an actual inventory row.
 * Planning and synthesis use the row's properties, never its address. */
static inline int id(const PhoneK80 *k)
{
    return (int)(k - synth_phones);
}

static inline int is_liquid(const PhoneK80 *k)
{
    return (k->flags & (F_RHOTIC | F_LATERAL)) != 0;
}

static inline int is_liquid_glide(const PhoneK80 *k)
{
    return is_liquid(k) || (k->flags & F_GLIDE);
}

static inline int is_sonorant(const PhoneK80 *k)
{
    return (k->flags & F_VOWEL) || is_liquid_glide(k) || k->fnp > 0;
}

static inline int is_labial(const PhoneK80 *k)
{
    return k->place == P_LABIAL;
}

static inline int is_fricative_at(const PhoneK80 *k, int place)
{
    return k->place == place && (k->flags & F_FRICATIVE);
}

static inline int is_nasal_at(const PhoneK80 *k, int place)
{
    return k->place == place && k->fnp > 0;
}

static inline int is_oral_stop(const PhoneK80 *k)
{
    return (k->flags & F_PLOSIVE) && !(k->flags & F_AFFRIC);
}

static inline int is_alveolar_stop(const PhoneK80 *k)
{
    return k->place == P_ALVEOLAR && is_oral_stop(k);
}

static inline int is_velar_stop(const PhoneK80 *k)
{
    return k->place == P_VELAR && is_oral_stop(k);
}

/* Timing includes affricates. Only plain stops lend their release. */
static inline int voiceless_plosive(unsigned flags)
{
    return (flags & (F_PLOSIVE | F_VOICED)) == F_PLOSIVE;
}

static inline int is_voiceless_stop(const PhoneK80 *k)
{
    return voiceless_plosive(k->flags) && !(k->flags & F_AFFRIC);
}

static inline int carries_release(const PhoneK80 *k)
{
    return (k->flags & F_VOWEL) || is_liquid(k);
}

void synth_clamp_voice(struct voice *v);
int synth_seg_timing(const struct voice *v, SegRun *r);
int synth_pause_ms(const struct voice *v, const SegPros *pr);
int synth_valid_events(const struct event *ev, int n);
int synth_plan_utterance(const struct voice *v, const struct event *ev, int n,
                         struct utt *u, SegPros *pr);
void synth_plan_segment(const struct utt *u, int i, SegRun *r);

#endif
