#include "synth_internal.h"
#include <math.h>
#include <limits.h>
#include <string.h>

/* Only narrowband spectra use fixed tilt and bandwidth multipliers. The
 * current wideband model follows the moving formants instead. */
#if SYNTH_SAMPLE_RATE < 14000
#define NARROWBAND_SPECTRUM(lift, b5, b6, width)                               \
    .lift_half_db = (lift), .b5_pct = (b5), .b6_pct = (b6),                    \
    .width_pct = (width),
#else
#define NARROWBAND_SPECTRUM(lift, b5, b6, width)
#endif

/* Frequency and bandwidth groups are in formant order. Omitted gesture
 * amounts are zero. A nasal's pole and zero travel with its constriction. */
// clang-format off
const PhoneK80 synth_phones[ROWS] = {
    [PH_IY] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 155, .mindur = 55, .v_db = 58, .af_db = 0, .ah_db = 0,
        .f1 = 343, 2323, 3001, .f6 = DEF_F6,
        .b1 = 45, 200, 400, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 321, 2380, 3001, .eb1 = 60, 200, 400,
        .lateral_pct = 100,
        NARROWBAND_SPECTRUM(0, 100, 100, 80)
    },
    [PH_IH] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 135, .mindur = 40, .v_db = 57, .af_db = 0, .ah_db = 0,
        .f1 = 429, 2034, 2687, .f6 = DEF_F6,
        .b1 = 50, 100, 140, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 504, 1808, 2718, .eb1 = 50, 100, 140,
        NARROWBAND_SPECTRUM(0, 100, 100, 80)
    },
    [PH_EH] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 150, .mindur = 70, .v_db = 57, .af_db = 0, .ah_db = 0,
        .f1 = 619, .f2 = 1777,
        .f3 = 2604, .f6 = DEF_F6,
        .b1 = 60, 90, 200, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 688, 1642, 2635, .eb1 = 60, 90, 200,
        NARROWBAND_SPECTRUM(-3, 100, 100, 100)
    },
    [PH_AE] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 230, .mindur = 80, .v_db = 59, .af_db = 0, .ah_db = 0,
        .f1 = 576, .f2 = 2011,
        .f3 = 2595, .f6 = DEF_F6,
        .b1 = 70, 150, 320, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 620, 1890, 2638, .eb1 = 70, 100, 320,
        .open_f1_hz = 110, .retract_f2_hz = 150,
        NARROWBAND_SPECTRUM(-7, 165, 140, 135)
    },
    [PH_AA] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 240, .mindur = 100, .v_db = 59, .af_db = 0, .ah_db = 0,
        .f1 = 756, 1309, 2535, .f6 = DEF_F6,
        .b1 = 130, 70, 160, DEF_B4, DEF_B5, DEF_B6,
    },
    [PH_AO] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 240, .mindur = 100, .v_db = 59, .af_db = 0, .ah_db = 0,
        .f1 = 656, 1023, 2521, .f6 = DEF_F6,
        .b1 = 90, 100, 80, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 689, 1075, 2551, .eb1 = 90, 100, 80,
    },
    [PH_UH] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 160, .mindur = 60, .v_db = 57, .af_db = 0, .ah_db = 0,
        .f1 = 469, 1123, 2435, .f6 = DEF_F6,
        .b1 = 80, 100, 80, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 521, 1204, 2476, .eb1 = 80, 100, 80,
        NARROWBAND_SPECTRUM(3, 100, 100, 70)
    },
    [PH_UW] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 210, .mindur = 70, .v_db = 57, .af_db = 0, .ah_db = 0,
        .f1 = 380, 992, 2355, .f6 = DEF_F6,
        .b1 = 65, 110, 140, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 347, 714, 2355, .eb1 = 65, 110, 140,
        .lateral_pct = 60,
        NARROWBAND_SPECTRUM(0, 100, 100, 70)
    },
    [PH_AH] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 140, .mindur = 60, .v_db = 57, .af_db = 0, .ah_db = 0,
        .f1 = 621, 1181, 2548, .f6 = DEF_F6,
        .b1 = 80, 50, 140, DEF_B4, DEF_B5, DEF_B6,
        .reduce_pct = 85,
        NARROWBAND_SPECTRUM(3, 100, 100, 80)
    },
    [PH_ER] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 180, .mindur = 80, .v_db = 58, .af_db = 0, .ah_db = 0,
        .f1 = 475, 1379, 1711, .f6 = DEF_F6,
        .b1 = 100, 60, 110, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 424, 1423, 1711, .eb1 = 100, 60, 110,
        NARROWBAND_SPECTRUM(3, 100, 100, 70)
    },
    [PH_EY] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 190, .mindur = 100, .v_db = 58, .af_db = 0, .ah_db = 0,
        .f1 = 476, 2090, 2692, .f6 = DEF_F6,
        .b1 = 70, 100, 200, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 327, 2454, 2777, .eb1 = 55, 100, 200,
        .lateral_pct = 60,
        NARROWBAND_SPECTRUM(-7, 100, 100, 100)
    },
    [PH_AY] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 250, .mindur = 150, .v_db = 59, .af_db = 0, .ah_db = 0,
        .f1 = 660, 1200, 2550, .f6 = DEF_F6,
        .b1 = 100, 70, 200, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 400, 1880, 2500, .eb1 = 70, 100, 200,
    },
    [PH_OY] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 280, .mindur = 150, .v_db = 58, .af_db = 0, .ah_db = 0,
        .f1 = 550, 960, 2400, .f6 = DEF_F6,
        .b1 = 80, 50, 130, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 360, 1820, 2450, .eb1 = 60, 50, 160,
    },
    [PH_AW] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 260, .mindur = 100, .v_db = 59, .af_db = 0, .ah_db = 0,
        .f1 = 640, 1230, 2550, .f6 = DEF_F6,
        .b1 = 80, 70, 140, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 420, 940, 2350, .eb1 = 80, 70, 80,
    },
    [PH_OW] = {.flags = F_VOWEL | F_VOICED, .place = P_NONE,
        .inhdur = 220, .mindur = 80, .v_db = 58, .af_db = 0, .ah_db = 0,
        .f1 = 498, 910, 2459, .f6 = DEF_F6,
        .b1 = 80, 70, 70, DEF_B4, DEF_B5, DEF_B6,
        .e1 = 415, 745, 2459, .eb1 = 80, 70, 70,
    },
    [PH_W] = {.flags = F_VOICED | F_GLIDE, .place = P_LABIAL,
        .inhdur = 80, .mindur = 60, .v_db = 47, .af_db = 0, .ah_db = 0,
        .f1 = 290, 610, 2150, .f6 = DEF_F6,
        .b1 = 50, 80, 60, DEF_B4, DEF_B5, DEF_B6,
    },
    [PH_Y] = {.flags = F_VOICED | F_GLIDE, .place = P_PALATAL,
        .inhdur = 80, .mindur = 40, .v_db = 47, .af_db = 0, .ah_db = 0,
        .f1 = 260, 2070, 3020, .f6 = DEF_F6,
        .b1 = 40, 250, 500, DEF_B4, DEF_B5, DEF_B6,
    },
    [PH_L] = {.flags = F_VOICED | F_LATERAL, .place = P_ALVEOLAR,
        .inhdur = 80, .mindur = 40, .v_db = 47, .af_db = 0, .ah_db = 0,
        .f1 = 310, 1050, 2880, .f6 = DEF_F6,
        .b1 = 50, 100, 280, DEF_B4, DEF_B5, DEF_B6,
    },
    [PH_R] = {.flags = F_VOICED | F_RHOTIC, .place = P_ALVEOLAR,
        .inhdur = 80, .mindur = 30, .v_db = 47, .af_db = 0, .ah_db = 0,
        .f1 = 310, 1060, 1380, .f6 = DEF_F6,
        .b1 = 70, 100, 120, DEF_B4, DEF_B5, DEF_B6,
    },
    [PH_M] = {.flags = F_VOICED, .place = P_LABIAL,
        .inhdur = 70, .mindur = 60, .v_db = 53, .af_db = 0, .ah_db = 0,
        .f1 = 480, 1270, 2130, .f6 = DEF_F6,
        .b1 = 40, 200, 200, DEF_B4, DEF_B5, DEF_B6,
        .fnp = 270, .fnz = 410,
    },
    [PH_N] = {.flags = F_VOICED, .place = P_ALVEOLAR,
        .inhdur = 60, .mindur = 50, .v_db = 52, .af_db = 0, .ah_db = 0,
        .f1 = 480, 1340, 2470, .f6 = DEF_F6,
        .b1 = 40, 300, 300, DEF_B4, DEF_B5, DEF_B6,
        .fnp = 270, .fnz = DEF_FNZ_TAIL,
    },
    [PH_NG] = {.flags = F_VOICED, .place = P_VELAR,
        .inhdur = 95, .mindur = 60, .v_db = 52, .af_db = 0, .ah_db = 0,
        .f1 = 350, 1700, 2400, .f6 = DEF_F6,
        .b1 = 40, 300, 300, DEF_B4, DEF_B5, DEF_B6,
        .fnp = 270, .fnz = 550,
    },
    [PH_F] = {.flags = F_FRICATIVE, .place = P_LABIAL,
        .inhdur = 100, .mindur = 80, .v_db = 0, .af_db = 57, .ah_db = 0,
        .f1 = 340, 1100, 2080, .f6 = DEF_F6,
        .b1 = 200, 120, 150, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 0, 0, 0, 0, 57,
    },
    [PH_TH] = {.flags = F_FRICATIVE, .place = P_DENTAL,
        .inhdur = 90, .mindur = 60, .v_db = 0, .af_db = 65, .ah_db = 0,
        .f1 = 320, 1290, 2540, .f6 = DEF_SIB_F6,
        .b1 = 200, 90, 200, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 0, 0, 0, 28, 48,
    },
    [PH_S] = {.flags = F_FRICATIVE, .place = P_ALVEOLAR,
        .inhdur = 95, .mindur = 60, .v_db = 0, .af_db = 60, .ah_db = 0,
        .f1 = 320, 1390, 2530, .f6 = DEF_SIB_F6,
        .b1 = 200, 80, 200, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 0, 0, 0, 52, 0,
    },
    [PH_SH] = {.flags = F_FRICATIVE, .place = P_PALATAL,
        .inhdur = 105, .mindur = 80, .v_db = 0, .af_db = 55, .ah_db = 0,
        .f1 = 300, 1840, 2750, .f6 = DEF_SIB_F6,
        .b1 = 200, 100, 300, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, PALATAL_A3, PALATAL_A4, PALATAL_A5, 46, 0,
    },
    [PH_HH] = {.flags = F_SHAPELESS, .place = P_GLOTTAL,
        .inhdur = 80, .mindur = 20, .v_db = 0, .af_db = 0, .ah_db = 55,
        .f1 = 300, 1500, 2500, .f6 = DEF_F6,
        .b1 = 200, 200, 200, DEF_B4, DEF_B5, DEF_B6,
    },
    [PH_V] = {.flags = F_VOICED | F_FRICATIVE, .place = P_LABIAL,
        .inhdur = 60, .mindur = 40, .v_db = 47, .af_db = 50, .ah_db = 0,
        .f1 = 220, 1100, 2080, .f6 = DEF_F6,
        .b1 = 60, 90, 120, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 0, 0, 0, 0, 57,
    },
    [PH_DH] = {.flags = F_VOICED | F_FRICATIVE, .place = P_DENTAL,
        .inhdur = 50, .mindur = 30, .v_db = 47, .af_db = 50, .ah_db = 0,
        .f1 = 270, 1290, 2540, .f6 = DEF_SIB_F6,
        .b1 = 60, 80, 170, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 0, 0, 0, 28, 48,
    },
    [PH_Z] = {.flags = F_VOICED | F_FRICATIVE, .place = P_ALVEOLAR,
        .inhdur = 75, .mindur = 40, .v_db = 47, .af_db = 50, .ah_db = 0,
        .f1 = 240, 1390, 2530, .f6 = DEF_SIB_F6,
        .b1 = 70, 60, 180, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 0, 0, 0, 52, 0,
    },
    [PH_ZH] = {.flags = F_VOICED | F_FRICATIVE, .place = P_PALATAL,
        .inhdur = 70, .mindur = 40, .v_db = 47, .af_db = 50, .ah_db = 0,
        .f1 = 300, 1840, 2750, .f6 = DEF_SIB_F6,
        .b1 = 70, 60, 180, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 57, 48, 48, 46, 0,
    },
    [PH_P] = {.flags = F_PLOSIVE, .place = P_LABIAL,
        .inhdur = 90, .mindur = 50, .v_db = 0, .af_db = 60, .ah_db = 55,
        .f1 = 400, 1100, 2150, .f6 = DEF_F6,
        .b1 = 300, 150, 220, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 0, 0, 0, 0, 63,
    },
    [PH_T] = {.flags = F_PLOSIVE, .place = P_ALVEOLAR,
        .inhdur = 75, .mindur = 50, .v_db = 0, .af_db = 60, .ah_db = 55,
        .f1 = 400, 1600, 2600, .f6 = DEF_SIB_F6,
        .b1 = 300, 120, 250, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 30, 45, 57, 63, 0,
    },
    [PH_K] = {.flags = F_PLOSIVE, .place = P_VELAR,
        .inhdur = 80, .mindur = 60, .v_db = 0, .af_db = 60, .ah_db = 55,
        .f1 = 300, 1990, 2850, .f6 = DEF_SIB_F6,
        .b1 = 250, 160, 330, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 53, 43, 45, 45, 0,
    },
    [PH_B] = {.flags = F_PLOSIVE | F_VOICED, .place = P_LABIAL,
        .inhdur = 85, .mindur = 60, .v_db = 45, .af_db = 60, .ah_db = 0,
        .f1 = 200, 1100, 2150, .f6 = DEF_F6,
        .b1 = 60, 110, 130, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 0, 0, 0, 0, 63,
    },
    [PH_D] = {.flags = F_PLOSIVE | F_VOICED, .place = P_ALVEOLAR,
        .inhdur = 75, .mindur = 50, .v_db = 45, .af_db = 60, .ah_db = 10,
        .f1 = 200, 1600, 2600, .f6 = DEF_SIB_F6,
        .b1 = 60, 100, 170, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 47, 60, 62, 60, 0,
    },
    [PH_G] = {.flags = F_PLOSIVE | F_VOICED, .place = P_VELAR,
        .inhdur = 80, .mindur = 60, .v_db = 45, .af_db = 60, .ah_db = 0,
        .f1 = 200, 1990, 2850, .f6 = DEF_SIB_F6,
        .b1 = 60, 150, 280, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 53, 43, 45, 45, 0,
    },
    [PH_CH] = {.flags = F_AFFRIC | F_PLOSIVE, .place = P_PALATAL,
        .inhdur = 70, .mindur = 50, .v_db = 0, .af_db = 60, .ah_db = 0,
        .f1 = 350, 1800, 2820, .f6 = DEF_SIB_F6,
        .b1 = 200, 90, 300, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 44, 60, 53, 53, 0,
    },
    [PH_JH] = {.flags = F_AFFRIC | F_PLOSIVE | F_VOICED, .place = P_PALATAL,
        .inhdur = 70, .mindur = 50, .v_db = 47, .af_db = 50, .ah_db = 0,
        .f1 = 260, 1800, 2820, .f6 = DEF_SIB_F6,
        .b1 = 60, 80, 270, DEF_B4, DEF_B5, DEF_B6,
        .a1 = 0, 0, 44, 60, 53, 53, 0,
    },
    [DX] = {.flags = F_VOICED | F_TAP, .place = P_ALVEOLAR,
        .inhdur = 30, .mindur = 20, .v_db = 45, .af_db = 0, .ah_db = 0,
        .f1 = 350, 1600, 2600, .f6 = DEF_F6,
        .b1 = 60, 100, 170, DEF_B4, DEF_B5, DEF_B6,
    },
    [PH_SIL] = {.flags = F_PAUSE, .place = P_NONE,
        .inhdur = 200, .mindur = 200, .v_db = 0, .af_db = 0, .ah_db = 0,
    },
};
// clang-format on
#undef NARROWBAND_SPECTRUM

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
    .smooth_ms = 20.0f,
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
    .kh_voice_span = 0.40f,
    .kh_voice_level = 0.55f,
    .ramp_ms = 5,
    .ramp_rate = 0.2f,
    .af_rise_frac = 0.55f,
    .tau_plos = 8,
    .tau_r = 10,
    .tau_nasal = 10,
    .tau_vowel = 10,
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
    int is_velar = is_velar_stop(k);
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
    else if (is_alveolar_stop(k))
        *burst =
            (k->flags & F_VOICED) ? synth_allo.burst_d : synth_allo.burst_t;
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
    int j = d < 0 ? u->anchor_prev[i] : u->anchor_next[i];
    if (j < 0 || j >= u->n)
        return -1;
    return (synth_phones[u->ix[j]].flags & F_VOWEL) ? j : -1;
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

