#include "synth_internal.h"
#include <math.h>
#include <limits.h>
#include <string.h>

#if SYNTH_SAMPLE_RATE < 10000
#error "SYNTH_SAMPLE_RATE < 10000: Klatt's parameter set is a 5 kHz band \
(1980 p.973), so F4 and F5 have nowhere to go. At 8 kHz they crowd Nyquist and \
the cascade gains 22 dB into the limiter."
#endif

#define SYNTH_PI 3.14159265f

#define SYNTH_EPS 1e-12f
#define SYNTH_BAND_HZ 5000.0f
#define SYNTH_RATE_REF 16000.0f
#define SYNTH_SOFT_KNEE 0.85f
#define SYNTH_PAR_REF_LUT_N 64
#define SYNTH_FRAME (SYNTH_SAMPLE_RATE / 1000)
#define NOISE_SUM 16
#define SYNTH_NOISE_RMS 0.258f
#define PARALLEL_MASTER (0.065f / SYNTH_NOISE_RMS * 0.473f / 0.03f)
#define SYNTH_OUT_SCALE 0.22f

static const struct {
    float oq_span, oq_max, tl_span;
} Breath = {0.20f, 0.80f, 16.0f};

#define F0_SMOOTH_K (1000.0f / (synth_pros.smooth_ms * SYNTH_SR))
static const struct {
    float back_f2, labiodental_f2, l_pull;
    float f1_out_w;
    float cv_ms, cv_r_ms, cv_r_w, cv_frac, cv_min_seg, cv_min_room;
    float back_round_f2, back_round_drop;
    float nasal_f1, nasal_fnp, min_gap, breath_b2;
    float locus_alv, locus_lab;
} Shape = {
    .back_f2 = 1500,
    .labiodental_f2 = 800,
    .l_pull = 0.35f,
    .f1_out_w = 0.35f,
    .cv_ms = 40,
    .cv_r_ms = 70,
    .cv_r_w = 0.78f,
    .cv_frac = 0.72f,
    .cv_min_seg = 50,
    .cv_min_room = 25,
    .back_round_f2 = 1100,
    .back_round_drop = 200,
    .nasal_f1 = 100,
    .nasal_fnp = 270,
    .min_gap = 200,
    .breath_b2 = 0.55f,
    .locus_alv = 1800,
    .locus_lab = 800,
};

static const struct {
    int liquid_av_drop, ah_max, alv_a4, vel_a4;
    float breath_ah;
} Level = {
    .liquid_av_drop = 10,
    .ah_max = 80,
    .alv_a4 = 55,
    .vel_a4 = 28,
    .breath_ah = 0.708f,
};

static const struct {
    float step, f1, f2, f3;
} Tract = {15, 0.174f, 0.161f, 0.138f};

static const struct {
    float common_hz, burst_hz, asp_hz, asp_ratio;
} Noise = {3500, 2800, 458, 0.2f};

static const struct {
    float f, step, bw, bw_step, top;
} HighPole = {6500, 1000, 500, 100, 10800};
static const float FlutterHz[3] = {12.7f, 7.1f, 4.7f};

static const float Schwa[3] = {500.0f, 1500.0f, 2500.0f};
static const float DarkL[3] = {450.0f, 750.0f, 2400.0f};
static const float PostR[3] = {400.0f, 1200.0f, 1600.0f};

static const float SYNTH_PAR_AMP[6] = {0.40f, 0.15f,  0.06f,
                                       0.04f, 0.022f, 0.03f};
static const float SYNTH_PAR_AB = 0.05f;
static const float SYNTH_BPAR[6] = {60.0f,  250.0f, 320.0f,
                                    350.0f, 500.0f, 1500.0f};

static inline float soft_clip(float s)
{
    float a = s < 0.0f ? -s : s;
    if (a <= SYNTH_SOFT_KNEE)
        return s;
    float over = (a - SYNTH_SOFT_KNEE) / (1.0f - SYNTH_SOFT_KNEE);
    float y = SYNTH_SOFT_KNEE + (1.0f - SYNTH_SOFT_KNEE) * tanhf(over);
    return s < 0.0f ? -y : y;
}

static void setup_resonator(Resonator *rp, float F, float BW)
{
    if (F > SYNTH_FMAX) {
        rp->a = 1.0f;
        rp->b = 0.0f;
        rp->c = 0.0f;
        return;
    }
    float rpole = expf(-SYNTH_PI * BW / SYNTH_SR);
    float w = 2.0f * SYNTH_PI * F / SYNTH_SR;
    rp->c = -(rpole * rpole);
    rp->b = 2.0f * rpole * cosf(w);
    rp->a = 1.0f - rp->b - rp->c;
}

static float res_center_gain(float F, float BW, float sr)
{
    float r = expf(-SYNTH_PI * BW / sr);
    float w = 2.0f * SYNTH_PI * F / sr;
    float b = 2.0f * r * cosf(w), c = -(r * r), a = 1.0f - b - c;
    float den = (1.0f - r) *
                sqrtf(1.0f + r * r - 2.0f * r * cosf(2.0f * w) + SYNTH_EPS);
    return a / (den + SYNTH_EPS);
}

static float res_rate_gain(float F, float BW)
{
    if (F >= SYNTH_FMAX)
        return 1.0f;
    return res_center_gain(F, BW, SYNTH_RATE_REF) /
           (res_center_gain(F, BW, SYNTH_SR) + SYNTH_EPS);
}

static float lut_frequency(int i)
{
    return (float)i * SYNTH_FMAX / (float)(SYNTH_PAR_REF_LUT_N - 1);
}

/* Integrate a row of resonators together. The 256 quadrature angles depend
 * only on sample rate. Each column still accumulates in frequency order. */
static void band_power_row(float bw, float sr, float *power, int count)
{
    float b[SYNTH_PAR_REF_LUT_N], aa[SYNTH_PAR_REF_LUT_N];
    float p = expf(-SYNTH_PI * bw / sr), c = -(p * p);
    for (int i = 0; i < count; ++i) {
        float w = 2.0f * SYNTH_PI * lut_frequency(i) / sr;
        b[i] = 2.0f * p * cosf(w);
        float a = 1.0f - b[i] - c;
        aa[i] = a * a;
        power[i] = 0;
    }
    float hi = fminf(SYNTH_PI, 2.0f * SYNTH_PI * SYNTH_BAND_HZ / sr);
    for (int k = 0; k < 256; ++k) {
        float t = hi * ((float)k + 0.5f) / 256.0f;
        float ct = cosf(t), st = sinf(t);
        float c2 = cosf(2.0f * t), s2 = sinf(2.0f * t);
        for (int i = 0; i < count; ++i) {
            float cr = 1.0f - b[i] * ct - c * c2;
            float ci = b[i] * st + c * s2;
            power[i] += aa[i] / (cr * cr + ci * ci);
        }
    }
    for (int i = 0; i < count; ++i)
        power[i] = power[i] * (hi / 256.0f) * sr;
}

static void calibrate_row(float *lut, float bw, int use_f6_ref)
{
    int split = 0;
    if (use_f6_ref)
        while (split < SYNTH_PAR_REF_LUT_N &&
               lut_frequency(split) < SYNTH_FMAX &&
               lut_frequency(split) < SYNTH_RATE_REF * 0.49f)
            ++split;

    float power[SYNTH_PAR_REF_LUT_N];
    if (SYNTH_SR != 10000.0f || split)
        band_power_row(bw, 10000.0f, lut, SYNTH_PAR_REF_LUT_N);
    if (SYNTH_SR != 10000.0f)
        band_power_row(bw, SYNTH_SR, power, SYNTH_PAR_REF_LUT_N);
    if (split && SYNTH_SR != SYNTH_RATE_REF)
        band_power_row(bw, SYNTH_RATE_REF, power, split);
    for (int i = 0; i < SYNTH_PAR_REF_LUT_N; ++i) {
        if (SYNTH_SR == 10000.0f && i >= split) {
            lut[i] = 1.0f;
            continue;
        }
        lut[i] = sqrtf(lut[i] / (power[i] + SYNTH_EPS));
        if (i < split)
            lut[i] *= res_rate_gain(lut_frequency(i), bw);
    }
}

static float par_ref_lut_lookup(const float lut[6][64], int n, float F)
{
    if (F < 0.0f)
        F = 0.0f;
    if (F > SYNTH_FMAX)
        F = SYNTH_FMAX;
    float x = F * ((float)(SYNTH_PAR_REF_LUT_N - 1) / SYNTH_FMAX);
    int i0 = (int)x;
    if (i0 >= SYNTH_PAR_REF_LUT_N - 1)
        return lut[n][SYNTH_PAR_REF_LUT_N - 1];
    float frac = x - (float)i0;
    return lut[n][i0] + (lut[n][i0 + 1] - lut[n][i0]) * frac;
}

static float src_gain(float g_db)
{
    return powf(10.0f, (g_db - 60.0f) / 20.0f);
}

static float breath_amount(float modal, int voiced_seg)
{
    if (!voiced_seg)
        return 0.0f;
    return modal;
}

static void setup_tilt(Resonator *r, float tl_db)
{
    if (tl_db <= 0.0f) {
        r->a = 1.0f;
        r->b = 0.0f;
        r->c = 0.0f;
        return;
    }
    float g2 = powf(10.0f, -tl_db / 10.0f);
    float k = cosf(2.0f * SYNTH_PI * 3000.0f / SYNTH_SR);
    float den = 1.0f - g2;
    if (den < SYNTH_EPS)
        den = SYNTH_EPS;
    float q = (1.0f - g2 * k) / den;
    float disc = q * q - 1.0f;
    if (disc < 0.0f)
        disc = 0.0f;
    float pole = q - sqrtf(disc);
    if (pole < 0.0f)
        pole = 0.0f;
    if (pole > 0.9999f)
        pole = 0.9999f;
    r->b = pole;
    r->c = 0.0f;
    r->a = 1.0f - pole;
}

static inline float resonate(Resonator *rp, float x, float a, float b, float c)
{
    float y = a * x + b * rp->y1 + c * rp->y2;
    rp->y2 = rp->y1;
    rp->y1 = y;
    return y;
}

static float run_resonator(Resonator *rp, float x)
{
    return resonate(rp, x, rp->a, rp->b, rp->c);
}

/* Only F1..F6 move. Keep exact frame endpoints in the filters, including
 * when a carried release splits a frame. Zeroed filters start at target. */
typedef struct {
    float db, dc;
} CascadeRamp;

static void prepare_cascade(struct synth *S, CascadeRamp ramp[6])
{
    for (int n = 0; n < 6 && n < S->ncas; ++n) {
        Resonator *p = &S->rcas[n];
        float a = p->a, b = p->b, c = p->c;
        setup_resonator(p, S->curr_F[n], S->curr_BW[n]);
        ramp[n].db = a == 0 ? 0 : b - p->b;
        ramp[n].dc = a == 0 ? 0 : c - p->c;
    }
}

/* Put fixed high resonances before any coefficient changes. Count down to
 * zero remaining time so the last sample hits its target without drift. */
static float run_cascade(struct synth *S, float x, const CascadeRamp *ramp,
                         float remaining)
{
    int n = S->ncas - 1;
    for (; n >= 6; --n)
        x = run_resonator(&S->rcas[n], x);
    for (; n >= 0; --n) {
        Resonator *p = &S->rcas[n];
        float b = p->b + remaining * ramp[n].db;
        float c = p->c + remaining * ramp[n].dc;
        x = resonate(p, x, 1.0f - b - c, b, c);
    }
    return x;
}

static inline void setup_antiresonator(Antiresonator *z, float F, float BW)
{

    if (F > SYNTH_FMAX) {
        z->a = 1.0f;
        z->b = 0.0f;
        z->c = 0.0f;
        return;
    }
    float r = expf(-SYNTH_PI * BW / SYNTH_SR);
    float w = 2.0f * SYNTH_PI * F / SYNTH_SR;
    float C = -(r * r);
    float B = 2.0f * r * cosf(w);
    float A = 1.0f - B - C;
    float invA = 1.0f / A;
    z->a = invA;
    z->b = -B * invA;
    z->c = -C * invA;
}

static inline float run_antiresonator(Antiresonator *z, float x)
{
    float y = z->a * x + z->b * z->x1 + z->c * z->x2;
    z->x2 = z->x1;
    z->x1 = x;
    return y;
}

static inline float glottal(float phase, float oq, float inv_oq, float dt)
{
    float v = 0.0f;
    if (oq > 1e-4f && phase < oq) {
        float x = phase * inv_oq;
        v = x * (2.0f - 3.0f * x);
    }
    /* PolyBLEP corrects the KLGLOTT88 closure jump before tract filtering. */
    float t = phase - oq;
    if (t < 0.0f)
        t += 1.0f;
    if (dt > 0.0f && t < dt) {
        float x = 1.0f - t / dt;
        v -= 0.5f * x * x;
    } else if (dt > 0.0f && t > 1.0f - dt) {
        float x = 1.0f + (t - 1.0f) / dt;
        v += 0.5f * x * x;
    }
    return v;
}

static void lf_setup(LFSource *q, double te, double ta)
{
    double lo = 0, hi = 1 / ta, e = 0, a = 0;
    double d = 1 - te, s, c, area;

    q->te = te;
    q->omega = acos(-1.0) / (0.8 * te);
    for (int i = 0; i < 48; i++) {
        e = (lo + hi) * 0.5;
        if (-expm1(-e * d) / e > ta)
            lo = e;
        else
            hi = e;
    }
    q->epsilon = e;
    q->shift = exp(-e * d);
    area = 1 / e - d * q->shift / (1 - q->shift);
    s = sin(q->omega * te);
    c = cos(q->omega * te);
    lo = -20 / te;
    hi = 20 / te;
    for (int i = 0; i < 48; i++) {
        a = (lo + hi) * 0.5;
        double open = -(a * s - q->omega * c + q->omega * exp(-a * te)) /
                      (s * (a * a + q->omega * q->omega));
        if (open > area)
            lo = a;
        else
            hi = a;
    }
    q->alpha = a;
    q->e0 = -exp(-a * te) / s;
}

