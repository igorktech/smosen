#ifndef SMOSEN_NRL_H
#define SMOSEN_NRL_H

#include "phoneme.h"

#ifdef __cplusplus
extern "C" {
#endif

int nrl_translate(const char *word, Phoneme *out, int max);

#ifdef __cplusplus
}
#endif

#endif