/* English allophony selects inventory rows here, before acoustic planning. */
static int recode(const struct utt *u, int i)
{
    int row = u->ix[i], nx = seg_neighbour(u, i, +1);
    if (nx < 0)
        return row;
    const PhoneK80 *k = &synth_phones[row], *next = &synth_phones[u->ix[nx]];
    int voiced = k->flags & F_VOICED;
    if (is_fricative_at(k, P_ALVEOLAR)) {
        if (next->place == P_PALATAL)
            return voiced ? PH_ZH : PH_SH;
        if (voiced && !u->ws[nx] && !(next->flags & (F_VOICED | F_VOWEL)))
            return PH_S;
    }
    if (is_alveolar_stop(k) && next->place == P_PALATAL &&
        (next->flags & F_GLIDE))
        return voiced ? PH_JH : PH_CH;
    return row;
}

static void stop_context(const struct utt *u, int i, int row, Stop *c)
{
    const PhoneK80 *k = &synth_phones[row];
    int pv = seg_neighbour(u, i, -1), nx = seg_neighbour(u, i, +1);
    const PhoneK80 *prev = pv >= 0 ? &synth_phones[u->ix[pv]] : NULL;
    const PhoneK80 *next = nx >= 0 ? &synth_phones[u->ix[nx]] : NULL;
    c->deasp = is_voiceless_stop(k) && prev && !u->ws[i] &&
               is_fricative_at(prev, P_ALVEOLAR) && !(prev->flags & F_VOICED);
    c->unreleased = coda_unreleased_at(u, i) || (is_alveolar_stop(k) && next &&
                                                 is_nasal_at(next, P_ALVEOLAR));
    c->tr_affric = !c->unreleased && !c->deasp && is_alveolar_stop(k) && next &&
                   (next->flags & F_RHOTIC) && !u->ws[nx];
    int final_rhyme = vowel_in_phrase(u, i, +1) < 0;
    int before_c = next && !(next->flags & F_VOWEL) &&
                   (!is_liquid_glide(next) || u->ws[nx]);
    c->coda = is_oral_stop(k) && (final_rhyme || before_c);
    c->mid = c->coda && !final_rhyme;
    c->cluster_p = !c->unreleased && c->coda && nx >= 0 && is_labial(k) &&
                   (seg_flags(u, nx) & F_PLOSIVE);
    c->coda_kh = !c->unreleased && c->coda && !c->mid && !c->cluster_p &&
                 is_velar_stop(k) && !(k->flags & F_VOICED);
    c->coda_th = !c->unreleased && c->coda && !c->mid && !c->cluster_p &&
                 is_alveolar_stop(k) && !(k->flags & F_VOICED);
}