static double lf_flow(const LFSource *q, double t)
{
    if (t < q->te)
        return q->e0 *
               (exp(q->alpha * t) * (q->alpha * sin(q->omega * t) -
                                     q->omega * cos(q->omega * t)) +
                q->omega) /
               (q->alpha * q->alpha + q->omega * q->omega);
    return ((exp(-q->epsilon * (t - q->te)) - q->shift) / q->epsilon -
            q->shift * (1 - t)) /
           (1 - q->shift);
}

static float lf_sample(const LFSource *q, float phase, float dt)
{
    double a = (double)phase - 0.5 * dt, b = (double)phase + 0.5 * dt;

    if (dt <= 0)
        return 0;
    a -= floor(a);
    b -= floor(b);
    return (float)((lf_flow(q, b) - lf_flow(q, a)) / dt);
}

static inline float clamp01(float x)
{
    return (x < 0) ? 0 : (x > 1) ? 1 : x;
}

static inline float gate(float ms, float t0, float t1, float rise, float fall)
{
    if (ms < t0 || ms >= t1 + fall)
        return 0.0f;
    /* Short intervals may end before the attack completes. Both edges
     * bound the envelope wherever they overlap. */
    float gain = ms < t0 + rise ? (ms - t0) / fmaxf(rise, SYNTH_EPS) : 1.0f;
    if (ms >= t1)
        gain = fminf(gain, 1.0f - (ms - t1) / fmaxf(fall, SYNTH_EPS));
    return gain;
}

static inline float round_gate(float x)
{
    return x > 0.0f && x < 1.0f ? 0.5f - 0.5f * cosf(SYNTH_PI * x) : x;
}

typedef struct {
    float release, burst, aspiration;
} StopTiming;

/* One clock for the tract and excitation, including shortened releases. */
static StopTiming stop_timing(float seg_ms, float burst, float asp)
{
    if (burst + asp > seg_ms) {
        /* Optimizers may evaluate this quotient even on a zero-length
         * release. Keep the denominator positive for unreleased stops. */
        float k = seg_ms / fmaxf(burst + asp, SYNTH_EPS);
        burst *= k;
        asp *= k;
    }
    return (StopTiming){seg_ms - burst - asp, burst, asp};
}

static void source_gates(float ms, float seg_ms, int plosive, int affricate,
                         float burst_ms, int voiced, float asp_ms, int edge_in,
                         float out_ms, float *gv, float *gf, float *gh)
{
    if (!plosive) {
        float e = 1.0f;
        if (edge_in && ms < synth_timing.onset_ms)
            e = 0.5f - 0.5f * cosf(SYNTH_PI * (ms / synth_timing.onset_ms));
        if (out_ms > 0.0f && seg_ms - ms < out_ms)
            e = fminf(e, (seg_ms - ms) / fmaxf(out_ms, SYNTH_EPS));
        *gv = *gf = *gh = clamp01(e);
        return;
    }
    StopTiming t = stop_timing(seg_ms, affricate ? synth_allo.affric : burst_ms,
                               affricate ? 0.0f : asp_ms);
    float burst = t.burst, asp = t.aspiration, t_b = t.release;
    float edge = affricate ? synth_timing.affric_edge
                           : burst * (burst >= synth_timing.burst_long
                                          ? synth_timing.edge_long
                                          : synth_timing.edge_short);
    *gf = gate(ms, t_b, t_b + burst - edge, affricate ? edge : 0.0f, edge);
    *gf = round_gate(*gf);
    *gh = asp > 0.0f
              ? gate(ms, t_b + burst - edge, seg_ms - synth_timing.asp_tail,
                     edge, synth_timing.asp_tail)
              : 0.0f;
    *gh = round_gate(*gh);
    *gv = voiced ? gate(ms, 0.0f, t_b - synth_timing.vd_fall, 1.0f,
                        synth_timing.vd_fall)
                 : 0.0f;
}

