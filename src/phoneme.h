#ifndef SMOSEN_PHONEME_H
#define SMOSEN_PHONEME_H

#ifdef __cplusplus
extern "C" {
#endif

// clang-format off
typedef enum {
    PH_SIL,
    PH_AA, PH_AE, PH_AH, PH_AO, PH_AW, PH_AX, PH_AY, PH_EH, PH_ER, PH_EY,
    PH_IH, PH_IY, PH_OW, PH_OY, PH_UH, PH_UW,
    PH_B, PH_CH, PH_D, PH_DH, PH_F, PH_G, PH_HH, PH_JH, PH_K, PH_L, PH_M,
    PH_N, PH_NG, PH_P, PH_R, PH_S, PH_SH, PH_T, PH_TH, PH_V, PH_W, PH_Y,
    PH_Z, PH_ZH,
    PH_COUNT
} Phoneme;

typedef enum {
    V_SIL, V_PP, V_FF, V_TH, V_DD, V_KK, V_CH, V_SS, V_NN, V_RR,
    V_AA, V_E, V_I, V_O, V_U,
    V_COUNT
} Viseme;
// clang-format on

/* Boundary tones stay on SIL. Explicit TUNE_FOCUS on a vowel overrides
 * the text adapter's TUNE_CONTENT candidates. */
enum { TUNE_FALL, TUNE_CONTINUE, TUNE_RISE, TUNE_FOCUS, TUNE_CONTENT };

struct event {
    Phoneme ph;
    unsigned char stress;
    unsigned char word_start;
    unsigned char tune;
};

const char *phoneme_name(Phoneme p);
const char *phoneme_label(Phoneme p, int stress);
int phoneme_is_vowel(Phoneme p);
Viseme phoneme_viseme(Phoneme p);

extern const unsigned short phoneme_dur_ms[PH_COUNT];

#ifdef __cplusplus
}
#endif

#endif