/* Klatt (1979, p.290): onset release occupies the following articulation. */
static int release_follows(const struct utt *u, int i, const Stop *c)
{
    const PhoneK80 *k = &synth_phones[u->ix[i]];
    int nx = seg_neighbour(u, i, +1);
    return is_voiceless_stop(k) && !c->coda && !c->unreleased && nx >= 0 &&
           carries_release(&synth_phones[u->ix[nx]]);
}

static float postvocalic(const PhoneK80 *c)
{
    unsigned f = c->flags;
    if (f & F_VOWEL)
        return 1.20f;
    if ((f & F_VOICED) && !(f & F_PLOSIVE))
        return (f & F_FRICATIVE) ? 1.60f : c->fnp > 0 ? 0.85f : 1.0f;
    if (f & F_VOICED)
        return 1.20f;
    if (f & (F_PLOSIVE | F_FRICATIVE))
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

/* The planner and renderer must subtract exactly the same release time.
 * Give a released final P room to seal, then vent without a hard cutoff. */
static float stop_budget(const PhoneK80 *k, const Stop *c, int unstressed,
                         int final, float *burst, float *asp)
{
    stop_release(k, c, unstressed, burst, asp);
    if (final && c->coda_th && *asp > 0)
        *asp = 38.0f;
    if (final && is_labial(k) && is_voiceless_stop(k) && c->coda &&
        !c->unreleased && *asp > 0) {
        *asp = 55.0f;
        return 65.0f;
    }
    return synth_allo.clos_coda;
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
    /* A tap has its own contact time, independent of the following
     * vowel's lexical stress. synth_seg_timing still applies speech rate. */
    if (k->flags & F_TAP)
        return k->mindur;
    duration_rules(u, i, &p, &f);
    float prcnt = f.r2 * f.r3 * f.r4 * f.r5 * f.r6 * f.r7 * f.r9 * f.r10;
    float dur = f.mindur + ((float)k->inhdur - f.mindur) * prcnt;
    if (p.prev >= 0 && voiceless_plosive(seg_flags(u, p.prev)) &&
        (k->flags & F_VOICED) && p.stress > UNSTRESSED)
        dur += 25.0f;
    if (dur < 0.0f)
        dur = 0.0f;
    if (k->flags & F_PLOSIVE) {
        Stop c;
        float bms, ams;
        stop_context(u, i, p.idx, &c);
        float limit =
            stop_budget(k, &c, p.stress == UNSTRESSED, p.next < 0, &bms, &ams);
        if (c.coda && p.final_rhyme && !p.phrase_initial &&
            !(k->flags & F_VOICED) && dur > limit)
            dur = limit;
        if (!release_follows(u, i, &c))
            dur += bms + ams;
    }
    return ceilf(dur / 5.0f) * 5.0f;
}

/* Share time within a rhyme before computing accents and sample offsets.
 * Keep the stop's retained release allowance in the vowel. */
static void liquid_timing(const struct utt *u, int i, float *v, float *liquid)
{
    const PhoneK80 *k = &synth_phones[u->ix[i]];
    if (!is_liquid(k) || u->ws[i] || !(seg_flags(u, i - 1) & F_VOWEL))
        return;
    if (i + 1 < u->n && !u->ws[i + 1] && (seg_flags(u, i + 1) & F_VOWEL)) {
        /* A short intervocalic liquid still needs time to reach its target.
         */
        *liquid = fmaxf(*liquid, 65.0f);
    } else {
        float give = fminf(25.0f, fmaxf(0.0f, *liquid - 80.0f));
        *liquid -= give;
        if (k->flags & F_LATERAL)
            *v += give;
        else {
            float floor_ms = 95.0f;
            if (i >= 2 && voiceless_plosive(seg_flags(u, i - 2)))
                floor_ms += 25.0f;
            *v -= fminf(45.0f, fmaxf(0.0f, *v - floor_ms));
        }
    }
}

typedef struct {
    int end, first, last, focus;
} Phrase;

/* Pitch and duration must agree even in the two-slot measurement pass. */
static Phrase phrase_at(const struct utt *u, int start)
{
    Phrase p = {start, -1, -1, -1};
    int content = -1;
    for (; p.end < u->n && !(seg_flags(u, p.end) & F_PAUSE); ++p.end) {
        int i = p.end;
        if (!(seg_flags(u, i) & F_VOWEL))
            continue;
        if (u->st[i] == PRIMARY) {
            if (p.first < 0)
                p.first = i;
            p.last = i;
            if (u->tune[i] == TUNE_CONTENT)
                content = i;
        }
        if (u->tune[i] == TUNE_FOCUS)
            p.focus = i;
    }
    if (p.focus < 0 && content >= 0)
        p.focus = content;
    if (p.focus < 0)
        p.focus =
            p.end == u->n || u->tune[p.end] == TUNE_FALL ? p.last : p.first;
    return p;
}

/* Klatt rule 8. Leave single-accent phrases alone unless explicitly marked.
 * Cap the increment on already long final vowels. Keep the time budget
 * for any release carried into the vowel from a voiceless stop. */
static float prominence_duration(const struct utt *u, Phrase p, int i, float ms)
{
    if (p.focus < 0 || !(seg_flags(u, i) & F_VOWEL))
        return ms;
    int marked = u->tune[p.focus] == TUNE_FOCUS;
    if (p.first == p.last && !marked)
        return ms;
    if (i == p.focus)
        return ms +
               fminf(marked ? 36.0f : 20.0f, ms * (marked ? 0.25f : 0.14f));
    if (u->st[i] != PRIMARY)
        return ms;
    float floor_ms = (float)synth_phones[u->ix[i]].mindur;
    if (i > 0 && voiceless_plosive(seg_flags(u, i - 1)))
        floor_ms += 25.0f;
    return ms - fmaxf(0.0f, ms - floor_ms) * 0.20f;
}

static float edge_pitch(const struct utt *u, int i, int direction, float base)
{
    int j = seg_neighbour(u, i, direction);
    unsigned flags = seg_flags(u, j);
    if (j < 0 || (flags & F_VOWEL))
        return 0;
    float scale = (flags & F_VOICED) ? synth_pros.pert_vd : synth_pros.pert_vl;
    return base * scale * (u->st[i] == PRIMARY ? 1.0f : 0.5f);
}

static void compute_prosody(const struct utt *u, float declination,
                            int pitch_hz, SegPros *pr)
{
    float base = (float)pitch_hz;
    float decl = declination / 100.0f;
    float hat = base * synth_pros.hat;
    float sr = base * synth_pros.accent;
    for (int i = 0; i < u->n; i++) {
        pr[i].f0a = pr[i].f0b = base;
        pr[i].imp = pr[i].avd = 0.0f;
    }

    int b0 = 0;
    while (b0 < u->n) {
        Phrase phrase = phrase_at(u, b0);
        int b1 = phrase.end;

        float bspan = 0.0f;
        for (int i = b0; i < b1; i++)
            bspan += pr[i].dur;
        if (bspan <= 0.0f)
            bspan = 1.0f;
        float acc = 0.0f;

        int first_acc = phrase.first, last_acc = phrase.last;
        int tune = b1 < u->n ? u->tune[b1] : TUNE_FALL;
        /* A short phrase has less time to traverse the pitch range. */
        float lift = base * fminf(0.16f, decl) * fminf(1.0f, bspan / 1000.0f);

        for (int i = b0; i < b1; i++) {
            float t0 = acc / bspan, t1 = (acc + pr[i].dur) / bspan;
            acc += pr[i].dur;
            float d0 = base * (1.0f - decl * t0),
                  d1 = base * (1.0f - decl * t1);
            int in_hat0 = (first_acc >= 0 && i >= first_acc && i <= last_acc);
            pr[i].f0a = d0 + (in_hat0 ? hat : 0.0f);
            pr[i].f0b = d1 + (in_hat0 && i < last_acc ? hat : 0.0f);
            /* A flat hat can hide the phrase slope between accents. Start
             * higher and narrow the hat towards the last accent, leaving
             * the final pitch target under the boundary tone's control. */
            if (first_acc != last_acc && tune == TUNE_FALL) {
                pr[i].f0a += lift * (1.0f - t0 - (in_hat0 ? t0 : 0));
                pr[i].f0b +=
                    lift * (1.0f - t1 - (in_hat0 && i < last_acc ? t1 : 0));
            }
            float tm = 0.5f * (t0 + t1);
            pr[i].avd = -synth_pros.amp_decl * tm * tm;
        }

        float end = tune == TUNE_FALL   ? synth_pros.fall
                    : tune == TUNE_RISE ? 1.0f / synth_pros.fall
                                        : 1.0f;
        /* Compensate for declination at a question's rising boundary. */
        if (first_acc != last_acc && tune == TUNE_RISE)
            end *= 1.0f + fminf(0.25f, decl);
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

        /* Swap accents before applying any explicit post-focus reduction.
         * The boundary tone remains independent of lexical stress. */
        int focus = phrase.focus;
        if (focus >= 0 && first_acc < 0)
            pr[focus].imp = sr;
        if (first_acc >= 0 && focus != first_acc) {
            float first = pr[first_acc].imp;
            pr[first_acc].imp = pr[focus].imp;
            pr[focus].imp = first;
        }
        /* Support the nucleus against phrase declination. Reserve post-focus
         * pitch compression for explicit focus, keeping the boundary tone. */
        if (focus >= 0 && u->tune[focus] == TUNE_FOCUS) {
            pr[focus].avd += 2.5f;
            for (int i = focus + 1; i < b1; ++i)
                pr[i].imp *= 0.40f;
        }

        b0 = b1 + 1;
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
    /* Leave the separate breath floor in set_tract and the consonant
     * bandwidths intact. */
    if (stressed_vowel(r))
        r->bw12 *= 0.80f;
    r->bw3 = st_bw;

    r->is_plos = (r->k->flags & F_PLOSIVE) != 0;
    r->is_affric = (r->k->flags & F_AFFRIC) != 0;
    r->is_velar = is_velar_stop(r->k);
    float limit = stop_budget(r->k, &r->c, r->stress == UNSTRESSED,
                              r->phrase_final, &r->burst_ms, &r->asp_ms);
    /* Shorten long-lag aspiration at fast rates. Keep the attack and
     * the short, deaspirated release of /s/ clusters distinct. */
    if (r->release_next && !r->c.deasp && v->speed < 104)
        r->asp_ms *= 0.30f + 0.70f * v->speed / 104.0f;
    float vot_ms =
        r->is_plos && !r->release_next ? r->burst_ms + r->asp_ms : 0.0f;
    float clos_ms = (r->pr->dur - vot_ms) * (float)v->speed / 100.0f;
    if (r->is_plos && !r->is_affric && r->prev_index >= 0 &&
        synth_phones[r->prev_index].fnp > 0 && clos_ms > synth_allo.clos_n)
        clos_ms = synth_allo.clos_n;
    else if (r->c.coda && !(r->k->flags & F_VOICED) && clos_ms > limit)
        clos_ms = limit;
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
    int pf = adjacent < 0;
    int next_coda = nxt >= 0 && is_oral_stop(&synth_phones[nxt]) &&
                    vowel_in_phrase(u, nj, +1) < 0;
    int next_dark_l = nxt >= 0 && (synth_phones[nxt].flags & F_LATERAL) &&
                      vowel_in_phrase(u, nj, +1) < 0;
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
    if (r->prev_index >= 0 && is_voiceless_stop(&synth_phones[r->prev_index])) {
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
    r.pr = pr;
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
    int left = u->anchor_prev[i] + 1;
    int right = u->anchor_next[i];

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
    int anchor = -1, foot = 0;
    for (int i = 0; i < u->n; i++) {
        unsigned f = seg_flags(u, i);
        u->anchor_prev[i] = anchor;
        if (f & (F_VOWEL | F_PAUSE))
            anchor = i;
        if (f & F_VOWEL)
            foot = u->st[i] == PRIMARY ? 1 : foot + 1;
        u->foot_left[i] = foot;
        if (f & F_PAUSE)
            foot = 0;
    }
    anchor = u->n;
    foot = 0;
    int look = -1;
    for (int i = u->n - 1; i >= 0; i--) {
        unsigned f = seg_flags(u, i);
        u->anchor_next[i] = anchor;
        if (f & (F_VOWEL | F_PAUSE))
            anchor = i;
        u->foot_right[i] = foot;
        u->look_next[i] = look;
        /* AX maps to AH; only shapeless HH needs look-through. */
        if (f & F_PAUSE)
            look = -1;
        else if (!(f & F_SHAPELESS) || look < 0)
            look = i;
        if (f & F_PAUSE)
            foot = 0;
        else if (f & F_VOWEL)
            foot = u->st[i] == PRIMARY ? 0 : foot + 1;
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

/* A following R or L can change the preceding vowel's duration. Commit
 * each offset one phone late so measurement needs just two timing slots.
 * Only rendering needs the full array and the pitch / accent pass. */
static int plan_prepared(const struct voice *v, struct utt *u, SegPros *pr)
{
    SegPros pair[2];
    SegPros *prev = NULL;
    int total = 0;
    u->offset[0] = 0;
    Phrase phrase = {.end = -1};
    for (int i = 0; i <= u->n; i++) {
        SegPros *cur = pr ? &pr[i] : &pair[i % 2];
        if (i < u->n) {
            cur->dur = segment_duration(u, i);
            if (i > phrase.end)
                phrase = phrase_at(u, i);
            cur->dur = prominence_duration(u, phrase, i, cur->dur);
            if (prev)
                liquid_timing(u, i, &prev->dur, &cur->dur);
        }
        if (prev) {
            int size = seg_samples(v, u, i - 1, prev);
            if (size < 0 || size > INT_MAX - total)
                return -1;
            total += size;
            u->offset[i] = total;
        }
        prev = cur;
    }
    if (pr)
        compute_prosody(u, v->declination, v->pitch, pr);
    return total;
}

int synth_plan_utterance(const struct voice *v, const struct event *ev, int n,
                         struct utt *u, SegPros *pr)
{
    prepare(ev, n, u);
    return plan_prepared(v, u, pr);
}

int synth_measure(const struct voice *voice, const struct event *ev, int n)
{
    struct voice v;
    struct utt u;

    if (!synth_valid_events(ev, n))
        return -1;
    if (n == 0)
        return 0;
    if (voice)
        v = *voice;
    else
        synth_default_voice(&v);
    synth_clamp_voice(&v);
    return synth_plan_utterance(&v, ev, n, &u, NULL);
}

void synth_plan_segment(const struct utt *u, int i, SegRun *r)
{
    SegPos pos;
    analyse(u, i, &pos);
    memset(r, 0, sizeof *r);
    speak_look(u, i, pos, u->ix[i], r);
    substrate_run(u, i, r);
    r->stress = pos.stress;
    if (r->k->flags & F_VOWEL) {
        r->ph = edge_pitch(u, i, -1, 1.0f);
        r->pt = edge_pitch(u, i, 1, 1.0f);
    }
    if (r->release_next) {
        /* A release borrows a contiguous prefix of the following sound.
         * The phone clock and measured utterance length stay unchanged. */
        int end = i + 1;
        int reserve = 0;
        while (end < u->n && carries_release(&synth_phones[u->ix[end]])) {
            /* Retain the last 24 ms of a liquid, or half of a short one.
             * Once its source starts, aspiration cannot resume in the vowel. */
            if (is_liquid(&synth_phones[u->ix[end]])) {
                int half = (u->offset[end + 1] - u->offset[end]) / 2;
                int tail = 24 * SYNTH_SAMPLE_RATE / 1000;
                reserve = half < tail ? half : tail;
                ++end;
                break;
            }
            /* An onset may occupy L/R and part of the first nucleus.
             * Protect time for periodic excitation and the accent even
             * across a word boundary. Never borrow a second nucleus. */
            if (seg_flags(u, end) & F_VOWEL) {
                int length = u->offset[end + 1] - u->offset[end];
                int stressed =
                    u->st[end] != UNSTRESSED || u->tune[end] == TUNE_FOCUS;
                int floor = (stressed ? 40 : 26) * SYNTH_SAMPLE_RATE / 1000;
                int share = (int)(length * (stressed ? 0.42f : 0.36f));
                reserve = share > floor ? share : floor;
                if (reserve > length / 2)
                    reserve = length / 2;
                /* Give fast, reduced vowels at least 20 ms where possible,
                 * leaving at least the first quarter for the stop. */
                int floor20 = SYNTH_SAMPLE_RATE / 50;
                if (reserve < floor20) {
                    int available = length - (length + 3) / 4;
                    reserve = available < floor20 ? available : floor20;
                }
                ++end;
                break;
            }
            ++end;
        }
        r->release_room = u->offset[end] - u->offset[i + 1] - reserve;
    }
    /* Keep the phone and pause callbacks on the original clock. The final
     * source may decay into at most half the immediately following pause. */
    if (r->phrase_final && is_sonorant(r->k) && i + 1 < u->n &&
        (seg_flags(u, i + 1) & F_PAUSE)) {
        int room = (u->offset[i + 2] - u->offset[i + 1]) / 2;
        int limit = 45 * SYNTH_SR / 1000;
        r->release_room = room < limit ? room : limit;
    }
}
