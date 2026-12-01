#include "phoneme.h"

// clang-format off
static const char *names[PH_COUNT] = {
    "SIL",
    "AA", "AE", "AH", "AO", "AW", "AX", "AY", "EH", "ER", "EY",
    "IH", "IY", "OW", "OY", "UH", "UW",
    "B", "CH", "D", "DH", "F", "G", "HH", "JH", "K", "L", "M",
    "N", "NG", "P", "R", "S", "SH", "T", "TH", "V", "W", "Y",
    "Z", "ZH"
};

static const char *labels[16][3] = {
    { "AA0", "AA1", "AA2" }, { "AE0", "AE1", "AE2" }, { "AH0", "AH1", "AH2" },
    { "AO0", "AO1", "AO2" }, { "AW0", "AW1", "AW2" }, { "AX0", "AX1", "AX2" },
    { "AY0", "AY1", "AY2" }, { "EH0", "EH1", "EH2" }, { "ER0", "ER1", "ER2" },
    { "EY0", "EY1", "EY2" }, { "IH0", "IH1", "IH2" }, { "IY0", "IY1", "IY2" },
    { "OW0", "OW1", "OW2" }, { "OY0", "OY1", "OY2" }, { "UH0", "UH1", "UH2" },
    { "UW0", "UW1", "UW2" }
};

const unsigned short phoneme_dur_ms[PH_COUNT] = {
    [PH_SIL] = 80,
    [PH_AA] = 130, [PH_AE] = 120, [PH_AH] = 105, [PH_AO] = 125, [PH_AW] = 150,
    [PH_AX] = 60,  [PH_AY] = 150, [PH_EH] = 115, [PH_ER] = 120, [PH_EY] = 140,
    [PH_IH] = 105, [PH_IY] = 135, [PH_OW] = 135, [PH_OY] = 150, [PH_UH] = 105,
    [PH_UW] = 135,
    [PH_B] = 60,   [PH_CH] = 110, [PH_D] = 60,   [PH_DH] = 100, [PH_F] = 90,
    [PH_G] = 70,   [PH_HH] = 80,  [PH_JH] = 110, [PH_K] = 70,   [PH_L] = 95,
    [PH_M] = 95,   [PH_N] = 95,   [PH_NG] = 100, [PH_P] = 60,   [PH_R] = 95,
    [PH_S] = 100,  [PH_SH] = 110, [PH_T] = 60,   [PH_TH] = 100, [PH_V] = 90,
    [PH_W] = 90,   [PH_Y] = 90,   [PH_Z] = 100,  [PH_ZH] = 110
};
// clang-format on

const char *phoneme_name(Phoneme p)
{
    return p >= 0 && p < PH_COUNT ? names[p] : "?";
}

const char *phoneme_label(Phoneme p, int stress)
{
    if (!phoneme_is_vowel(p))
        return phoneme_name(p);
    if (stress < 0 || stress > 2)
        stress = 0;
    return labels[p - PH_AA][stress];
}

int phoneme_is_vowel(Phoneme p)
{
    return p >= PH_AA && p <= PH_UW;
}

Viseme phoneme_viseme(Phoneme p)
{
    // clang-format off
    switch (p) {
    case PH_P: case PH_B: case PH_M:                 return V_PP;
    case PH_F: case PH_V:                            return V_FF;
    case PH_TH: case PH_DH:                          return V_TH;
    case PH_T: case PH_D:                            return V_DD;
    case PH_K: case PH_G: case PH_NG:                return V_KK;
    case PH_CH: case PH_JH: case PH_SH: case PH_ZH:  return V_CH;
    case PH_S: case PH_Z:                            return V_SS;
    case PH_N: case PH_L:                            return V_NN;
    case PH_R: case PH_ER:                           return V_RR;
    case PH_AA: case PH_AO:                          return V_AA;
    case PH_AE: case PH_EH: case PH_EY: case PH_AX:  return V_E;
    case PH_IH: case PH_IY: case PH_Y:               return V_I;
    case PH_OW: case PH_OY:                          return V_O;
    case PH_UH: case PH_UW: case PH_AW: case PH_AY: case PH_W: return V_U;
    default:                                         return V_SIL;
    }
    // clang-format on
}
