#ifndef SMOSEN_TEXT_H
#define SMOSEN_TEXT_H

#include "phoneme.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ASCII English words up to 63 characters; punctuation ends a phrase.
   Returns total required events while writing at most max. out=NULL/max=0
   is a count-only query. Invalid arguments, oversized words or count overflow
   return NULL with *n=-1 (phrase) or -1 (whole text). On a parsing error an
   already-written prefix is unspecified. n must be non-NULL for text_phrase. */
const char *text_phrase(const char *text, struct event *out, int max, int *n);
int text_to_phonemes(const char *text, struct event *out, int max);

#ifdef __cplusplus
}
#endif

#endif
