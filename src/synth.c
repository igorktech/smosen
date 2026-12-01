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
    float back_f2, labiodental_f2, l_pull, reduce_ah;
    float f1_out_w;
    float nas_ms, nas_unstr_ms, nas_after_n;
    float nas_in_ms, nas_in_frac, nas_in_min_ms, nas_in_amount;
    float cv_ms, cv_r_ms, cv_r_w, cv_frac, cv_min_seg, cv_min_room;
    float back_round_f2, back_round_drop;
    float nasal_f1, nasal_fnp, min_gap, breath_b2;
    float locus_alv, locus_lab;
} Shape = {
    .back_f2 = 1500,
    .labiodental_f2 = 800,
    .l_pull = 0.35f,
    .reduce_ah = 0.85f,
    .f1_out_w = 0.35f,
    .nas_ms = 16,
    .nas_unstr_ms = 10,
    .nas_after_n = 0.45f,
    .nas_in_ms = 22,
    .nas_in_frac = 0.35f,
    .nas_in_min_ms = 8,
    .nas_in_amount = 0.22f,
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

static float par_ref_for_sr(float F, float BW, float sr)
{
    if (sr == 10000.0f)
        return 1.0f;

    return sqrtf(res_band_power(F, BW, 10000.0f) /
                 (res_band_power(F, BW, sr) + SYNTH_EPS));
}

static float par_ref_10k(float F, float BW)
{
    return par_ref_for_sr(F, BW, SYNTH_SR);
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

static float run_resonator(Resonator *rp, float x)
{
    float y = rp->a * x + rp->b * rp->y1 + rp->c * rp->y2;
    rp->y2 = rp->y1;
    rp->y1 = y;
    return y;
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
    if (ms < t0 + rise)
        return (ms - t0) / rise;
    if (ms < t1)
        return 1.0f;
    return 1.0f - (ms - t1) / fall;
}

static inline float round_gate(float x)
{
    return x > 0.0f && x < 1.0f ? 0.5f - 0.5f * cosf(SYNTH_PI * x) : x;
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
            e = (seg_ms - ms) / out_ms;
        *gv = *gf = *gh = clamp01(e);
        return;
    }
    float burst = affricate ? synth_allo.affric : burst_ms;
    float asp = affricate ? 0.0f : asp_ms;
    if (burst + asp > seg_ms) {
        float k = seg_ms / (burst + asp);
        burst *= k;
        asp *= k;
    }
    float t_b = seg_ms - burst - asp;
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

static void emit(struct synth *S, float x)
{
    x = soft_clip(x);
    if (S->out && S->out_len < S->out_cap)
        S->out[S->out_len] = (int16_t)lrintf(x * 32767.0f);
    S->out_len++;
}

static void render_silence(struct synth *S, int duration_ms)
{
    int n = (int)((float)duration_ms * SYNTH_SR / 1000.0f);
    for (int i = 0; i < n; i++) {
        float xc = run_resonator(&S->tilt, 0.0f);
        xc = run_resonator(&S->rnp, xc);
        xc = run_antiresonator(&S->rnz, xc);
        for (int m = 0; m < S->ncas; m++)
            xc = run_resonator(&S->rcas[m], xc);
        float yp = 0.0f;
        for (int m = 0; m < 6; m++)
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
    if (is_liquid_glide(c) && id(c) == PH_R)
        return 0.65f;
    if (c->flags & F_VELAR) {
        if (coda_stop || vowel_f2 < Shape.back_f2)
            return synth_allo.k_w;
        return 0.60f;
    }
    if (c->fnp > 0 || is_alveolar_stop(c) || id(c) == PH_S || id(c) == PH_Z ||
        c->place == P_DENTAL || id(c) == DX)
        return 0.58f;
    if (is_labial(c))
        return coda_stop ? 0.65f : 0.40f;
    if (c->place == P_PALATAL)
        return 0.55f;
    return 0.5f;
}

static void locus_f23(const PhoneK80 *c, float vowel_f2, int coda_velar,
                      float *n2, float *n3)
{
    *n2 = (float)c->f2;
    *n3 = (float)c->f3;
    if (c->flags & F_VELAR) {
        if (coda_velar || vowel_f2 < Shape.back_f2) {
            *n2 = synth_allo.k_f2;
            *n3 = synth_allo.k_f3;
        }
    } else if (is_alveolar_stop(c) || id(c) == PH_N || id(c) == DX ||
               c->place == P_DENTAL)
        *n2 = Shape.locus_alv;
    else if (is_labial(c) && id(c) != PH_W)
        *n2 = Shape.locus_lab;
}

static int velar_nonfront(int next_index)
{
    if (next_index >= 0 && (synth_phones[next_index].flags & F_VOWEL))
        return synth_phones[next_index].f2 < Shape.back_f2;
    return 1;
}

static int f1_cutback(const PhoneK80 *c)
{
    return ((c->flags & F_PLOSIVE) && !(c->flags & F_VOICED)) || c->fnp > 0;
}

static void cv_transition(const PhoneK80 *c, float d[3], float t, float cv_ms,
                          float cv_w)
{
    float p2, p3;
    if (t >= cv_ms)
        return;
    locus_f23(c, d[1], 0, &p2, &p3);
    float w = cv_w * (1.0f - t / cv_ms);
    if (!f1_cutback(c))
        d[0] += ((float)c->f1 - d[0]) * w;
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
    if (S->inited && S->curr_F[0] <= 0.0f && r->k->f1 > 0) {
        S->curr_F[0] = (float)r->k->f1 * r->ts[0];
        S->curr_F[1] = (float)r->k->f2 * r->ts[1];
        S->curr_F[2] = (float)r->k->f3 * r->ts[2];
        S->curr_BW[0] = (float)r->k->b1;
        S->curr_BW[1] = (float)r->k->b2;
        S->curr_BW[2] = (float)r->k->b3;
    }
    if (id(r->k) == PH_R && r->next_index >= 0 &&
        (synth_phones[r->next_index].flags & F_VOWEL) &&
        (r->prev_index < 0 || !is_sonorant(&synth_phones[r->prev_index]))) {
        S->curr_F[1] = (float)r->k->f2 * r->ts[1];
        S->curr_F[2] = (float)r->k->f3 * r->ts[2];
        S->curr_BW[1] = (float)r->k->b2;
        S->curr_BW[2] = (float)r->k->b3;
    }
    if ((r->k->flags & F_VOWEL) && r->prev_index >= 0 &&
        f1_cutback(&synth_phones[r->prev_index])) {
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

static int ng_compact(const SegRun *r)
{
    if (r->next_index >= 0) {
        const PhoneK80 *n = &synth_phones[r->next_index];
        return ((n->flags & F_VOWEL) && n->f2 < Shape.back_f2) ||
               ((n->flags & F_VELAR) && (n->flags & F_PLOSIVE));
    }
    return r->prev_index >= 0 &&
           (synth_phones[r->prev_index].flags & F_VOWEL) &&
           synth_phones[r->prev_index].f2 < Shape.back_f2;
}

static void reduce_vowel(const PhoneK80 *k, int stress, float d[3])
{
    if (id(k) != PH_AH || stress != UNSTRESSED)
        return;
    d[0] += (Schwa[0] - d[0]) * Shape.reduce_ah;
    d[1] += (Schwa[1] - d[1]) * Shape.reduce_ah;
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
    int dark_l = id(k) == PH_L && after_v && !before_v;
    if (dark_l) {
        d[0] = DarkL[0];
        d[1] = DarkL[1];
        d[2] = DarkL[2];
    }
    if (id(k) == PH_V || id(k) == PH_F)
        d[1] = Shape.labiodental_f2;
    int post_r = id(k) == PH_R && after_v && !before_v;
    if (post_r) {
        d[0] = PostR[0];
        d[1] = PostR[1];
        d[2] = PostR[2];
    }
    if (id(k) == PH_L && !dark_l && before_v)
        d[1] += ((float)nx->f2 - d[1]) * Shape.l_pull;
    if (((k->flags & F_VELAR) && velar_nonfront(r->next_index)) ||
        (id(k) == PH_NG && ng_compact(r))) {
        d[1] = synth_allo.k_f2;
        d[2] = synth_allo.k_f3;
    }
    if (k->e1) {
        float gp =
            ((float)r->done / (float)r->total_dur - synth_pros.diph_hold) /
            (1.0f - synth_pros.diph_hold);
        gp = clamp01(gp);
        d[0] += ((float)k->e1 - d[0]) * gp;
        d[1] += ((float)k->e2 - d[1]) * gp;
        d[2] += ((float)k->e3 - d[2]) * gp;
        if (k->eb1) {
            b[0] += ((float)k->eb1 - b[0]) * gp;
            b[1] += ((float)k->eb2 - b[1]) * gp;
            b[2] += ((float)k->eb3 - b[2]) * gp;
        }
    }
    reduce_vowel(k, r->stress, d);
    return sh;
}

static float coarticulate(const SegRun *r, float d[3], float ms_in,
                          float ms_left)
{
    const PhoneK80 *k = r->k;
    float nasal = 0.0f;

    if (r->next_index >= 0 && r->out_ms > 0.0f && ms_left < r->out_ms) {
        const PhoneK80 *nx = &synth_phones[r->next_index];
        int coda_plosive = is_oral_stop(nx) && r->next_coda;
        int dark_next = r->next_dark_l && id(nx) == PH_L;
        float half = locus_weight(nx, d[1], coda_plosive);
        float n1 = (float)nx->f1, n2, n3;
        locus_f23(nx, d[1], coda_plosive && (nx->flags & F_VELAR), &n2, &n3);
        if (dark_next) {
            n1 = DarkL[0];
            n2 = DarkL[1];
            n3 = DarkL[2];
        }
        if (id(nx) == PH_R) {
            n2 = PostR[1];
            n3 = PostR[2];
        }
        float w = (1.0f - ms_left / r->out_ms) * half;
        float w1 = w;
        if (!dark_next)
            w1 *= Shape.f1_out_w;
        d[0] += (n1 - d[0]) * w1;
        d[1] += (n2 - d[1]) * w;
        d[2] += (n3 - d[2]) * w;
        if ((k->flags & F_VOWEL) && nx->fnp > 0) {
            float nwin = r->out_ms;
            if (nwin > Shape.nas_ms)
                nwin = Shape.nas_ms;
            if (r->stress == UNSTRESSED && nwin > Shape.nas_unstr_ms)
                nwin = Shape.nas_unstr_ms;
            nasal = (ms_left < nwin) ? (1.0f - ms_left / nwin) : 0.0f;
            if (r->prev_index >= 0 && synth_phones[r->prev_index].fnp > 0)
                nasal *= Shape.nas_after_n;
        }
    }
    if ((k->flags & F_VOWEL) && r->prev_index >= 0 &&
        synth_phones[r->prev_index].fnp > 0) {
        float in_ms = Shape.nas_in_ms;
        if (in_ms > r->seg_ms * Shape.nas_in_frac)
            in_ms = r->seg_ms * Shape.nas_in_frac;
        if (in_ms < Shape.nas_in_min_ms)
            in_ms = Shape.nas_in_min_ms;
        if (ms_in < in_ms) {
            float prog_n = Shape.nas_in_amount * (1.0f - ms_in / in_ms);
            if (prog_n > nasal)
                nasal = prog_n;
        }
    }
    if (((k->flags & F_VOWEL) || r->release_in) && r->prev_index >= 0 &&
        !(synth_phones[r->prev_index].flags & (F_VOWEL | F_SHAPELESS)) &&
        synth_phones[r->prev_index].f2 > 0) {
        const PhoneK80 *pv = &synth_phones[r->prev_index];
        float cv_ms = Shape.cv_ms;
        float cv_w = locus_weight(pv, d[1], 0);
        if (id(pv) == PH_R) {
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
        if (burst + t.asp_ms > r->seg_ms) {
            float sc = r->seg_ms / (burst + t.asp_ms);
            burst *= sc;
            t.asp_ms *= sc;
        }
        float closure = r->seg_ms - burst - t.asp_ms;
        t.holds_f1 = ms_in < closure;
        t.f1_snap =
            t.holds_f1 && is_oral_stop(r->k) && !(r->k->flags & F_VOICED);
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

static void set_tract(struct synth *S, const SegRun *r, const PhoneK80 *sh,
                      const float d[3], const float b[3], int f1_snap,
                      float nasal, float asp_s, float ms_in,
                      const PhoneK80 *noise_shape)
{
    float hs = r->ts[2];
    float tgt_F[6] = {d[0] * r->ts[0], d[1] * r->ts[1],
                      d[2] * r->ts[2], S->v.f4 * hs,
                      S->v.f5 * hs,    f6_in_band((float)r->k->f6 * hs)};
    for (int n = 1; n < 6; n++)
        if (tgt_F[n] < tgt_F[n - 1] + Shape.min_gap)
            tgt_F[n] = tgt_F[n - 1] + Shape.min_gap;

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

    float F[6], BW[6];
    for (int n = 0; n < 6; n++) {
        float s = n == 0 && f1_snap ? 1.0f : r->speed;
        S->curr_F[n] += (tgt_F[n] - S->curr_F[n]) * s;
        S->curr_BW[n] += (tgt_BW[n] - S->curr_BW[n]) * s;
        F[n] = S->curr_F[n];
        BW[n] = S->curr_BW[n];
    }

    for (int n = 0; n < 6; n++) {
        setup_resonator(&S->rcas[n], F[n], BW[n]);
        float pbw = S->v.bpar[n];
        if (n == 2 && (noise_shape->flags & F_VELAR) &&
            is_oral_stop(noise_shape))
            pbw = synth_allo.bw3_k;
        setup_resonator(&S->rpar[n], F[n], pbw);
        S->rpar[n].a *= par_ref_lut_lookup(S->par_ref_lut, n, F[n]);
    }

    if (r->k->fnp > 0 && r->k->fnz > 0 && r->k->fnp != r->k->fnz) {
        setup_resonator(&S->rnp, (float)r->k->fnp * r->ts[0], S->v.bnp);
        setup_antiresonator(&S->rnz, (float)r->k->fnz * r->ts[0], S->v.bnz);
    } else if (nasal > 0.0f) {
        float fnz = Shape.nasal_fnp +
                    nasal * (0.5f * (d[0] + Shape.nasal_fnp) - Shape.nasal_fnp);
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
    for (int n = 0; n < 3; n++)
        s[n] = v1 && v2 ? a[n] + (b[n] - a[n]) * u : (v1 ? a[n] : b[n]);
    return 1;
}

static int substrate_scope(const PhoneK80 *k)
{
    switch (id(k)) {
    case PH_P:
    case PH_B:
    case PH_M:
    case PH_F:
    case PH_V:
    case PH_T:
    case PH_D:
    case PH_N:
    case PH_S:
    case PH_Z:
    case PH_TH:
    case PH_DH:
    case DX:
        return 1;
    }
    return 0;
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
        t.f[0] += Shape.nasal_f1 * t.nasal;
    }
    apply_stop_target(&stop, t.f, &t.shape);
    t.f1_snap = stop.f1_snap;
    t.asp_ms = stop.asp_ms;
    return t;
}

static void frame_shape(struct synth *S, SegRun *r, const SegRun *release)
{
    TractTarget t = tract_target(r);
    if (release && release->asp_ms > 0.0f &&
        release->done * 1000.0f / SYNTH_SR >= release->seg_ms - release->asp_ms)
        t.bw[0] = synth_allo.b1_h;
    set_tract(S, r, t.shape, t.f, t.bw, t.f1_snap, t.nasal, t.asp_ms, t.ms_in,
              release ? release->k : r->k);
}

static void segment_sources(struct synth *S, SegRun *r)
{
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

    r->AH_end = dB2lin((uint8_t)ah_db) +
                r->voiced_only * r->breath * r->AV_end * Level.breath_ah;
    r->AF_beg = !af_db                                  ? 0.0f
                : (r->is_plos && af_db > S->prev_af_db) ? r->AF_end
                                                        : S->prev_AF;
    r->AH_beg = (r->AH_end <= 0.0f)       ? 0.0f
                : (ah_db > S->prev_ah_db) ? r->AH_end
                                          : S->prev_AH;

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
    } else if (r->k->flags & F_VELAR) {
        a2f = velar_nonfront(r->next_index) ? 60 : 0;
        if (a4f > Level.vel_a4)
            a4f = Level.vel_a4;
        if (a5f > 0)
            a5f = 0;
    }
    if (r->c.tr_affric) {
        a3f = synth_phones[PH_SH].a3f;
        a4f = synth_phones[PH_SH].a4f;
        a5f = synth_phones[PH_SH].a5f;
    }
    float A1 = dB2lin(r->k->a1), A2 = dB2lin(a2f), A3 = dB2lin(a3f);
    float A4 = dB2lin(a4f), A5 = dB2lin(a5f), A6 = dB2lin(a6f);

    float AB = dB2lin(r->k->ab);
    S->pA[0] = PARALLEL_MASTER * SYNTH_PAR_AMP[0] * A1;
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
        r->out_fade = (r->k->flags & F_FRICVL) ? synth_timing.fade_fric
                      : (synth_phones[r->next_index].flags & F_VOICED)
                          ? synth_timing.fade_vd
                          : synth_allo.fade_into_t;
    else if (r->next_voiceless)
        r->out_fade = synth_timing.fade_vl;
    else if (r->next_index == DX)
        r->out_fade = synth_timing.fade_dx;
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
    S->f0_stage += (target - S->f0_stage) * F0_SMOOTH_K;
    S->f0_smooth += (S->f0_stage - S->f0_smooth) * F0_SMOOTH_K;
    return S->f0_smooth;
}

/* Hold shape and shimmer per glottal cycle; keep the amplitude envelope
 * sample-continuous. */
static void source_cycle(struct synth *S, const SegRun *r)
{

    S->source_oq = r->open_quotient;
    S->tilt.b = r->tilt_pole;
    S->tilt.a = 1.0f - r->tilt_pole;
    S->tilt.c = 0.0f;
    S->shimmer_gain = powf(10.0f, S->v.shimmer * gauss(&S->prng) / 20.0f);
    S->jit = 1.0f + 0.01f * S->v.jitter * gauss(&S->prng);
}

static float advance_source(struct synth *S, float f0, const SegRun *r)
{
    if (r->AV_end <= 0.0f) {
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

static void render_frame_samples(struct synth *S, SegRun *r)
{
    for (int i = 0; i < r->todo; i++) {
        float prog = (float)(r->done + i) / (float)r->total_dur;
        float ms_in = (float)(r->done + i) * 1000.0f / SYNTH_SR;
        float g_v, g_f, g_h;
        source_gates(ms_in, r->seg_ms, r->is_plos, r->is_affric, r->burst_ms,
                     (r->k->flags & F_VOICED) != 0 || r->c.deasp, r->asp_ms,

                     r->voice_start == 0 &&
                         (!S->sounding || S->prev_AV <= 0.0f || S->prev_stop ||
                          r->is_dx || r->k->v_db == 0),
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
        if (is_alveolar_stop(r->k) && !r->is_affric)
            g_f *= synth_allo.gf_t;
        if (r->is_dx && ms_in < synth_timing.dx_onset) {
            float u = ms_in / synth_timing.dx_onset;
            g_v *= 0.5f - 0.5f * cosf(SYNTH_PI * u);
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
        float AV = r->AV_beg + (r->AV_end - r->AV_beg) * avr;
        float AF = r->AF_beg + (r->AF_end - r->AF_beg) * avr;
        float AH = r->AH_beg + (r->AH_end - r->AH_beg) * avr;
        if (!r->is_plos && r->k->af_db > 0) {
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

        float flutter = S->flutter;

        float f0_env = r->pr->f0a + (r->pr->f0b - r->pr->f0a) * prog;
        float accent = prog >= (r->phrase_final ? 0.0f : synth_timing.imp_onset)
                           ? r->pr->imp
                           : 0.0f;
        float ms_left =
            (float)(r->total_dur - r->done - i) * 1000.0f / SYNTH_SR;
        float pert = 0.0f;
        if (ms_in < synth_pros.pert_ms)
            pert += r->pr->ph * (1.0f - ms_in / synth_pros.pert_ms);
        if (ms_left < synth_pros.pert_ms)
            pert += r->pr->pt * (1.0f - ms_left / synth_pros.pert_ms);

        float f0 = (smooth_f0(S, f0_env + accent) + pert) * (1.0f + flutter);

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
        float pulse = run_resonator(&S->tilt, live * gmix);
        float glot_cas = pulse;

        float asp = 0.0f, fric = 0.0f;
        if (env > 0.001f) {
            float raw = noise_raw(&S->ng);
            float w = noise_filtered(&S->ng, raw);
            float n = noise_am_mod(w, phase, noise_voicing);
            S->asp_lp = (1.0f - S->asp_pole) * n + S->asp_pole * S->asp_lp;
            asp = AH * g_h * S->gh_lin * S->asp_cal * S->asp_lp;
            float fn = n;
            if (is_alveolar_stop(r->k))
                fn = noise_am_mod(noise_alv(&S->ng, raw), phase, noise_voicing);
            else if ((r->k->flags & F_VELAR) && is_oral_stop(r->k))
                fn = noise_am_mod(noise_vel(&S->ng, raw), phase, noise_voicing);
            fric = AF * g_f * S->gf_lin * S->noise_cal * fn;
        }

        float xc = glot_cas + asp;
        int burst_on = (g_f > 0.02f && r->prev_gf <= 0.02f);
        r->prev_gf = g_f;
        xc = run_resonator(&S->rnp, xc);
        xc = run_antiresonator(&S->rnz, xc);
        for (int n = 0; n < S->ncas; n++)
            xc = run_resonator(&S->rcas[n], xc);
        float yc = xc;

        float par_src = pulse + asp;
        if (is_oral_stop(r->k) && burst_on) {
            S->rpar[0].y1 = S->rpar[0].y2 = 0.0f;
            S->prev_par = par_src;
            r->par_sync = 0;
        } else if (r->par_sync) {
            S->prev_par = par_src;
            r->par_sync = 0;
        }
        float xp;
        if (is_oral_stop(r->k) || r->is_dx) {
            xp = fric;
            S->prev_par = par_src;
        } else {
            xp = fric + par_src - S->prev_par;
            S->prev_par = par_src;
        }
        float pscale = (!is_oral_stop(r->k) || g_f > 0.02f) ? 1.0f : 0.0f;
        float yp =
            S->ab_gain * xp + S->pA[0] * run_resonator(&S->rpar[0], par_src);
        for (int m = 1; m < 6; m++) {
            float rin = (!is_oral_stop(r->k) || g_f > 0.02f) ? xp : 0.0f;
            float yk = run_resonator(&S->rpar[m], rin);
            if (pscale > 0.0f)
                yp += pscale * S->pA[m] * yk;
        }

        float y = yc + yp;

        emit(S, y * S->master);
    }
}

static int phoneme_setup(struct synth *S, SegRun *r, const SegPros *pr,
                         int stress)
{
    r->pr = pr;
    r->stress = stress;
    float shorten = (100.0f - (float)S->v.throat) / Tract.step;
    r->ts[0] = 1.0f + shorten * Tract.f1;
    r->ts[1] = 1.0f + shorten * Tract.f2;
    r->ts[2] = 1.0f + shorten * Tract.f3;
    r->ts[0] *= S->v.formant_scale[0];
    r->ts[1] *= S->v.formant_scale[1];

    seed_curr_formants(S, r);

    if (r->k->flags & F_PAUSE) {
        if (r->pr->dur > 0.5f) {
            S->prev_AF = S->prev_AH = S->prev_AV = S->prev_par = 0.0f;
            S->prev_af_db = S->prev_ah_db = 0;
            S->master = ((float)S->v.mouth / 100.0f) * SYNTH_OUT_SCALE;
            render_silence(S, synth_pause_ms(&S->v, r->pr));
            S->sounding = 0;
            S->prev_stop = 0;
            S->curr_F[0] = 0.0f;

            S->f0_smooth = 0.0f;
            S->phase = 0.0f;
            S->source_active = 0;
        }
        return 0;
    }

    if (!synth_seg_timing(&S->v, r))
        return 0;

    r->render_dur = r->total_dur;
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

    r->voiced_only =
        ((r->k->flags & F_VOICED) && !(r->k->flags & F_PLOSIVE)) ? 1.0f : 0.0f;
    r->breath = breath_amount(S->v.breath, r->voiced_only != 0.0f);
    Resonator target_tilt = {0};
    setup_tilt(&target_tilt,
               S->v.tilt + Breath.tl_span * r->breath - r->pr->avd * 0.5f);
    r->tilt_pole = target_tilt.b;

    r->open_quotient = S->v.oq * 0.01f;
    if (r->stress == PRIMARY)
        r->open_quotient *= synth_timing.oq_primary;
    r->open_quotient += Breath.oq_span * r->breath;
    if (r->open_quotient > Breath.oq_max)
        r->open_quotient = Breath.oq_max;
    if (r->open_quotient < synth_timing.oq_min)
        r->open_quotient = synth_timing.oq_min;
    r->sampled_oq = 0.0f;
    r->tau_ms = r->is_plos                ? synth_timing.tau_plos
                : id(r->k) == PH_R        ? synth_timing.tau_r
                : (r->k->fnp > 0)         ? synth_timing.tau_nasal
                : (r->k->flags & F_VOWEL) ? synth_timing.tau_vowel
                                          : synth_timing.tau_cons;
    if (r->tau_ms > r->seg_ms * synth_timing.tau_frac)
        r->tau_ms = r->seg_ms * synth_timing.tau_frac;
    float reach = r->seg_ms - synth_timing.settle * r->tau_ms;
    r->out_ms = 0.0f;
    if (r->next_index >= 0 &&
        seg_rank(r->k) <= seg_rank(&synth_phones[r->next_index])) {
        float want = synth_pros.co_ms;
        if ((r->k->flags & F_VOWEL) &&
            is_liquid_glide(&synth_phones[r->next_index]))
            want = r->seg_ms * synth_timing.out_liquid;
        else if ((r->k->flags & F_VOWEL) &&
                 (synth_phones[r->next_index].flags & F_PLOSIVE)) {
            want = r->seg_ms * synth_timing.out_plos;
            if (!r->next_coda && is_alveolar_stop(&synth_phones[r->next_index]))
                want = synth_timing.out_alv;
            else if (r->next_coda &&
                     (synth_phones[r->next_index].flags & F_STOPVL) &&
                     ((synth_phones[r->next_index].flags & F_VELAR) ||
                      is_labial(&synth_phones[r->next_index])))
                want = synth_allo.velar_bend;
        }
        r->out_ms = (want < reach) ? want : (reach > 0.0f ? reach : 0.0f);
    }

    r->speed =
        1.0f - expf(-(float)SYNTH_FRAME * 1000.0f / SYNTH_SR / r->tau_ms);
    r->done = 0;
    r->prev_gf = 0.0f;
    r->is_dx = id(r->k) == DX;
    r->par_sync = r->is_plos || r->is_dx || S->prev_stop || r->k->v_db == 0;
    return 1;
}

static void render_phoneme(struct synth *S, SegRun *r, const SegPros *pr,
                           int stress, SegRun *release)
{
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
    S->prev_stop =
        !local_source || (is_oral_stop(r->k) && !(r->k->flags & F_VOICED));
    if (r->release_next)
        *release = *r;
}

void synth_default_voice(struct voice *v)
{
    v->formant_scale[0] = v->formant_scale[1] = 1.0f;
    v->pitch = 200;

    v->speed = 104;
    v->throat = 85;
    v->mouth = 100;
    v->flutter = 25.0f;
    v->jitter = 0.25f;
    v->shimmer = 0.1f;
    v->tilt = 15.0f;
    v->oq = 75.0f;

    v->breath = 0.20f;
    v->bwscale = 2.0f;
    for (int i = 0; i < 6; i++)
        v->bpar[i] = SYNTH_BPAR[i];
    v->bnp = v->bnz = 100.0f;
    v->f4 = (float)DEF_F4;
    v->f5 = (float)DEF_F5;
    v->declination = 18.0f;
    v->gv = 60.0f;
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
    memset(S->par_ref_lut, 0, sizeof S->par_ref_lut);
    float hs = 1.0f + ((100.0f - (float)S->v.throat) / Tract.step) * Tract.f3;
    int f6_in_band_at_init = 0;
    for (int ph = 0; ph < ROWS; ph++)
        if (synth_phones[ph].f6 &&
            (float)synth_phones[ph].f6 * hs < SYNTH_FMAX) {
            f6_in_band_at_init = 1;
            break;
        }
    for (int n = 0; n < 6; n++) {
        for (int i = 0; i < SYNTH_PAR_REF_LUT_N; i++) {
            float F = (float)i * SYNTH_FMAX / (float)(SYNTH_PAR_REF_LUT_N - 1);
            S->par_ref_lut[n][i] =
                n == 5 && f6_in_band_at_init && F < SYNTH_FMAX &&
                        F < SYNTH_RATE_REF * 0.49f
                    ? par_ref_for_sr(F, S->v.bpar[n], SYNTH_RATE_REF) *
                          res_rate_gain(F, S->v.bpar[n])
                    : par_ref_10k(F, S->v.bpar[n]);
        }
    }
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
