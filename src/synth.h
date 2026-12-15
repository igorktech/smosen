#ifndef SMOSEN_SYNTH_H
#define SMOSEN_SYNTH_H

#define SYNTH_VERSION "0.4.0"
#define SYNTH_DEFAULT_PITCH 185

#include "phoneme.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef SYNTH_SAMPLE_RATE
#define SYNTH_SAMPLE_RATE 22050
#endif
#ifndef SYNTH_MAX_SEQ
#define SYNTH_MAX_SEQ 512
#endif
#ifndef SYNTH_NCAS
#define SYNTH_NCAS 50
#endif

#if SYNTH_NCAS < 6
#error "SYNTH_NCAS must hold at least the six base formants"
#endif

enum { SYNTH_SOURCE_KLATT, SYNTH_SOURCE_LF };

struct voice {
    int pitch;
    int speed;
    int throat;
    int mouth;
    float flutter;
    float jitter, shimmer;
    float tilt;
    float gv, gh, gf;
    float oq;
    float breath;
    float bnp, bnz;
    float f4, f5;
    float bwscale;
    float bpar[6];
    float declination;
    int nfc;
    int source;
    float lf_return;
    /* Neutral by default; the application adapter maps Mouth/Throat here.
       Legacy mouth above remains output gain, not a formant control. */
    float formant_scale[2];
};

typedef struct {
    float y1, y2, a, b, c;
} Resonator;

typedef struct {
    float x1, x2, a, b, c;
} Antiresonator;

typedef struct {
    uint32_t rng;
    float white_y, y1, y2, hp;
} NoiseGen;

typedef struct {
    float dur, f0a, f0b, imp;
    float avd;
} SegPros;

struct synth {
    struct voice v;
    float curr_F[6], curr_BW[6];
    Resonator rcas[SYNTH_NCAS], rpar[6];
    Resonator tilt, rnp;
    Antiresonator rnz;
    NoiseGen ng;
    float flutter_ph1, flutter_ph2, flutter_ph3, flutter;
    float jit, shimmer_gain, source_oq;
    int source_active;
    int di_odd;
    uint32_t prng;
    float prev_AF, prev_AH, prev_par, prev_AV;
    int prev_af_db, prev_ah_db;
    float f0_smooth, f0_stage;
    int sounding, prev_stop;
    float noise_cal, asp_cal, phase;
    float gv_lin, gh_lin, gf_lin, asp_lp, asp_pole;
    int inited;
    float pA[6], master, ab_gain;
    SegPros pros[SYNTH_MAX_SEQ];
    int16_t *out;
    int out_cap, out_len;
    void (*on_phone)(int i, int t0, int t1, void *user);
    void *on_phone_user;
    int ncas;
    /* Across phones, cleared on a real pause or reset. */
    struct {
        float pressure, constriction, opening, effort, velum;
        float velocity[3];
        float cycle_drift;
        float nasal_zero;
        float pulse_low;
        float pulse_depth;
    } motion;
    float par_ref_lut[6][64];
};

/* Initialize before rendering; use synth_init again to change voice settings.
   Instances own all mutable state. A single instance is not reentrant;
   callbacks must not reenter it or alter its voice/events/output. Compile every
   translation unit with identical SYNTH_* settings; the public struct has no
   stable binary ABI. Reset preserves voice/calibration, resets random state and
   clears callbacks. Init/reset/default_voice require valid non-NULL
   destinations. */
void synth_default_voice(struct voice *v);
void synth_init(struct synth *s, const struct voice *v);
void synth_reset(struct synth *s);
/* Counts are samples, including samples beyond out_cap. Rendering truncates
   writes, not timing. Empty sequences return zero. Invalid events/counts, a
   missing synth, or negative output capacity return -1 before rendering. */
int synth_measure(const struct voice *v, const struct event *ev, int n);
int synth_speak(struct synth *s, const struct event *ev, int n, int16_t *out,
                int out_cap);

#ifdef __cplusplus
}
#endif

#endif
