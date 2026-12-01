#ifndef SMOSEN_WORDS_H
#define SMOSEN_WORDS_H

#ifdef __cplusplus
extern "C" {
#endif

#define WORDS_MAX_PH 32

/* Uppercase ASCII headwords; pron has WORDS_MAX_PH bytes. Zero means absent.
   Default WIND/WINDS denotes moving air. Only these two words have a winding
   alternative. Unsupported variants/words return zero without writing pron. */
enum { WORDS_DEFAULT, WORDS_WINDING };
int words_find_variant(const char *text, unsigned variant, unsigned char *pron);

int words_find(const char *text, unsigned char *pron);

#ifdef __cplusplus
}
#endif

#endif