static inline uint32_t xs32(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static inline float gauss(uint32_t *rng)
{
    int32_t acc = 0;
    for (int i = 0; i < NOISE_SUM; i++)
        acc += (int32_t)(xs32(rng) >> 16) - 32768;
    return (float)acc * (1.0f / (32768.0f * 0.5773503f * 4.0f));
}

static inline float noise_raw(NoiseGen *ng)
{
    return gauss(&ng->rng);
}

static inline float noise_filtered(NoiseGen *ng, float n)
{
    float pole = expf(-2.0f * SYNTH_PI * Noise.common_hz / SYNTH_SR);
    float y = (1.0f - pole) * n + pole * ng->white_y;
    ng->white_y = y;
    return y;
}
/* Cascaded one-poles share correlated input; include (1 + p*q)/(1 - p*q). */
static double cascade_noise_variance(float p, float q)
{
    double a = p, b = q;
    return ((1.0 - a) / (1.0 + a)) * ((1.0 - b) / (1.0 + b)) *
           ((1.0 + a * b) / (1.0 - a * b));
}

static float aspiration_calibration(float pole, float noise_cal)
{
    /* Keep the 22.05 kHz and narrow-band calibration; match source power at
     * other rates. */
    if (SYNTH_SAMPLE_RATE == 22050 || SYNTH_SAMPLE_RATE < 14000)
        return noise_cal * Noise.asp_ratio *
               sqrtf((1.0f + pole) / (1.0f - pole));
    const float ref_sr = 22050.0f;
    float ref_pole = expf(-2.0f * SYNTH_PI * Noise.asp_hz / ref_sr);
    float ref_common = expf(-2.0f * SYNTH_PI * Noise.common_hz / ref_sr);
    float common = expf(-2.0f * SYNTH_PI * Noise.common_hz / SYNTH_SR);
    float ref_cal = SYNTH_NOISE_RMS * sqrtf(ref_sr / 10000.0f) *
                    Noise.asp_ratio *
                    sqrtf((1.0f + ref_pole) / (1.0f - ref_pole));
    return ref_cal * (float)sqrt(cascade_noise_variance(ref_common, ref_pole) /
                                 cascade_noise_variance(common, pole));
}

static inline float noise_alv(NoiseGen *ng, float n)
{
    float hp_p = expf(-2.0f * SYNTH_PI * Noise.burst_hz / SYNTH_SR);
    float lp = (1.0f - hp_p) * n + hp_p * ng->y1;
    ng->y1 = lp;
    float hp = n - lp;
    if (SYNTH_SR < 14000.0f)
        return hp;
    float y = 0.5f * (hp + ng->hp);
    ng->hp = hp;
    return y;
}
static inline float noise_vel(NoiseGen *ng, float n)
{
    float pole = expf(-2.0f * SYNTH_PI * Noise.burst_hz / SYNTH_SR);
    float y = (1.0f - pole) * n + pole * ng->y1;
    ng->y1 = y;
    y = (1.0f - pole) * y + pole * ng->y2;
    ng->y2 = y;
    return y;
}
static inline float noise_am_mod(float n, float phase, float voicing)
{
    /* Noise modulation must fade with voicing, including during stop release.
     */
    return phase < 0.5f ? n : n * (1.0f - 0.5f * voicing);
}

/* Only aspiration follows the open interval. The arch squared meets the
 * breath floor with zero slope, even for a delayed creaky pulse. */
static float breath_window(float phase, float inv_oq, float voicing)
{
    float x = clamp01(phase * inv_oq);
    float arch = 4.0f * x * (1.0f - x);
    return 1.0f + voicing * (8.0f * arch * arch - 0.55f);
}

static void emit(struct synth *S, float x)
{
    x = soft_clip(x);
    if (S->out && S->out_len < S->out_cap)
        S->out[S->out_len] = (int16_t)lrintf(x * 32767.0f);
    S->out_len++;
}

/* A one-pole low shelf on the Klatt pulse only. Carry the low component
 * across phone boundaries and through decay, before adding air and noise. */
static inline float shape_pulse(struct synth *S, float x, float depth)
{
    float pulse = run_resonator(&S->tilt, x);
    if (S->v.source == SYNTH_SOURCE_KLATT) {
        const float omega = 2.0f * SYNTH_PI * 330.0f / SYNTH_SR;
        const float k = omega / (1.0f + 0.5f * omega);
        S->motion.pulse_low += k * (depth * pulse - S->motion.pulse_low);
        pulse = 1.18f * (pulse - S->motion.pulse_low);
    }
    return pulse;
}

static void render_silence(struct synth *S, int n)
{
    for (int i = 0; i < n; i++) {
        float xc = shape_pulse(S, 0.0f, 0.0f);
        xc = run_resonator(&S->rnp, xc);
        xc = run_antiresonator(&S->rnz, xc);
        /* Ring down in the same order, at the last frame's endpoint. */
        for (int m = S->ncas; m > 0;)
            xc = run_resonator(&S->rcas[--m], xc);
        float yp = 0.0f;
        for (int m = 1; m < 6; m++)
            yp += S->pA[m] * run_resonator(&S->rpar[m], 0.0f);
        emit(S, (xc + yp) * S->master);
    }
}

static inline float dB2lin(uint8_t dB)
{
    static const float amptable[88] = {
        0.0f,    0.0f,    0.0f,    0.0f,    0.0f,    0.0f,    0.0f,    0.0f,
        0.0f,    0.0f,    0.0f,    0.0f,    0.0f,    0.006f,  0.007f,  0.008f,
        0.009f,  0.010f,  0.011f,  0.013f,  0.014f,  0.016f,  0.018f,  0.020f,
        0.022f,  0.025f,  0.028f,  0.032f,  0.035f,  0.040f,  0.045f,  0.051f,
        0.057f,  0.064f,  0.071f,  0.080f,  0.090f,  0.101f,  0.114f,  0.128f,
        0.142f,  0.159f,  0.179f,  0.202f,  0.227f,  0.256f,  0.284f,  0.318f,
        0.359f,  0.405f,  0.455f,  0.512f,  0.568f,  0.638f,  0.719f,  0.811f,
        0.911f,  1.024f,  1.137f,  1.276f,  1.438f,  1.622f,  1.823f,  2.048f,
        2.273f,  2.552f,  2.875f,  3.244f,  3.645f,  4.096f,  4.547f,  5.104f,
        5.751f,  6.488f,  7.291f,  8.192f,  9.093f,  10.207f, 11.502f, 12.976f,
        14.582f, 16.384f, 18.350f, 20.644f, 23.429f, 26.214f, 29.491f, 32.767f};
    if (dB > 87)
        return amptable[87];
    return amptable[dB];
}

static int seg_rank(const PhoneK80 *k)
{
    if (k->flags & F_VOWEL)
        return 0;
    if (is_liquid_glide(k))
        return 1;
    if (k->flags & F_PLOSIVE)
        return 4;
    if (k->fnp)
        return 3;
    return 2;
}

static float f6_in_band(float f6)
{
    return f6 > SYNTH_FMAX ? SYNTH_FMAX : f6;
}

static float locus_weight(const PhoneK80 *c, float vowel_f2, int coda_stop)
{
    if (!c)
        return 0.5f;
    if (c->flags & F_RHOTIC)
        return 0.65f;
    if (is_velar_stop(c)) {
        if (coda_stop || vowel_f2 < Shape.back_f2)
            return synth_allo.k_w;
        return 0.60f;
    }
    if (is_nasal_at(c, P_VELAR))
        return 0.80f;
    if (c->fnp > 0 || is_alveolar_stop(c) || is_fricative_at(c, P_ALVEOLAR) ||
        c->place == P_DENTAL || (c->flags & F_TAP))
        return 0.58f;
    if (is_labial(c))
        return coda_stop ? 0.65f : 0.40f;
    if (c->place == P_PALATAL)
        return 0.55f;
    return 0.5f;
}

static float ease(float x)
{
    return x * x * (3.0f - 2.0f * x);
}

/* Blend front and back velar targets over central vowels. Use unscaled
 * vowel F2 so speaker controls cannot change the place classification. */
static float velar_backness(float f2)
{
    return ease(clamp01((1800.0f - f2) / 600.0f));
}

static void locus_f23(const PhoneK80 *c, float vowel_f2, int coda_velar,
                      float *n2, float *n3)
{
    *n2 = (float)c->f2;
    *n3 = (float)c->f3;
    if (is_nasal_at(c, P_VELAR)) {
        /* Use the same velar locus entering, holding and leaving NG. */
        float front = ease(clamp01((vowel_f2 - 1000.0f) / 1150.0f));
        *n2 = 1230.0f + 540.0f * front;
        *n3 = 2050.0f + 410.0f * front;
        /* Bring F3 towards F2 on the way into and out of velar closure. */
        *n3 -= 175.0f + 65.0f * front;
    } else if (is_velar_stop(c)) {
        float back = coda_velar ? 1.0f : velar_backness(vowel_f2);
        *n2 += (synth_allo.k_f2 - *n2) * back;
        *n3 += (synth_allo.k_f3 - *n3) * back;
        if (!(c->flags & F_VOICED) && !coda_velar && vowel_f2 > 0.0f)
            *n2 += 350.0f * back;
        /* Bring the velar resonances together in front vowels. */
        *n2 += 190.0f * (1.0f - back);
        *n3 -= 190.0f * (1.0f - back);
    } else if (is_alveolar_stop(c) || is_nasal_at(c, P_ALVEOLAR) ||
               (c->flags & F_TAP) || c->place == P_DENTAL)
        *n2 = Shape.locus_alv;
    else if (is_labial(c) && !(c->flags & F_GLIDE))
        *n2 = Shape.locus_lab;
}

static int f1_cutback(const PhoneK80 *c)
{
    return ((c->flags & F_PLOSIVE) && !(c->flags & F_VOICED)) || c->fnp > 0;
}

/* Acoustic proxies, not tracked anatomy. F2/F3 move ahead of F1 within
 * the same overlap. Keep the original targets and both endpoints. */
typedef struct {
    float jaw, tongue;
} OralGesture;

static OralGesture oral_gesture(float t)
{
    t = clamp01(t);
    float lead = 0.45f * t * (1.0f - t);
    return (OralGesture){ease(t - lead), ease(t + lead)};
}

static void cv_transition(const PhoneK80 *c, float d[3], float t, float cv_ms,
                          float cv_w)
{
    float p2, p3;
    if (t >= cv_ms)
        return;
    locus_f23(c, d[1], 0, &p2, &p3);
    OralGesture g = oral_gesture(t / cv_ms);
    float w = cv_w * (1.0f - g.tongue);
    if (!f1_cutback(c))
        d[0] += ((float)c->f1 - d[0]) * (cv_w * (1.0f - g.jaw));
    d[1] += (p2 - d[1]) * w;
    d[2] += (p3 - d[2]) * w;
}

static void seed_curr_formants(struct synth *S, SegRun *r)
{
    if (!S->inited && r->k->f1 > 0) {
        S->curr_F[0] = (float)r->k->f1 * r->ts[0];
        S->curr_F[3] = S->v.f4 * r->ts[2];
        S->curr_F[1] = (float)r->k->f2 * r->ts[1];
        S->curr_F[4] = S->v.f5 * r->ts[2];
        S->curr_F[2] = (float)r->k->f3 * r->ts[2];
        S->curr_F[5] = f6_in_band((float)r->k->f6 * r->ts[2]);
        S->curr_BW[0] = r->k->b1;
        S->curr_BW[1] = r->k->b2;
        S->curr_BW[2] = r->k->b3;
        S->curr_BW[3] = r->k->b4;
        S->curr_BW[4] = r->k->b5;
        S->curr_BW[5] = r->k->b6;
        S->rnp.a = 1;
        S->rnp.b = 0;
        S->rnp.c = 0;
        S->rnz.a = 1;
        S->rnz.b = 0;
        S->rnz.c = 0;
        S->rnz.x1 = S->rnz.x2 = 0;
        S->inited = 1;
    }
    if ((r->k->flags & F_RHOTIC) && r->next_index >= 0 &&
        (synth_phones[r->next_index].flags & F_VOWEL) &&
        (r->prev_index < 0 || !is_sonorant(&synth_phones[r->prev_index]))) {
        S->curr_F[1] = (float)r->k->f2 * r->ts[1];
        S->curr_F[2] = (float)r->k->f3 * r->ts[2];
        S->curr_BW[1] = (float)r->k->b2;
        S->curr_BW[2] = (float)r->k->b3;
    }
    /* A nasal still carries voicing. Retain the filter history and let
     * the existing motion model travel to the vowel's F1. */
    if ((r->k->flags & F_VOWEL) && r->prev_index >= 0 &&
        f1_cutback(&synth_phones[r->prev_index]) &&
        !synth_phones[r->prev_index].fnp) {
        S->curr_F[0] = (float)r->k->f1 * r->ts[0];
        S->curr_BW[0] = (float)r->k->b1;
    }

    if ((r->k->flags & F_SHAPELESS) && r->sub_v1 < 0 && r->next_index >= 0 &&
        (synth_phones[r->next_index].flags & F_VOWEL)) {
        const PhoneK80 *vw = &synth_phones[r->next_index];
        S->curr_F[0] = (float)vw->f1 * r->ts[0];
        S->curr_F[1] = (float)vw->f2 * r->ts[1];
        S->curr_F[2] = (float)vw->f3 * r->ts[2];
        S->curr_BW[0] = synth_allo.b1_h;
        S->curr_BW[1] = (float)vw->b2;
        S->curr_BW[2] = (float)vw->b3;
    }
}

static void reduce_vowel(const PhoneK80 *k, int stress, float d[3])
{
    if (!k->reduce_pct || stress != UNSTRESSED)
        return;
    float amount = k->reduce_pct / 100.0f;
    d[0] += (Schwa[0] - d[0]) * amount;
    d[1] += (Schwa[1] - d[1]) * amount;
}

static const PhoneK80 *shape_target(const SegRun *r, float d[3], float b[3])
{
    const PhoneK80 *k = r->k;
    const PhoneK80 *nx = r->next_index >= 0 ? &synth_phones[r->next_index] : 0;
    int after_v =
        r->prev_index >= 0 && (synth_phones[r->prev_index].flags & F_VOWEL);
    int before_v = nx && (nx->flags & F_VOWEL);
    const PhoneK80 *sh = (k->flags & F_SHAPELESS) && before_v ? nx : k;

    d[0] = (float)sh->f1;
    d[1] = (float)sh->f2;
    d[2] = (float)sh->f3;
    b[0] = (float)k->b1;
    b[1] = (float)k->b2;
    b[2] = (float)k->b3;
    if (after_v && !before_v && is_liquid(k)) {
        const float *coda = (k->flags & F_LATERAL) ? DarkL : PostR;
        for (int i = 0; i < 3; ++i)
            d[i] = coda[i];
    }
    if (is_fricative_at(k, P_LABIAL))
        d[1] = Shape.labiodental_f2;
    if ((k->flags & F_LATERAL) && before_v)
        d[1] += ((float)nx->f2 - d[1]) * Shape.l_pull;
    if (is_velar_stop(k))
        locus_f23(k, before_v ? nx->f2 : 0, !before_v, &d[1], &d[2]);
    if (k->e1) {
        float gp =
            ((float)r->done / (float)r->total_dur - synth_pros.diph_hold) /
            (1.0f - synth_pros.diph_hold);
        gp = clamp01(gp);
        /* Give the damped tract time to reach the offglide. */
        gp = ease(clamp01(1.15f * gp));
        d[0] += ((float)k->e1 - d[0]) * gp;
        d[1] += ((float)k->e2 - d[1]) * gp;
        d[2] += ((float)k->e3 - d[2]) * gp;
        if (k->eb1) {
            b[0] += ((float)k->eb1 - b[0]) * gp;
            b[1] += ((float)k->eb2 - b[1]) * gp;
            b[2] += ((float)k->eb3 - b[2]) * gp;
        }
    }
    /* Oral opening under stress is inhibited by a following nasal. */
    if ((k->open_f1_hz || k->retract_f2_hz) && r->stress != UNSTRESSED &&
        !(nx && nx->fnp)) {
        float rate = 4.0f / 3.0f;
        float open = ease(clamp01(rate * r->done / r->total_dur));
        d[0] += k->open_f1_hz * open;
        d[1] -= k->retract_f2_hz * open;
    }
    reduce_vowel(k, r->stress, d);
    return sh;
}

/* Shared nasal timing and excitation by constriction place. The nasal
 * frequencies themselves live with the rest of the acoustic targets. */
typedef struct {
    float medial_drive, final_drive, opening_loss;
    uint8_t medial_ms, final_ms;
} NasalEnvelope;

static const NasalEnvelope *nasal_envelope(const PhoneK80 *k)
{
    static const NasalEnvelope tip = {0.76f, 1.0f, 0.38f, 26, 40};
    static const NasalEnvelope lips = {0.55f, 1.0f, 0.38f, 20, 40};
    static const NasalEnvelope dorsum = {0.76f, 0.50f, 0, 26, 32};
    return k->place == P_VELAR ? &dorsum : is_labial(k) ? &lips : &tip;
}

/* The dorsal closure starts earlier and moves the upper formants together. */
static int anticipates_dorsal_nasal(const SegRun *r)
{
    return r->next_index >= 0 &&
           is_nasal_at(&synth_phones[r->next_index], P_VELAR);
}

/* One relative opening across vowel/nasal boundaries. Keep a short vowel
 * between two nasals coupled when the two movements overlap. */
static float velum_opening(const SegRun *r, float ms_in, float ms_left)
{
    if (r->k->fnp)
        return 1.0f;
    if (!(r->k->flags & F_VOWEL) || r->seg_ms <= 0)
        return 0.0f;
    float opening = 0.0f;
    if (r->prev_index >= 0 && synth_phones[r->prev_index].fnp)
        opening = 1.0f - ms_in / fminf(32.0f, r->seg_ms);
    if (r->next_index >= 0 && synth_phones[r->next_index].fnp) {
        float lead = anticipates_dorsal_nasal(r) ? 40.0f : 26.0f;
        opening = fmaxf(opening, 1.0f - ms_left / fminf(lead, r->seg_ms));
    }
    return ease(clamp01(opening));
}

/* Keep some tongue movement for the first voiced cycles. The release
 * runs on the old clock, so this cannot delay a callback or extend a slot. */
static float cv_span(const SegRun *r, const PhoneK80 *prev, float span)
{
    if (r->voice_start <= 0 || !(r->k->flags & F_VOWEL) ||
        !is_voiceless_stop(prev) || is_labial(prev))
        return span;
    float carry = r->voice_start * 1000.0f / SYNTH_SR;
    float room = r->seg_ms - carry;
    float overlap = fminf(30.0f, 0.5f * room);
    return fmaxf(span, fminf(carry + overlap, r->seg_ms - r->out_ms));
}

static float coarticulate(const SegRun *r, float d[3], float ms_in,
                          float ms_left)
{
    const PhoneK80 *k = r->k;
    float nasal = 0.0f;

    /* Release the lip rounding and palatal constriction into a vowel.
     * Match the endpoint to the following CV transition's initial blend. */
    if ((k->flags & F_GLIDE) && r->next_index >= 0 &&
        (synth_phones[r->next_index].flags & F_VOWEL)) {
        const PhoneK80 *v = &synth_phones[r->next_index];
        float span = fminf(52.0f, r->seg_ms * 0.75f);
        if (ms_left < span) {
            float goal[] = {v->f1, v->f2, v->f3};
            reduce_vowel(v, r->next_stress, goal);
            OralGesture g = oral_gesture(1.0f - ms_left / span);
            float w = 1.0f - locus_weight(k, goal[1], 0);
            for (int n = 0; n < 3; n++)
                d[n] += (goal[n] - d[n]) * w * (n ? g.tongue : g.jaw);
        }
    }
    if (r->next_index >= 0 && r->out_ms > 0.0f && ms_left < r->out_ms) {
        const PhoneK80 *nx = &synth_phones[r->next_index];
        int coda_plosive = is_oral_stop(nx) && r->next_coda;
        int dark_next = r->next_dark_l && (nx->flags & F_LATERAL);
        float half = locus_weight(nx, d[1], coda_plosive);
        float n1 = (float)nx->f1, n2, n3;
        locus_f23(nx, d[1], coda_plosive && is_velar_stop(nx), &n2, &n3);
        if (dark_next) {
            n1 = DarkL[0];
            n2 = DarkL[1];
            n3 = DarkL[2];
        }
        if (nx->flags & F_RHOTIC) {
            n2 = PostR[1];
            n3 = PostR[2];
        }
        OralGesture g = oral_gesture(1.0f - ms_left / r->out_ms);
        float w = g.tongue * half;
        float w1 = g.jaw * half;
        if (!dark_next)
            w1 *= Shape.f1_out_w;
        d[0] += (n1 - d[0]) * w1;
        d[1] += (n2 - d[1]) * w;
        d[2] += (n3 - d[2]) * w;
    }
    if (k->flags & F_VOWEL)
        nasal = velum_opening(r, ms_in, ms_left);
    if (((k->flags & F_VOWEL) || r->release_in) && r->prev_index >= 0 &&
        !(synth_phones[r->prev_index].flags & (F_VOWEL | F_SHAPELESS)) &&
        synth_phones[r->prev_index].f2 > 0) {
        const PhoneK80 *pv = &synth_phones[r->prev_index];
        float cv_ms = Shape.cv_ms;
        float cv_w = locus_weight(pv, d[1], 0);
        if (pv->flags & F_RHOTIC) {
            cv_ms = Shape.cv_r_ms;
            cv_w = Shape.cv_r_w;
        }
        if (r->cv_lead == 0.0f &&
            cv_ms + r->out_ms > r->seg_ms * Shape.cv_frac &&
            r->seg_ms > Shape.cv_min_seg) {
            float room = r->seg_ms * Shape.cv_frac - r->out_ms;
            if (room < Shape.cv_min_room)
                room = Shape.cv_min_room;
            if (cv_ms > room)
                cv_ms = room;
        }
        cv_ms = cv_span(r, pv, cv_ms);
        cv_transition(pv, d, ms_in + r->cv_lead, cv_ms, cv_w);
    }
    if (r->is_plos && !r->is_velar && r->next_index >= 0 &&
        (synth_phones[r->next_index].flags & F_VOWEL) &&
        synth_phones[r->next_index].f2 < Shape.back_round_f2)
        d[1] -= Shape.back_round_drop;
    return nasal;
}

typedef struct {
    float f[3], asp_ms;
    const PhoneK80 *shape;
    int owns_formants, holds_f1, f1_snap;
} StopTarget;

/* Closure owns F1; shaped aspiration owns F1–F3 before coarticulation. */
static StopTarget stop_target(const SegRun *r, float ms_in)
{
    StopTarget t = {{0}, r->asp_ms, r->k, 0, 0, 0};
    float burst = r->burst_ms;
    if (r->is_plos && !r->is_affric) {
        StopTiming timing = stop_timing(r->seg_ms, burst, t.asp_ms);
        burst = timing.burst;
        t.asp_ms = timing.aspiration;
        t.holds_f1 = ms_in < timing.release;
        t.f1_snap = t.holds_f1 && is_voiceless_stop(r->k);
        if (t.asp_ms > 0.0f && ms_in >= r->seg_ms - t.asp_ms &&
            !(r->k->flags & F_VOICED) && r->next_index >= 0 &&
            carries_release(&synth_phones[r->next_index])) {
            const PhoneK80 *v = &synth_phones[r->next_index];
            t.f[0] = (float)v->f1;
            t.f[1] = (float)v->f2;
            t.f[2] = (float)v->f3;
            reduce_vowel(v, r->next_stress, t.f);
            cv_transition(r->k, t.f, ms_in - (r->seg_ms - t.asp_ms),
                          Shape.cv_ms, locus_weight(r->k, t.f[1], 0));
            t.owns_formants = 1;
        }
    }
    if (r->c.coda_kh && r->prev_index >= 0 &&
        (synth_phones[r->prev_index].flags & F_VOWEL) &&
        burst + t.asp_ms > 0.0f && ms_in >= r->seg_ms - burst - t.asp_ms) {
        t.shape = &synth_phones[r->prev_index];
        t.f[0] = (float)t.shape->f1;
        t.f[1] = (float)t.shape->f2;
        t.f[2] = (float)t.shape->f3;
        t.owns_formants = 1;
    }
    return t;
}

static void apply_stop_target(const StopTarget *t, float d[3],
                              const PhoneK80 **sh)
{
    if (t->owns_formants) {
        memcpy(d, t->f, sizeof t->f);
        *sh = t->shape;
    } else if (t->holds_f1)
        d[0] = synth_allo.f1_hold;
}

/* Exact critically damped step for a held target. Position is in Hz,
 * velocity in Hz/ms. Use the actual frame length at phone boundaries. */
static float gesture_step(float position, float *velocity, float target,
                          float dt, float omega)
{
    float error = position - target;
    float slope = *velocity + omega * error;
    float decay = expf(-omega * dt);
    *velocity = (*velocity - omega * slope * dt) * decay;
    return target + (error + slope * dt) * decay;
}

/* Peak early enough for the existing pitch smoother to follow the fall.
 * A carried release consumes part of the vowel's planned interval. */
static float accent_envelope(float fraction)
{
    float t = clamp01(fraction);
    return t < 0.32f ? ease(t / 0.32f) : ease((1.0f - t) / 0.68f);
}

/* Lead the two smoothing stages on accented segments. Limit the lead
 * to the available voiced span so a carried stop keeps its full time. */
static float pitch_target(const SegRun *r, int sample)
{
    float progress = (float)sample / r->total_dur;
    float accent = 0;
    if (r->pr->imp > 0) {
        float span = fmaxf(1.0f, r->total_dur - r->voice_start);
        float lead = fminf(0.034f * SYNTH_SR, 0.23f * span);
        float pos = sample - r->voice_start + lead;
        progress = clamp01((sample + lead) / r->total_dur);
        accent = r->pr->imp * accent_envelope(pos / span);
    }
    float base = r->pr->f0a + (r->pr->f0b - r->pr->f0a) * progress;
    return base + accent;
}

/* Estimate tongue position from the current oral target, before voice
 * scaling. Keep this continuous while the lower formants move. */
static float vowel_front(float f2)
{
    return clamp01((f2 - 1200.0f) / 800.0f);
}

#if SYNTH_SAMPLE_RATE >= 14000
static float vowel_closure(float f1)
{
    return clamp01((500.0f - f1) / 125.0f);
}
#endif

/* Closely spaced F1 and F2 reinforce each other. Use the same measure
 * for pulse timing at the vowel target and damping along the trajectory. */
static float vowel_proximity(float f1, float f2)
{
    return clamp01((900.0f - (f2 - f1)) / 350.0f);
}

static void vowel_resonances(const SegRun *r, const float d[3], float f[6],
                             float bw[6])
{
#if SYNTH_SAMPLE_RATE >= 14000
    /* Separate F4/F5 and raise F6. A front vowel already receives more
     * gain from the lower poles, so spread and damp the upper peaks. */
    float front = vowel_front(d[1]);
    float open = clamp01((d[0] - 500.0f) / 240.0f);
    float close = vowel_closure(d[0]);
    float hs = r->ts[2];
    f[3] += (200.0f + 220.0f * front) * hs;
    f[4] += 500.0f * hs;
    f[5] = f6_in_band((r->k->f6 + 400.0f) * hs);
    bw[1] *= 1.0f + 0.60f * vowel_proximity(d[0], d[1]);
    /* An already broad F3 needs more relief on close front vowels.
     * Keep the normal damping when F1 and F2 are both low. */
    float broad = clamp01((bw[2] - 200.0f) / 200.0f);
    bw[2] *= 1.0f - close * front * (0.32f + 0.24f * broad);
    bw[3] = (140.0f + 300.0f * front + 125.0f * open) * hs;
    bw[4] = (135.0f + 340.0f * front + 160.0f * open) * hs;
    bw[5] = (245.0f + 230.0f * front) * hs;
    /* The cascade suppresses the upper poles on close vowels and
     * reinforces them on open front vowels. Track the moving target. */
    float spread = 0.45f * open * front - 0.36f * close;
    bw[3] *= 1.0f + spread;
    bw[4] *= 1.0f + 0.70f * spread;
    bw[5] *= 1.0f - 0.30f * close;
#else
    (void)f;
    (void)r;
    float back = clamp01((1600.0f - d[1]) / 500.0f);
    float close = clamp01((720.0f - d[0]) / 260.0f);
    float amount = back * close;
    bw[2] *= 1.0f + 0.55f * amount;
    bw[4] *= 1.0f - 0.32f * amount;
    bw[5] *= 1.0f - 0.32f * amount;
    if (r->k->b5_pct)
        bw[4] *= r->k->b5_pct / 100.0f;
    if (r->k->b6_pct)
        bw[5] *= r->k->b6_pct / 100.0f;
    if (r->k->width_pct) {
        float width = r->k->width_pct / 100.0f;
        bw[4] *= width;
        bw[5] *= width;
    }
#endif
}

static void set_tract(struct synth *S, const SegRun *r, const PhoneK80 *sh,
                      const float d[3], const float b[3], int f1_snap,
                      float nasal, float asp_s, float ms_in,
                      const PhoneK80 *noise_shape)
{
    float hs = r->ts[2];
    float tgt_F[6] = {d[0] * r->ts[0], d[1] * r->ts[1],
                      d[2] * r->ts[2], S->v.f4 * hs,
                      S->v.f5 * hs,    f6_in_band((float)r->k->f6 * hs)};
    int own = sh == r->k;
    float b1_hz = own ? b[0] : synth_allo.b1_h;
    if (r->is_plos && !r->is_affric && !(r->k->flags & F_VOICED) &&
        asp_s > 0.0f) {
        if (ms_in >= r->seg_ms - asp_s)
            b1_hz = synth_allo.b1_h;
    }
    /* Damping floor: default bwscale=2 already meets it. */
    float wb1 = 1.0f + r->breath, wb2 = 1.0f + Shape.breath_b2 * r->breath;
    float tgt_BW[6] = {b1_hz * (r->bw12 > wb1 ? r->bw12 : wb1),
                       (own ? b[1] : sh->b2) * (r->bw12 > wb2 ? r->bw12 : wb2),
                       (own ? b[2] : sh->b3) * r->bw3,
                       (float)r->k->b4 * hs,
                       (float)r->k->b5 * hs,
                       (float)r->k->b6 * hs};

    if (r->k->flags & F_VOWEL)
        vowel_resonances(r, d, tgt_F, tgt_BW);
    for (int n = 1; n < 6; n++)
        if (tgt_F[n] < tgt_F[n - 1] + Shape.min_gap)
            tgt_F[n] = tgt_F[n - 1] + Shape.min_gap;
    float *F = S->curr_F;
    /* Reuse the full-frame coefficient except at a split or a short
     * final frame. Bandwidth and upper poles follow the same clock as F1–3. */
    float step = r->speed;
    if (r->todo > 0 && r->todo != SYNTH_FRAME && r->tau_ms > 0)
        step = 1.0f - expf(-r->todo * 1000.0f / SYNTH_SR / r->tau_ms);
    for (int n = 0; n < 6; n++) {
        float s = n == 0 && f1_snap ? 1.0f : step;
        if (n < 3 && r->todo > 0 && r->tau_ms > 0 && s < 1.0f) {
            float dt = r->todo * 1000.0f / SYNTH_SR;
            float omega = (n == 0 ? 1.9f : 2.3f) / fmaxf(r->tau_ms, 0.5f);
            S->curr_F[n] = gesture_step(S->curr_F[n], &S->motion.velocity[n],
                                        tgt_F[n], dt, omega);
            if (n && S->curr_F[n] < S->curr_F[n - 1] + Shape.min_gap) {
                S->curr_F[n] = S->curr_F[n - 1] + Shape.min_gap;
                S->motion.velocity[n] = 0;
            }
        } else {
            if (n < 3)
                S->motion.velocity[n] = 0;
            S->curr_F[n] += (tgt_F[n] - S->curr_F[n]) * s;
        }
        S->curr_BW[n] += (tgt_BW[n] - S->curr_BW[n]) * s;
    }

    for (int n = 0; n < 6; n++) {
        /* All phones route F1 through the cascade only. Keep the parallel
         * indices aligned with formant numbers, leaving slot zero idle. */
        if (n == 0)
            continue;
        /* Keep the outgoing fricative's poles until its gain reaches zero. */
        if (ms_in < r->tail_ms && r->tail_gain[n] != 0.0f)
            continue;
        float pbw = S->v.bpar[n];
        if (n == 2 && is_velar_stop(noise_shape))
            pbw = 620.0f;
        setup_resonator(&S->rpar[n], F[n], pbw);
        S->rpar[n].a *= par_ref_lut_lookup(S->par_ref_lut, n, F[n]);
    }

    if (nasal > 0.0f) {
        /* Follow the nearest nasal's own zero through the vowel. The
         * port can still be closing after both neighbours have passed. */
        const PhoneK80 *owner = r->k;
        if (!owner->fnp) {
            int before = r->prev_index, after = r->next_index;
            if (before >= 0 && synth_phones[before].fnp &&
                (after < 0 || !synth_phones[after].fnp ||
                 ms_in < r->seg_ms * 0.5f))
                owner = &synth_phones[before];
            else if (after >= 0 && synth_phones[after].fnp)
                owner = &synth_phones[after];
        }
        float target = owner->fnp ? owner->fnz : DEF_FNZ_TAIL;
        float dt = r->todo * 1000.0f / SYNTH_SR;
        if (S->motion.nasal_zero == 0)
            S->motion.nasal_zero = target;
        S->motion.nasal_zero +=
            (target - S->motion.nasal_zero) * dt / (6.0f + dt);
        target = S->motion.nasal_zero;
        float fnz = Shape.nasal_fnp + nasal * (target - Shape.nasal_fnp);
        setup_resonator(&S->rnp, Shape.nasal_fnp * r->ts[0], S->v.bnp);
        setup_antiresonator(&S->rnz, fnz * r->ts[0], S->v.bnz);
    } else {
        S->rnp.a = 1;
        S->rnp.b = 0;
        S->rnp.c = 0;
        S->rnp.y1 = S->rnp.y2 = 0.0f;
        S->rnz.a = 1;
        S->rnz.b = 0;
        S->rnz.c = 0;
        S->rnz.x1 = S->rnz.x2 = 0.0f;
    }
}

static int vowel_substrate(const SegRun *r, float s[3])
{
    const PhoneK80 *v1 = r->sub_v1 >= 0 ? &synth_phones[r->sub_v1] : 0;
    const PhoneK80 *v2 = r->sub_v2 >= 0 ? &synth_phones[r->sub_v2] : 0;
    float a[3] = {0, 0, 0}, b[3] = {0, 0, 0};

    if (v1) {
        a[0] = v1->e1 ? (float)v1->e1 : (float)v1->f1;
        a[1] = v1->e1 ? (float)v1->e2 : (float)v1->f2;
        a[2] = v1->e1 ? (float)v1->e3 : (float)v1->f3;
        reduce_vowel(v1, r->sub_s1, a);
    }
    if (v2) {
        b[0] = (float)v2->f1;
        b[1] = (float)v2->f2;
        b[2] = (float)v2->f3;
        reduce_vowel(v2, r->sub_s2, b);
    }
    if (!v1 && !v2)
        return 0;
    float u = r->run_len > 0
                  ? clamp01((float)(r->run_off + r->done) / (float)r->run_len)
                  : 0.0f;
    OralGesture g = oral_gesture(u);
    for (int n = 0; n < 3; n++)
        s[n] = v1 && v2 ? a[n] + (b[n] - a[n]) * (n ? g.tongue : g.jaw)
                        : (v1 ? a[n] : b[n]);
    return 1;
}

static int substrate_scope(const PhoneK80 *k)
{
    /* Anterior constrictions leave the tongue body free to track
     * the surrounding vowels. Liquids and glides have their own targets. */
    int anterior =
        is_labial(k) || k->place == P_ALVEOLAR || k->place == P_DENTAL;
    return anterior &&
           (is_oral_stop(k) || k->fnp || (k->flags & (F_FRICATIVE | F_TAP)));
}

static void apply_substrate(const SegRun *r, float d[3])
{
    float s[3];
    if (!vowel_substrate(r, s))
        return;
    const PhoneK80 *k = r->k;
    if (k->flags & F_SHAPELESS) {
        d[0] = s[0];
        d[1] = s[1];
        d[2] = s[2];
        return;
    }
    if (is_nasal_at(k, P_VELAR)) {
        locus_f23(k, s[1], 0, &d[1], &d[2]);
        return;
    }
    if (!substrate_scope(k))
        return;
    float l2, l3;
    locus_f23(k, s[1], 0, &l2, &l3);
    float w = locus_weight(k, s[1], r->c.coda);
    d[1] = s[1] + w * (l2 - s[1]);
    d[2] = s[2] + w * (l3 - s[2]);
}

typedef struct {
    float f[3], bw[3], nasal, asp_ms, ms_in;
    const PhoneK80 *shape;
    int f1_snap;
} TractTarget;

static TractTarget tract_target(const SegRun *r)
{
    TractTarget t;
    t.ms_in = (float)r->done * 1000.0f / SYNTH_SR;
    float ms_left = (float)(r->total_dur - r->done) * 1000.0f / SYNTH_SR;
    t.shape = shape_target(r, t.f, t.bw);
    StopTarget stop = stop_target(r, t.ms_in);
    t.nasal = 0.0f;
    if (!stop.owns_formants) {
        apply_substrate(r, t.f);
        t.nasal = coarticulate(r, t.f, t.ms_in, ms_left);
        float rise = anticipates_dorsal_nasal(r) ? 0.0f : Shape.nasal_f1;
        t.f[0] += rise * t.nasal;
    }
    apply_stop_target(&stop, t.f, &t.shape);
    t.f1_snap = stop.f1_snap;
    t.asp_ms = stop.asp_ms;
    return t;
}

static void frame_shape(struct synth *S, SegRun *r, const SegRun *release)
{
    TractTarget t = tract_target(r);
    /* A nasal port cannot shut instantly, even across a consonant cluster. */
    float dt = r->todo * 1000.0f / SYNTH_SR;
    float port = r->k->fnp ? 1.0f : t.nasal;
    S->motion.velum += (port - S->motion.velum) * dt / (3.0f + dt);
    if (S->motion.velum < 0.001f)
        S->motion.velum = 0;
    t.nasal = S->motion.velum;
    if (release && release->asp_ms > 0.0f &&
        release->done * 1000.0f / SYNTH_SR >= release->seg_ms - release->asp_ms)
        t.bw[0] = synth_allo.b1_h;
    set_tract(S, r, t.shape, t.f, t.bw, t.f1_snap, t.nasal, t.asp_ms, t.ms_in,
              release ? release->k : r->k);
}

static int liquid_after_vowel(const SegRun *r)
{
    return is_liquid(r->k) && r->prev_index >= 0 &&
           (synth_phones[r->prev_index].flags & F_VOWEL);
}

static int coda_liquid(const SegRun *r)
{
    return liquid_after_vowel(r) &&
           (r->next_index < 0 ||
            !(synth_phones[r->next_index].flags & F_VOWEL));
}

static int between_vowels(const SegRun *r)
{
    return r->prev_index >= 0 && r->next_index >= 0 &&
           (synth_phones[r->prev_index].flags & F_VOWEL) &&
           (synth_phones[r->next_index].flags & F_VOWEL);
}

/* The low F2 of dark L follows a much larger change after a high front
 * vowel than after EH or AO. Keep some of that vowel's drive. */
static float liquid_support(const SegRun *r)
{
    if (!(r->k->flags & F_LATERAL) || !coda_liquid(r))
        return 0;
    return synth_phones[r->prev_index].lateral_pct / 100.0f;
}

/* A nasal between vowels needs a distinct low-level interval. At a
 * phrase end, retain more energy after a close vowel than an open one. */
static float nasal_drive(const SegRun *r)
{
    const NasalEnvelope *env = nasal_envelope(r->k);
    if (between_vowels(r))
        return env->medial_drive;
    if (!r->phrase_final || r->prev_index < 0)
        return 1.0f;
    const PhoneK80 *prev = &synth_phones[r->prev_index];
    if (!(prev->flags & F_VOWEL))
        return 1.0f;
    float f1 = prev->e1 ? prev->e1 : prev->f1;
    float open = clamp01((f1 - 400.0f) / 200.0f);
    return env->final_drive - env->opening_loss * open;
}

/* Time starts when this segment actually owns the source. A preceding
 * stop may still be releasing while the tongue is moving into the vowel. */
typedef struct {
    float rise_ms, opening;
} Phonation;

static Phonation phonation_onset(const SegRun *r)
{
    Phonation p = {0};
    if (!carries_release(r->k) || r->prev_index < 0)
        return p;
    const PhoneK80 *prev = &synth_phones[r->prev_index];
    if (r->voice_start > 0) {
        p.rise_ms = 14.0f;
        p.opening = (prev->flags & F_VOICED) ? 0.0f : 0.65f;
    } else if (prev->flags & F_FRICATIVE) {
        p.rise_ms = (prev->flags & F_VOICED) ? 26.0f : 42.0f;
        p.opening = (prev->flags & F_VOICED) ? 0.25f : 1.0f;
    } else if (prev->flags & F_TAP) {
        p.rise_ms = 24.0f;
    } else if (is_oral_stop(prev) && (prev->flags & F_VOICED)) {
        p.rise_ms = 9.0f;
    }
    float room = (r->render_dur - r->voice_start) * 1000.0f / SYNTH_SR;
    /* Leave very short carriers on the original ramp. Otherwise a new
     * rise could finish before the old interpolator reaches its target. */
    p.rise_ms = room < 2.0f * synth_timing.ramp_ms
                    ? 0.0f
                    : fminf(p.rise_ms, 0.5f * room);
    return p;
}

/* Approach the tongue contact before the tap. Carry the ending level
 * into the tap instead of fading to silence and starting a second pulse. */
#define TAP_ENTRY_GAIN 0.45f

/* Level, spectral tilt and pulse shaping follow one rounding gesture. */
typedef struct {
    float gain, tilt_relief, depth, release_ms;
} GlideSource;

static const GlideSource *glide_source(const PhoneK80 *k)
{
    static const GlideSource rounded = {0.75f, 0.40f, 0.48f, 24.0f};
    static const GlideSource plain = {1.0f, 0, 0, 0};
    return is_labial(k) ? &rounded : &plain;
}

static void segment_sources(struct synth *S, SegRun *r)
{
    /* Vowels and liquids use the cascade. Their idle parallel bank can
     * finish the preceding hiss without copying resonators or adding time. */
    if (carries_release(r->k) && r->prev_index >= 0 && !r->voice_start &&
        S->prev_AF > 0 && !(synth_phones[r->prev_index].flags & F_PLOSIVE)) {
        /* Let the outgoing hiss overlap the first part of voicing. */
        float rise = phonation_onset(r).rise_ms;
        float span = 0.625f * fmaxf(rise, synth_timing.ramp_ms);
        r->tail_ms = fminf(span, 0.5f * r->seg_ms);
        memcpy(r->tail_gain, S->pA, sizeof r->tail_gain);
        r->tail_ab = S->ab_gain;
    }
    int av_base = r->k->v_db;
    if (av_base && is_liquid_glide(r->k) && r->next_index >= 0 &&
        (synth_phones[r->next_index].flags & F_VOWEL))
        av_base = (int)synth_phones[r->next_index].v_db - Level.liquid_av_drop;

    int av_db = av_base;
    if (r->c.coda_kh)
        av_db = synth_allo.coda_k_av;
    if (av_db < 0)
        av_db = 0;
    float decl = powf(10.0f, r->pr->avd / 20.0f);
    r->AV_end = dB2lin((uint8_t)av_db) * decl;
    /* The narrower low poles add level most strongly on open vowels.
     * Compensate at the source, inside the existing onset/offset ramps. */
    if (stressed_vowel(r))
        r->AV_end *= 1.0f - 0.26f * clamp01((r->k->f1 - 450.0f) / 250.0f);
    /* Lowering all three formants costs more level in R than in dark L. */
    if ((r->k->flags & F_RHOTIC) && coda_liquid(r))
        r->AV_end *= 1.65f;
    r->AV_end *= 1.0f + 0.78f * liquid_support(r);
    if (r->k->fnp)
        r->AV_end *= nasal_drive(r);
    if (r->is_tap)
        r->AV_end *= 0.55f;
    /* Preserve the low buzz that distinguishes Z from S when reducing the
     * overall voicing gain. Frication keeps its own level. */
    if (av_db && (r->k->flags & F_FRICATIVE))
        r->AV_end *= is_labial(r->k) ? 1.08f : 1.26f;
    if (r->k->flags & F_GLIDE)
        r->AV_end *= glide_source(r->k)->gain;
    r->AV_beg = (av_db && !r->c.coda_kh) ? S->prev_AV : 0.0f;

    int ah_db = (int)r->k->ah_db;
    if (r->c.unreleased) {
        ah_db = 0;
    } else if (r->c.cluster_p)
        ah_db = 0;
    else if (r->c.coda_kh)
        ah_db = synth_allo.coda_k_ah;
    else if (r->c.coda_th)
        ah_db = synth_allo.coda_t_ah;
    else if (r->c.coda && !(r->k->flags & F_VOICED))
        ah_db = synth_allo.coda_ah;
    if (ah_db > Level.ah_max)
        ah_db = Level.ah_max;
    int af_db = (int)r->k->af_db;
    if (r->c.unreleased || r->c.coda_kh)
        af_db = 0;
    else if (r->c.cluster_p)
        af_db = synth_allo.pt_af;
    r->AF_end = dB2lin((uint8_t)af_db);
    if (is_alveolar_stop(r->k) && r->release_next && !r->c.tr_affric)
        r->AF_end *= 1.22f;

    r->AH_end = dB2lin((uint8_t)ah_db) +
                r->voiced_only * r->breath * r->AV_end * Level.breath_ah;
    r->AF_beg = !af_db                                  ? 0.0f
                : (r->is_plos && af_db > S->prev_af_db) ? r->AF_end
                                                        : S->prev_AF;
    if (r->tail_ms > 0)
        r->AF_beg = S->prev_AF;
    if (r->prev_index >= 0 && is_oral_stop(&synth_phones[r->prev_index]) &&
        carries_release(r->k))
        r->AV_beg = 0.0f;
    r->AH_beg = (r->AH_end <= 0.0f)       ? 0.0f
                : (ah_db > S->prev_ah_db) ? r->AH_end
                                          : S->prev_AH;

    if (r->is_tap) {
        r->AV_beg *= TAP_ENTRY_GAIN;
        r->AH_beg *= TAP_ENTRY_GAIN;
    }
    r->af_db = af_db;
    r->ah_db = ah_db;
    uint8_t a2f = r->k->a2f;
    uint8_t a3f = r->k->a3f, a4f = r->k->a4f, a5f = r->k->a5f, a6f = r->k->a6f;
    if (r->c.coda_kh) {
        a2f = a3f = a4f = a5f = a6f = 0;
    } else if (is_alveolar_stop(r->k)) {
        if (a4f < Level.alv_a4)
            a4f = Level.alv_a4;
        a6f = 0;
        if (r->release_next)
            a5f = 61;
    } else if (is_velar_stop(r->k)) {
        /* Keep the front-vowel F3 burst audible without the low spike. */
        a2f = 53;
        a3f = 53;
        if (a4f > Level.vel_a4)
            a4f = Level.vel_a4;
        if (a5f > 0)
            a5f = 0;
    }
    if (r->c.tr_affric) {
        a3f = PALATAL_A3;
        a4f = PALATAL_A4;
        a5f = PALATAL_A5;
    }
    float A2 = dB2lin(a2f), A3 = dB2lin(a3f);
    float A4 = dB2lin(a4f), A5 = dB2lin(a5f), A6 = dB2lin(a6f);

    if (is_velar_stop(r->k) && r->next_index >= 0 &&
        (synth_phones[r->next_index].flags & F_VOWEL)) {
        float back = velar_backness(synth_phones[r->next_index].f2);
        A2 *= back;
        /* Preserve the front-vowel F3 cue. Back G is dominated by F2,
         * while back K can still peak through F3 alone. */
        A2 *= 1.0f - ((r->k->flags & F_VOICED) ? 0.50f : 0.25f) * back;
        if (!(r->k->flags & F_VOICED))
            A3 *= 1.0f - 0.20f * back;
    }
    float AB = dB2lin(r->k->ab);
    S->pA[1] = -PARALLEL_MASTER * SYNTH_PAR_AMP[1] * A2;
    S->pA[2] = PARALLEL_MASTER * SYNTH_PAR_AMP[2] * A3;
    S->pA[3] = -PARALLEL_MASTER * SYNTH_PAR_AMP[3] * A4;
    S->pA[4] = PARALLEL_MASTER * SYNTH_PAR_AMP[4] * A5;
    S->pA[5] = -PARALLEL_MASTER * SYNTH_PAR_AMP[5] * A6;
    S->ab_gain = PARALLEL_MASTER * SYNTH_PAR_AB * AB;

    r->out_fade = 0.0f;
    if (r->next_index < 0)
        r->out_fade = synth_timing.fade_end;
    else if (synth_phones[r->next_index].flags & F_PLOSIVE)
        r->out_fade = ((r->k->flags & (F_FRICATIVE | F_VOICED)) == F_FRICATIVE)
                          ? synth_timing.fade_fric
                      : (synth_phones[r->next_index].flags & F_VOICED)
                          ? synth_timing.fade_vd
                          : synth_allo.fade_into_t;
    else if (r->next_voiceless)
        r->out_fade = synth_timing.fade_vl;
}

static void frame_sources(struct synth *S, const SegRun *r)
{
    if (r->done + r->todo >= r->total_dur) {
        S->prev_AV = r->AV_end;
        S->prev_AF = r->AF_end;
        S->prev_AH = r->AH_end;
        S->prev_af_db = r->af_db;
        S->prev_ah_db = r->ah_db;
    }
    S->flutter_ph1 += FlutterHz[0] * (float)r->todo / SYNTH_SR;
    S->flutter_ph1 -= floorf(S->flutter_ph1);
    S->flutter_ph2 += FlutterHz[1] * (float)r->todo / SYNTH_SR;
    S->flutter_ph2 -= floorf(S->flutter_ph2);
    S->flutter_ph3 += FlutterHz[2] * (float)r->todo / SYNTH_SR;
    S->flutter_ph3 -= floorf(S->flutter_ph3);
    S->flutter = (S->v.flutter / 50.0f) * 0.01f *
                 (sinf(2.0f * SYNTH_PI * S->flutter_ph1) +
                  sinf(2.0f * SYNTH_PI * S->flutter_ph2) +
                  sinf(2.0f * SYNTH_PI * S->flutter_ph3));
}

static float smooth_f0(struct synth *S, float target)
{
    if (S->f0_smooth <= 0.0f)
        S->f0_smooth = S->f0_stage = target;
    float k = F0_SMOOTH_K;
    S->f0_stage += (target - S->f0_stage) * k;
    S->f0_smooth += (S->f0_stage - S->f0_smooth) * k;
    return S->f0_smooth;
}

/* Hold shape and shimmer per glottal cycle; keep the amplitude envelope
 * sample-continuous. */
static void source_cycle(struct synth *S, const SegRun *r)
{

    S->source_oq = r->open_quotient;
    S->tilt.b = r->tilt_pole;
    /* Sample the continuous gesture only at a new glottal cycle, including LF.
     */
    float airy = S->motion.opening * (1.0f - 0.5f * S->motion.effort);
    S->source_oq += (Breath.oq_max - S->source_oq) * 0.35f * airy;
    S->tilt.b += (1.0f - S->tilt.b) * 0.12f * airy;
    S->shimmer_gain = powf(10.0f, S->v.shimmer * gauss(&S->prng) / 20.0f);
    S->jit = 1.0f + 0.01f * S->v.jitter * gauss(&S->prng);
    /* Reuse the two cycle draws. Stronger pulses close earlier in the cycle.
     * Bound the effect even for exaggerated jitter and shimmer controls. */
    float drift = 8.0f * (S->jit - 1.0f) - 1.5f * (S->shimmer_gain - 1.0f);
    drift = fminf(0.04f, fmaxf(-0.04f, drift));
    S->motion.cycle_drift += 0.35f * (drift - S->motion.cycle_drift);
    float shape = S->motion.cycle_drift;
    /* Use the live pressure, before it is saved at the end of the frame.
     * Back pressure softens closure. The amplitude already follows oral_flow.
     */
    shape += 0.10f * r->air.pressure;
    S->source_oq =
        fminf(Breath.oq_max, fmaxf(synth_timing.oq_min, S->source_oq + shape));
    S->tilt.b += 4.0f * shape * S->tilt.b * (1.0f - S->tilt.b);
    S->tilt.a = 1.0f - S->tilt.b;
    S->tilt.c = 0.0f;
}

static float advance_source(struct synth *S, float f0, const SegRun *r)
{
    /* At maximum declination a negative edge perturbation can exceed
     * the remaining pitch. A nonpositive frequency has no voiced cycle. */
    if (r->AV_end <= 0.0f || f0 <= 0.0f) {
        S->phase = 0.0f;
        S->source_active = 0;
        return 0.0f;
    }
    if (!S->source_active) {
        source_cycle(S, r);
        S->source_active = 1;
    }
    float dt = f0 * S->jit / SYNTH_SR;
    S->phase += dt;
    if (S->phase >= 1.0f) {
        S->phase -= floorf(S->phase);
        S->di_odd = !S->di_odd;
        source_cycle(S, r);
    }
    return dt;
}

/* Travel with the tract in both directions. Keep obstruent onsets and
 * vowel hiatus on their own clocks, including retained stop releases. */
static float sonorant_span(const SegRun *r)
{
    if (r->prev_index < 0 || r->voice_start || !is_sonorant(r->k))
        return 0;
    const PhoneK80 *prev = &synth_phones[r->prev_index];
    if (!is_sonorant(prev) || (prev->flags & r->k->flags & F_VOWEL))
        return 0;
    float span = coda_liquid(r)             ? 48.0f
                 : is_liquid_glide(r->k)    ? 40.0f
                 : (r->k->fnp || prev->fnp) ? 24.0f
                                            : 20.0f;
    if (r->k->fnp && (prev->flags & F_VOWEL)) {
        /* The following vowel needs an audible nasal constriction first.
         * Phrase-final nasals can carry the vowel farther into closure. */
        const NasalEnvelope *env = nasal_envelope(r->k);
        if (between_vowels(r))
            span = env->medial_ms;
        else if (r->phrase_final)
            span = env->final_ms;
    } else if (liquid_after_vowel(r) && between_vowels(r))
        span = 48.0f;
    span += 14.0f * liquid_support(r);
    return fminf(span, r->seg_ms * 0.75f);
}

/* Normalized pressure reservoir. Charge during closure, vent after release.
 * The same state follows the source into a vowel or short liquid. */
static float air_step(Airflow *a, float target, float tau_ms)
{
    float step = 1000.0f / (tau_ms * SYNTH_SR + 1000.0f);
    a->pressure += step * (target - a->pressure);
    return 2.0f * a->pressure / (1.0f + a->pressure);
}

/* Derivative of x^3 (1-x)^5, a bounded puff with zero net area. */
static float lip_pulse(float elapsed_ms)
{
    float x = elapsed_ms / 18.0f;
    if (x <= 0.0f || x >= 1.0f)
        return 0.0f;
    float y = (1.0f - x) * (1.0f - x);
    return 4.0f * x * x * y * y * (3.0f - 8.0f * x);
}

/* A voiceless release may run inside the following carrier. B keeps its
 * burst before that boundary. Exclude codas, clusters and blocked releases. */
static int labial_onset(const SegRun *r)
{
    return is_labial(r->k) && !r->c.unreleased && !r->c.coda &&
           (r->release_next ||
            (is_oral_stop(r->k) && (r->k->flags & F_VOICED) &&
             r->next_index >= 0 &&
             carries_release(&synth_phones[r->next_index])));
}

static float oral_flow(SegRun *r, float ms, float *gv, float *af, float *ah)
{
    Airflow *a = &r->air;
    if (!is_oral_stop(r->k)) {
        if (r->k->flags & F_FRICATIVE) {
            float voice = (r->k->flags & F_VOICED) ? *gv : 0.0f;
            float flow = air_step(a, 0.60f - 0.20f * voice, 9.0f);
            *af *= 0.78f + 0.30f * flow;
        } else
            air_step(a, 0.0f, 5.0f);
        return 0.0f;
    }
    StopTiming t = stop_timing(r->seg_ms, r->burst_ms, r->asp_ms);
    float elapsed = ms - t.release;
    if (elapsed < 0.0f || r->c.unreleased) {
        air_step(a, (r->k->flags & F_VOICED) ? 0.72f : 1.0f, 10.0f);
        a->at_release = a->pressure;
        *gv *= 1.0f - 0.42f * a->pressure;
        /* A sealed voiced stop loses transglottal drive as pressure builds.
         * Leave a low buzz and keep the release pressure intact. */
        if (r->k->flags & F_VOICED) {
            float load = a->pressure / 0.72f;
            load = (load - 0.74f) / 0.26f;
            *gv *= 1.0f - 0.93f * ease(clamp01(load));
        }
        return 0.0f;
    }
    /* Shape the noise drive, preserving the original noise clock and
     * independent labial pressure pulses. Short releases retain a peak. */
    if (!is_labial(r->k) && t.burst > 0 && elapsed < t.burst) {
        float rise = r->is_velar ? 4.0f : 2.0f;
        rise = fminf(rise, 0.35f * t.burst);
        *af *= ease(clamp01(elapsed / rise));
    }
    float flow = air_step(a, 0.0f, 6.0f);
    *ah *= 1.0f + 0.15f * flow;
    /* A released final T vents through the teeth. Let the jet build over
     * the first millisecond, then hand it to a decaying air tail. */
    if (r->phrase_final && r->c.coda_th && t.burst > 0) {
        float rise = ease(clamp01(elapsed / 1.2f));
        float fade =
            ease(clamp01((elapsed - t.burst) / fmaxf(t.aspiration, SYNTH_EPS)));
        *af *= rise * (0.85f + 1.65f * a->at_release);
        *ah *= 1.35f * (1.0f - fade);
        return 0.0f;
    }
    /* A released labial before a vowel excites the tract. B has only
     * the burst itself, P can use the following aspiration as well. */
    if (t.burst > 0 && labial_onset(r)) {
        float width = fminf(18.0f, t.burst + t.aspiration);
        float puff = lip_pulse(18.0f * elapsed / width);
        float drive = *af * a->at_release;
        return (r->release_next ? 1.10f : 0.56f) * drive * puff;
    }
    if (is_labial(r->k) && is_voiceless_stop(r->k) && r->phrase_final &&
        t.burst > 0) {
        float pulse = *af * a->at_release * lip_pulse(elapsed);
        /* Open the air path gradually behind the pressure transient.
         * The fading jet reaches zero before the aspiration gate closes. */
        float air = fmaxf(t.aspiration, SYNTH_EPS);
        float age = clamp01((elapsed - t.burst) / air);
        *ah *= ease(clamp01(elapsed / 10.0f)) * (1.0f - ease(age));
        *af *= 0.17f * ease(clamp01(elapsed / 1.8f));
        return 1.32f * pulse;
    }
    *af *= 0.90f + 0.20f * flow;
    return 0.0f;
}

/* The tract and source can belong to different phones during a retained
 * release. There is one pressure history for the voice, advanced once per
 * sample by the source that owns that instant. All drives are relative. */
static void couple_excitation(struct synth *S, SegRun *r, float ms, float gv,
                              float gf, float gh, float *av, float *af,
                              float *ah)
{
    int stop = is_oral_stop(r->k);
    float voiced = (r->k->flags & F_VOICED) ? gv : 0;
    int closed =
        stop && (r->c.unreleased ||
                 ms < stop_timing(r->seg_ms, r->burst_ms, r->asp_ms).release);
    float target = closed ? 1.0f : stop ? 0.0f : r->k->af_db ? 0.76f * gf : 0;
    float opening =
        r->k->flags & F_VOICED ? (r->k->af_db ? 0.3f * gf : 0) : fmaxf(gh, gf);
    if (r->phrase_final && is_sonorant(r->k)) {
        float span = fminf(
            45.0f, 0.50f * (r->seg_ms - r->voice_start * 1000.0f / SYNTH_SR));
        float release =
            ease(clamp01(1.0f - (r->seg_ms - ms) / fmaxf(span, SYNTH_EPS)));
        opening += 0.65f * release;
        voiced *= 1.0f - release;
        *av *= 1.0f - 0.85f * release;
        *ah *= 1.0f + 1.5f * release;
    }
    float k = 1000.0f / (1000.0f + 3.0f * SYNTH_SR);
    S->motion.constriction += k * (target - S->motion.constriction);
    S->motion.opening += k * (opening - S->motion.opening);
    r->air.pressure *= 1.0f - S->motion.velum * k;
    float effort = voiced * (1.0f - r->air.pressure);
    S->motion.effort += k * (effort - S->motion.effort);
    float jet = S->motion.constriction * r->air.pressure;
    *af *= (stop ? 0.86f : 0.90f) + 0.22f * jet;
    *av *= 1.0f - 0.16f * S->motion.opening - 0.10f * r->air.pressure;
    *ah *= 1.0f + 0.20f * S->motion.opening * (1.0f - S->motion.effort);
}

/* The /b/ burst ends at the vowel boundary. Fit a zero-area pressure
 * transient inside the available burst. The longer final /p/ already
 * has its own cascade pulse. Shape only labial noise, never the vowel. */
static float labial_release(SegRun *r, float ms, float noise, float drive)
{
    StopTiming t = stop_timing(r->seg_ms, r->burst_ms, r->asp_ms);
    float elapsed = ms - t.release;
    if (r->c.unreleased || t.burst <= 0 || elapsed < 0 || elapsed >= t.burst)
        return 0;
    float k = 1.0f - expf(-2 * SYNTH_PI * 1450.0f / SYNTH_SR);
    r->lip_lp[0] += k * (noise - r->lip_lp[0]);
    r->lip_lp[1] += k * (r->lip_lp[0] - r->lip_lp[1]);
    float edge = fminf(elapsed, t.burst - elapsed);
    float hiss = r->lip_lp[1] * ease(clamp01(edge / 0.8f));
    if (labial_onset(r))
        return 0.65f * hiss;
    if (is_labial(r->k) && is_voiceless_stop(r->k) && r->phrase_final)
        return hiss;
    float puff = lip_pulse(18.0f * elapsed / fmaxf(t.burst, SYNTH_EPS));
    return 2.35f * hiss + 3.1f * drive * r->air.at_release * puff;
}

static float pulse_depth(struct synth *S, const SegRun *r)
{
    float depth = 0;
    /* Ease into the shelf as F1 rises away from the fundamental. The
     * moving weight feeds the pole so updates cannot step its output. */
    if (r->k->flags & F_VOWEL) {
        depth = 0.05f + 0.90f * ease(clamp01((S->curr_F[0] - 395.0f) / 200.0f));
    }
    if (r->k->flags & F_GLIDE) {
        const GlideSource *g = glide_source(r->k);
        if (g->release_ms > 0)
            depth = g->depth * ease(clamp01((r->total_dur - r->done) * 1000.0f /
                                            (g->release_ms * SYNTH_SR)));
    }
    /* A nasal closure can begin during the last vowel cycle. Follow the
     * actual frame duration, including partial frames at a release. */
    float dt = r->todo * 1000.0f / SYNTH_SR;
    S->motion.pulse_depth += (depth - S->motion.pulse_depth) * dt / (6.0f + dt);
    depth = S->motion.pulse_depth;
    return depth;
}

/* The carried K and the incoming vowel share a tract. The front-vowel
 * release already has a strong F3 cue. Restrict the extra jet to back
 * and central vowels and let it die inside the existing aspiration. */
static float velar_jet(const SegRun *r)
{
    if (!is_velar_stop(r->k) || (r->k->flags & F_VOICED) || !r->release_next ||
        r->next_index < 0 || r->c.unreleased || r->asp_ms <= 0.0f)
        return 0.0f;
    const PhoneK80 *next = &synth_phones[r->next_index];
    return next->flags & F_VOWEL ? velar_backness(next->f2) : 0.0f;
}

static void render_frame_samples(struct synth *S, SegRun *r)
{
    CascadeRamp ramp[6];
    prepare_cascade(S, ramp);
    float inv_frame = r->todo > 0 ? 1.0f / r->todo : 0;
    float depth = pulse_depth(S, r);
    float jet = velar_jet(r);
    Phonation onset = phonation_onset(r);
    int before_tap =
        r->next_index >= 0 && (synth_phones[r->next_index].flags & F_TAP);
    /* AH already scales with breath. Limit the additional modulation on
     * deliberately breathy voices and leave stop aspiration alone. */
    float breath_mix = r->breath > 0 ? 0.2f / fmaxf(0.2f, r->breath) : 0;
    /* Low F1 and F2 together suppress the upper breath spectrum. Follow the
     * moving tract so a glide out of the vowel changes color gradually. */
    float back = clamp01((Shape.back_f2 - S->curr_F[1]) / 500.0f) *
                 clamp01((700.0f - S->curr_F[0]) / 300.0f);
    float wide = 0.16f + 0.32f * back;
    float loss = 0.22f + 0.57f * back;
    /* A tap closes once, then reopens into the next vowel. */
    float blend_ms =
        r->is_tap ? fminf(8.0f, 0.75f * r->seg_ms) : sonorant_span(r);
    /* Select F2/F3/F4 contributions once for this frame. */
    static const float upper_pole[3] = {0, 0, 1};
    const float *weights = upper_pole;
    float upper = 0.0f;
    if (liquid_after_vowel(r)) {
        /* The parallel F4 already receives differentiated excitation.
         * Restore a bounded amount as F3 drops. Scale the difference
         * for sample rate and leave the cascade's F1–F3 motion intact. */
        float low = clamp01((3200.0f - S->curr_F[2]) / 750.0f);
        float gain = (r->k->flags & F_LATERAL) ? 0.78f : 0.63f;
        upper = gain * low * (SYNTH_SR / 22050.0f);
    }
    /* Keep the parallel bank free for an incoming obstruent release. */
    if (r->k->fnp && r->k->place != P_ALVEOLAR && r->prev_index >= 0 &&
        (synth_phones[r->prev_index].flags & F_VOWEL)) {
        upper = 0.32f * S->motion.velum * (SYNTH_SR / 22050.0f);
        if (r->k->place == P_VELAR) {
            static const float close_pair[3] = {1.8f, -1.65f, 0.20f};
            weights = close_pair;
            upper *= 1.85f;
        }
    }
    r->air.pressure = S->motion.pressure;
    for (int i = 0; i < r->todo; i++) {
        float ms_in = (float)(r->done + i) * 1000.0f / SYNTH_SR;
        float g_v, g_f, g_h;
        source_gates(ms_in, r->seg_ms, r->is_plos, r->is_affric, r->burst_ms,
                     (r->k->flags & F_VOICED) != 0 || r->c.deasp, r->asp_ms,
                     r->voice_start == 0 &&
                         (!S->sounding || S->prev_AV <= 0.0f || S->prev_stop ||
                          r->k->v_db == 0),
                     r->out_fade, &g_v, &g_f, &g_h);
        /* Articulation starts at release; periodic voicing starts after
         * aspiration. */
        float source_ms = ms_in - r->voice_start * 1000.0f / SYNTH_SR;
        if (r->voice_start > 0 && source_ms < synth_timing.onset_ms) {
            float onset = 0.5f - 0.5f * cosf(SYNTH_PI * source_ms /
                                             synth_timing.onset_ms);
            g_v *= onset;
            g_f *= onset;
            g_h *= onset;
        }
        if (jet > 0.0f && g_h > 0.0f) {
            float left = clamp01((r->seg_ms - ms_in) / r->asp_ms);
            g_f = fmaxf(g_f, 0.75f * jet * left * g_h);
        }
        if (is_alveolar_stop(r->k) && !r->is_affric)
            g_f *= synth_allo.gf_t;
        if (before_tap) {
            float span = fminf(synth_timing.fade_dx, r->seg_ms * 0.5f);
            float contact = ease(clamp01(1.0f - (r->seg_ms - ms_in) / span));
            float gain = 1.0f - (1.0f - TAP_ENTRY_GAIN) * contact;
            g_v *= gain;
            g_h *= gain;
        }
        if (r->c.coda_kh) {
            float t_rel = r->seg_ms - r->burst_ms - r->asp_ms;
            if (ms_in < t_rel)
                g_v = 0.0f;
            else {
                float u =
                    (ms_in - t_rel) / (r->burst_ms + r->asp_ms + SYNTH_EPS);
                g_v = (u < synth_timing.kh_voice_span)
                          ? (1.0f - u / synth_timing.kh_voice_span) *
                                synth_timing.kh_voice_level
                          : 0.0f;
            }
            if (r->seg_ms - ms_in < synth_allo.coda_k_fade)
                g_h *= (r->seg_ms - ms_in) / synth_allo.coda_k_fade;
        }
        float env =
            g_v > g_f ? (g_v > g_h ? g_v : g_h) : (g_f > g_h ? g_f : g_h);

        float avr = source_ms < synth_timing.ramp_ms
                        ? source_ms * synth_timing.ramp_rate
                        : 1.0f;
        float AF = r->AF_beg + (r->AF_end - r->AF_beg) * avr;
        if (blend_ms > 0.0f)
            avr = ease(clamp01(source_ms / fmaxf(blend_ms, SYNTH_EPS)));
        float AV = r->AV_beg + (r->AV_end - r->AV_beg) * avr;
        float AH = r->AH_beg + (r->AH_end - r->AH_beg) * avr;
        if (source_ms >= 0 && source_ms < onset.rise_ms) {
            float effort = ease(source_ms / fmaxf(onset.rise_ms, SYNTH_EPS));
            float opening = onset.opening * (1.0f - effort);
            /* Replace the short AV ramp. Voiced fricatives retain their
             * buzz. A voiceless predecessor starts with breath instead. */
            if (r->AV_beg > 0.0f)
                AV = r->AV_beg + (r->AV_end - r->AV_beg) * effort;
            else {
                AV = r->AV_end;
                g_v = fminf(g_v, effort);
            }
            AH += r->breath * r->AV_end * opening * Level.breath_ah;
        }
        if (r->k->flags & F_FRICATIVE) {
            float rise = r->k->place == P_DENTAL || r->k->place == P_LABIAL
                             ? synth_allo.af_weak
                             : synth_allo.af_s;
            if (rise > r->seg_ms * synth_timing.af_rise_frac)
                rise = r->seg_ms * synth_timing.af_rise_frac;
            if (rise < 1.0f)
                rise = 1.0f;
            if (ms_in < rise)
                AF *= ms_in / rise;
        }

        float pressure_pulse = oral_flow(r, ms_in, &g_v, &AF, &AH) * S->gf_lin;
        couple_excitation(S, r, ms_in, g_v, g_f, g_h, &AV, &AF, &AH);
        float flutter = S->flutter;

        float target = pitch_target(r, r->done + i);
        float ms_left =
            (float)(r->total_dur - r->done - i) * 1000.0f / SYNTH_SR;
        float pert = 0.0f;
        float ph = r->ph, pt = r->pt;
        if (ms_in < synth_pros.pert_ms)
            pert += ph * (1.0f - ms_in / synth_pros.pert_ms);
        if (ms_left < synth_pros.pert_ms)
            pert += pt * (1.0f - ms_left / synth_pros.pert_ms);

        float f0 = (smooth_f0(S, target) + pert) * (1.0f + flutter);

        float dt = advance_source(S, f0, r);
        if (S->source_active && r->sampled_oq != S->source_oq) {
            r->sampled_oq = S->source_oq;
            r->inv_oq = 1.0f / S->source_oq;
            if (S->v.source == SYNTH_SOURCE_LF)
                lf_setup(&r->lf, S->source_oq, S->v.lf_return);
        }
        float phase = S->phase;
        float noise_voicing =
            S->source_active && AV > 0.001f && f0 > 1.0f ? g_v : 0.0f;

        float di =
            r->creak && S->di_odd && ms_in < synth_timing.creak_ms
                ? synth_timing.creak_di * (1.0f - ms_in / synth_timing.creak_ms)
                : 0.0f;
        float gph = phase - di * (1.0f - S->source_oq);
        float gmix =
            !S->source_active || gph < 0.0f ? 0.0f
            : S->v.source == SYNTH_SOURCE_LF
                ? (1.0f - di) * lf_sample(&r->lf, gph, dt)
                : (1.0f - di) * glottal(gph, S->source_oq, r->inv_oq, dt);
        float live = AV * S->gv_lin * S->shimmer_gain * g_v;
        float pulse = shape_pulse(S, live * gmix, depth);
        float glot_cas = pulse;

        float asp = 0.0f, fric = 0.0f;
        float tail = 0.0f;
        if (ms_in < r->tail_ms)
            tail = 1.0f - ease(ms_in / fmaxf(r->tail_ms, SYNTH_EPS));
        if (env > 0.001f || tail > 0) {
            float raw = noise_raw(&S->ng);
            float w = noise_filtered(&S->ng, raw);
            float n = noise_am_mod(w, phase, noise_voicing);
            float air = n;
            float mix = noise_voicing * breath_mix;
            if (mix > 0.0f)
                air = w * breath_window(gph, r->inv_oq, mix);
            S->asp_lp = (1.0f - S->asp_pole) * air + S->asp_pole * S->asp_lp;
            float breath = S->asp_lp;
            /* Keep some of the common 3.5 kHz noise above the 458 Hz pole. */
            breath += mix * (wide * air - loss * breath);
            asp = AH * g_h * S->gh_lin * S->asp_cal * breath;
            float fn = n;
            /* Smooth the modulation of voiced turbulence through closure.
             * Keep the same mean noise drive without a half-cycle step. */
            if ((r->k->flags & F_FRICATIVE) && (r->k->flags & F_VOICED)) {
                float amount = is_labial(r->k) ? 0.18f : 0.35f;
                float arch = ease(fabsf(2.0f * phase - 1.0f)) - 0.5f;
                fn = w * (1.0f - noise_voicing * (0.25f + amount * arch));
            }
            if (is_alveolar_stop(r->k))
                fn = noise_am_mod(noise_alv(&S->ng, raw), phase, noise_voicing);
            else if (is_velar_stop(r->k)) {
                float noise = noise_vel(&S->ng, raw);
                /* The difference between the two low-pass stages has no
                 * DC response. Reuse both states and the same noise draw. */
                noise += jet * (1.85f * (S->ng.y1 - noise) - 0.25f * noise);
                fn = noise_am_mod(noise, phase, noise_voicing);
            }
            fric = AF * g_f * S->gf_lin * S->noise_cal * fn;
            if (tail > 0)
                fric = r->AF_beg * S->gf_lin * S->noise_cal * fn;
            if (is_oral_stop(r->k) && is_labial(r->k) && g_f > 0)
                fric = labial_release(r, ms_in, fric, AF * S->gf_lin);
        }

        float xc = glot_cas + asp;
        xc += pressure_pulse;
        xc = run_resonator(&S->rnp, xc);
        xc = run_antiresonator(&S->rnz, xc);
        xc = run_cascade(S, xc, ramp, (r->todo - i - 1) * inv_frame);
        float yc = xc;

        float par_src = pulse + asp;
        if (r->par_sync) {
            S->prev_par = par_src;
            r->par_sync = 0;
        }
        int stop = is_oral_stop(r->k);
        /* During overlap the outgoing poles still belong to the fricative.
         * Feed them noise alone while the vowel enters through the cascade. */
        int noise_only = stop || r->is_tap || tail > 0;
        float xp = noise_only ? fric : fric + par_src - S->prev_par;
        S->prev_par = par_src;
        int parallel = !stop || g_f > 0.02f;
        float rin = parallel ? xp : 0.0f;
        float yp = S->ab_gain * xp;
        yp += tail * r->tail_ab * fric;
        float drive = upper > 0.0f
                          ? upper * ease(clamp01(fminf(ms_in, ms_left) / 18.0f))
                          : 0.0f;
        for (int m = 1; m < 6; m++) {
            float yk = run_resonator(&S->rpar[m], rin);
            if (drive > 0.0f && m <= 3 && weights[m - 1] != 0.0f)
                yp += drive * weights[m - 1] * yk;
            yp += tail * r->tail_gain[m] * yk;
            if (parallel)
                yp += S->pA[m] * yk;
        }

        float y = yc + yp;

        emit(S, y * S->master);
    }
    S->motion.pressure = r->air.pressure;
}

/* Per-segment targets. source_cycle samples these only at pulse boundaries. */
static void configure_phonation(const struct synth *S, SegRun *r)
{
    r->voiced_only =
        ((r->k->flags & F_VOICED) && !(r->k->flags & F_PLOSIVE)) ? 1.0f : 0.0f;
    r->breath = breath_amount(S->v.breath, r->voiced_only != 0.0f);
    Resonator target_tilt = {0};
    float tilt = S->v.tilt + Breath.tl_span * r->breath - r->pr->avd * 0.5f;
    /* Close back vowels lose more upper harmonics through the cascade.
     * Keep the voice control and leave open front vowels alone. */
    if (r->k->flags & F_VOWEL) {
        float lift = r->stress == UNSTRESSED
                         ? 0.0f
                         : 5.0f * (1.0f - vowel_front(r->k->f2));
        tilt -= fminf(0.55f * S->v.tilt, lift);
    }
    if (r->k->flags & F_GLIDE)
        tilt -= glide_source(r->k)->tilt_relief * S->v.tilt;
#if SYNTH_SAMPLE_RATE >= 14000
    /* Keep the original LF source and unstressed timing. A close vowel
     * needs less attenuation before it enters the narrow lower poles. */
    if (S->v.source == SYNTH_SOURCE_KLATT && stressed_vowel(r)) {
        float close = vowel_closure(r->k->f1);
        float lift = close * (1.5f + vowel_front(r->k->f2));
        tilt -= fminf(0.30f * S->v.tilt, lift);
    }
#endif
    setup_tilt(&target_tilt, tilt);
    r->tilt_pole = target_tilt.b;

    r->open_quotient = S->v.oq * 0.01f;
    /* Reduce the first harmonic on Klatt vowels. A global reduction also
     * weakens the buzz in voiced fricatives. Keep the LF timing independent. */
    if (S->v.source == SYNTH_SOURCE_KLATT && (r->k->flags & F_VOWEL)) {
        float scale = 0.80f;
        /* Keep the longer pulse on close vowels where F1 already
         * emphasizes H2. Preserve alternating pulses across vowel hiatus. */
        if (r->stress != UNSTRESSED) {
            float paired = vowel_proximity(r->k->f1, r->k->f2);
            float open = clamp01((r->k->f1 - 350.0f) / 100.0f);
            scale -= (0.18f - 0.10f * paired) * open;
#if SYNTH_SAMPLE_RATE >= 14000
            /* Shortening the most closed vowels as well can introduce
             * spurious pulse alternation across a vowel boundary. */
            if (r->stress == PRIMARY)
                scale -= 0.05f * open;
#endif
        }
        r->open_quotient *= scale;
    }
    if (r->stress == PRIMARY)
        r->open_quotient *= synth_timing.oq_primary;
    r->open_quotient += Breath.oq_span * r->breath;
    if (r->open_quotient > Breath.oq_max)
        r->open_quotient = Breath.oq_max;
    if (r->open_quotient < synth_timing.oq_min)
        r->open_quotient = synth_timing.oq_min;
    r->sampled_oq = 0.0f;
}

static void configure_motion(SegRun *r)
{
    r->tau_ms = r->is_plos                 ? synth_timing.tau_plos
                : (r->k->flags & F_RHOTIC) ? synth_timing.tau_r
                : (r->k->fnp > 0)          ? synth_timing.tau_nasal
                : (r->k->flags & F_VOWEL)  ? synth_timing.tau_vowel
                                           : synth_timing.tau_cons;
    if (r->tau_ms > r->seg_ms * synth_timing.tau_frac)
        r->tau_ms = r->seg_ms * synth_timing.tau_frac;
    float reach = r->seg_ms - synth_timing.settle * r->tau_ms;
    r->out_ms = 0.0f;
    if (r->next_index >= 0 &&
        seg_rank(r->k) <= seg_rank(&synth_phones[r->next_index])) {
        float want = synth_pros.co_ms;
        if (anticipates_dorsal_nasal(r) && (r->k->flags & F_VOWEL))
            want = 56.0f;
        if ((r->k->flags & F_VOWEL) &&
            is_liquid_glide(&synth_phones[r->next_index]))
            want = r->seg_ms * synth_timing.out_liquid;
        else if ((r->k->flags & F_VOWEL) &&
                 (synth_phones[r->next_index].flags & F_PLOSIVE)) {
            want = r->seg_ms * synth_timing.out_plos;
            if (!r->next_coda && is_alveolar_stop(&synth_phones[r->next_index]))
                want = synth_timing.out_alv;
            else if (r->next_coda &&
                     is_voiceless_stop(&synth_phones[r->next_index]) &&
                     (is_velar_stop(&synth_phones[r->next_index]) ||
                      is_labial(&synth_phones[r->next_index])))
                want = synth_allo.velar_bend;
        }
        /* Reserve the nucleus before anticipating a following closure or
         * liquid. No change to the planned duration or source clock. */
        if (stressed_vowel(r))
            want = fminf(want, 0.40f * r->seg_ms);
        r->out_ms = (want < reach) ? want : (reach > 0.0f ? reach : 0.0f);
    }

    r->speed =
        1.0f - expf(-(float)SYNTH_FRAME * 1000.0f / SYNTH_SR / r->tau_ms);
}

/* The tail has already sounded. The next phrase needs fresh moving
 * coefficients, including the first cascade ramp. Preserve the fixed
 * poles, voice calibration, random streams, flutter and output clock. */
static void finish_pause(struct synth *S)
{
    S->sounding = S->prev_stop = S->inited = 0;
    S->prev_AF = S->prev_AH = S->prev_AV = S->prev_par = 0.0f;
    S->prev_af_db = S->prev_ah_db = 0;
    S->f0_smooth = S->f0_stage = S->phase = 0.0f;
    S->source_active = S->di_odd = 0;
    S->asp_lp = 0.0f;
    S->ng = (NoiseGen){.rng = S->ng.rng};
    S->tilt.y1 = S->tilt.y2 = 0.0f;
    S->rnp = (Resonator){0};
    S->rnz = (Antiresonator){0};
    memset(S->rcas, 0, 6 * sizeof S->rcas[0]);
    for (int n = 6; n < S->ncas; ++n)
        S->rcas[n].y1 = S->rcas[n].y2 = 0.0f;
    memset(S->rpar, 0, sizeof S->rpar);
    memset(&S->motion, 0, sizeof S->motion);
}

static int phoneme_setup(struct synth *S, SegRun *r, const SegPros *pr,
                         int stress)
{
    r->pr = pr;
    r->ph *= (float)S->v.pitch;
    r->pt *= (float)S->v.pitch;
    r->stress = stress;
    float shorten = (100.0f - (float)S->v.throat) / Tract.step;
    r->ts[0] = 1.0f + shorten * Tract.f1;
    r->ts[1] = 1.0f + shorten * Tract.f2;
    r->ts[2] = 1.0f + shorten * Tract.f3;
    r->ts[0] *= S->v.formant_scale[0];
    r->ts[1] *= S->v.formant_scale[1];

    float before[3] = {S->curr_F[0], S->curr_F[1], S->curr_F[2]};
    seed_curr_formants(S, r);
    for (int j = 0; j < 3; ++j)
        if (before[j] != S->curr_F[j])
            S->motion.velocity[j] = 0;

    if (r->k->flags & F_PAUSE) {
        if (r->pr->dur > 0.5f) {
            S->master = ((float)S->v.mouth / 100.0f) * SYNTH_OUT_SCALE;
            int ms = synth_pause_ms(&S->v, r->pr);
            render_silence(S, (int)((float)ms * SYNTH_SR / 1000.0f) - r->done);
            finish_pause(S);
        }
        return 0;
    }

    if (!synth_seg_timing(&S->v, r))
        return 0;

    r->render_dur = r->total_dur;
    if (r->phrase_final && is_sonorant(r->k)) {
        int limit = r->render_dur / 2;
        r->total_dur += r->release_room < limit ? r->release_room : limit;
    }
    if (r->release_next) {
        int length = (int)((r->burst_ms + r->asp_ms) * SYNTH_SR / 1000.0f);
        if (length > r->release_room)
            length = r->release_room;
        float release_ms = length * 1000.0f / SYNTH_SR;
        if (r->burst_ms > release_ms)
            r->burst_ms = release_ms;
        r->asp_ms = release_ms - r->burst_ms;
        r->total_dur += length;
    }

    S->master = ((float)S->v.mouth / 100.0f) * SYNTH_OUT_SCALE;

    r->seg_ms = (float)r->total_dur * 1000.0f / SYNTH_SR;

    configure_phonation(S, r);
    configure_motion(r);
    r->done = 0;
    r->is_tap = (r->k->flags & F_TAP) != 0;
    r->par_sync = r->is_plos || r->is_tap || S->prev_stop || r->k->v_db == 0;
    return 1;
}

static void render_phoneme(struct synth *S, SegRun *r, const SegPros *pr,
                           int stress, SegRun *release)
{
    /* Finish the same glottal cycle, filters and air gesture inside the
     * pause. A stop release must never be continued across this boundary. */
    if ((r->k->flags & F_PAUSE) && release->done < release->total_dur &&
        is_sonorant(release->k)) {
        while (release->done < release->total_dur) {
            int left = release->total_dur - release->done;
            release->todo = left < SYNTH_FRAME ? left : SYNTH_FRAME;
            frame_shape(S, release, NULL);
            frame_sources(S, release);
            render_frame_samples(S, release);
            release->done += release->todo;
            r->done += release->todo;
        }
    }
    if (!carries_release(r->k))
        release->total_dur = release->done = 0;
    if (!phoneme_setup(S, r, pr, stress))
        return;

    r->voice_start = release->total_dur - release->done;
    if (r->voice_start > r->render_dur)
        r->voice_start = r->render_dur;
    int local_source = 0;
    while (r->done < r->render_dur) {
        SegRun *source = release->done < release->total_dur ? release : r;
        if (source == r && !local_source) {
            segment_sources(S, r);
            local_source = 1;
        }
        r->todo = SYNTH_FRAME;
        if (r->todo > r->render_dur - r->done)
            r->todo = r->render_dur - r->done;
        if (r->todo > source->total_dur - source->done)
            r->todo = source->total_dur - source->done;
        source->todo = r->todo;
        frame_shape(S, r, source == r ? NULL : source);
        frame_sources(S, source);
        render_frame_samples(S, source);
        if (source != r)
            source->done += r->todo;
        r->done += r->todo;
    }
    S->sounding = 1;
    S->prev_stop = !local_source || is_voiceless_stop(r->k);
    if (r->release_next || (local_source && r->done < r->total_dur))
        *release = *r;
}

void synth_default_voice(struct voice *v)
{
    v->formant_scale[0] = v->formant_scale[1] = 1.0f;
    v->pitch = SYNTH_DEFAULT_PITCH;

    v->speed = 104;
    v->throat = 85;
    v->mouth = 100;
    v->flutter = 25.0f;
    v->jitter = 0.25f;
    v->shimmer = 0.1f;
    v->tilt = 9.0f;
    v->oq = 65.0f;

    v->breath = 0.20f;
    v->bwscale = 2.0f;
    for (int i = 0; i < 6; i++)
        v->bpar[i] = SYNTH_BPAR[i];
    v->bnp = v->bnz = 100.0f;
    v->f4 = (float)DEF_F4;
    v->f5 = (float)DEF_F5;
    v->declination = 18.0f;
    v->gv = 56.0f;
    v->gh = 49.2f;
    v->gf = 53.7f;

    v->nfc = SYNTH_SAMPLE_RATE >= 14000 ? SYNTH_NCAS : 5;
    v->source = SYNTH_SOURCE_KLATT;
    v->lf_return = 0.045f;
}

void synth_reset(struct synth *S)
{
    struct voice v = S->v;
    memset(S, 0, offsetof(struct synth, par_ref_lut));
    S->v = v;
    S->ng.rng = 1u;
    S->prng = 0x9E3779B9u;
    S->jit = S->shimmer_gain = 1.0f;
    S->noise_cal = SYNTH_NOISE_RMS * sqrtf(SYNTH_SR / 10000.0f);

    S->asp_pole = expf(-2.0f * SYNTH_PI * Noise.asp_hz / SYNTH_SR);
    S->asp_cal = aspiration_calibration(S->asp_pole, S->noise_cal);
    S->gv_lin = src_gain(S->v.gv);
    S->gh_lin = src_gain(S->v.gh);
    S->gf_lin = src_gain(S->v.gf);
    {
        float hs =
            1.0f + ((100.0f - (float)S->v.throat) / Tract.step) * Tract.f3;
        /* Cap upper poles at HighPole.top: digital resonator gain overshoots
         * near Nyquist. */
        float top = SYNTH_FMAX < HighPole.top ? SYNTH_FMAX : HighPole.top;
        int k = 0;
        for (; 6 + k < SYNTH_NCAS; k++) {
            float F = (HighPole.f + HighPole.step * (float)k) * hs;
            if (k >= 2 && F >= top)
                break;
            setup_resonator(&S->rcas[6 + k], F,
                            (HighPole.bw + HighPole.bw_step * (float)k) * hs);
        }
#if SYNTH_SAMPLE_RATE == 48000 && SYNTH_NCAS >= 12
        /* Restore the upper response of the 22.05 kHz cascade. Install the
         * fitted network as a unit or leave a reduced cascade untouched. */
        int needed = 6 + k + 3;
        if (k >= 3 && k <= 5 && needed <= SYNTH_NCAS && needed <= S->v.nfc) {
            setup_resonator(&S->rcas[6 + k++], 5750, 3300);
            setup_resonator(&S->rcas[6 + k++], 8000, 650);
            setup_resonator(&S->rcas[6 + k++], 7500, 1050);
        }
#endif
        S->ncas = S->v.nfc < 6 + k ? S->v.nfc : 6 + k;
    }
    setup_tilt(&S->tilt, S->v.tilt);
}

void synth_init(struct synth *S, const struct voice *v)
{
    if (v)
        S->v = *v;
    else
        synth_default_voice(&S->v);
    synth_clamp_voice(&S->v);
    synth_reset(S);
    memset(S->par_ref_lut[0], 0, sizeof S->par_ref_lut[0]);
    float hs = 1.0f + ((100.0f - (float)S->v.throat) / Tract.step) * Tract.f3;
    int f6_in_band_at_init = 0;
    for (int ph = 0; ph < ROWS; ph++)
        if (synth_phones[ph].f6 &&
            (float)synth_phones[ph].f6 * hs < SYNTH_FMAX) {
            f6_in_band_at_init = 1;
            break;
        }
    for (int n = 1; n < 6; n++)
        calibrate_row(S->par_ref_lut[n], S->v.bpar[n],
                      n == 5 && f6_in_band_at_init);
}

int synth_speak(struct synth *S, const struct event *ev, int n, int16_t *out,
                int out_cap)
{
    struct utt u;
    if (!S || !synth_valid_events(ev, n) || out_cap < 0)
        return -1;
    if (n == 0)
        return 0;
    if (synth_plan_utterance(&S->v, ev, n, &u, S->pros) < 0)
        return -1;

    S->out = out;
    S->out_cap = out ? out_cap : 0;
    S->out_len = 0;

    SegRun release = {0};
    for (int i = 0; i < n; i++) {
        SegRun r;
        synth_plan_segment(&u, i, &r);
        int t0 = S->out_len;
        render_phoneme(S, &r, &S->pros[i], r.stress, &release);
        if (S->on_phone)
            S->on_phone(i, t0, S->out_len, S->on_phone_user);
    }
    return S->out_len;
}
