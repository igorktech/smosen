#include "text.h"
#include "nrl.h"
#include "words.h"
#include <ctype.h>
#include <limits.h>
#include <string.h>

static void put(struct event *out, int max, int n, Phoneme p, int stress)
{
    if (n < max) {
        out[n].ph = p;
        out[n].stress = (unsigned char)stress;
        out[n].word_start = 0;
        out[n].tune = TUNE_FALL;
    }
}

static const unsigned char SIBILANT[] = {PH_S,  PH_Z,  PH_SH,
                                         PH_ZH, PH_CH, PH_JH};
static const unsigned char VOICELESS[] = {PH_P, PH_T, PH_K, PH_F, PH_TH};

static int ends_with(const char *w, const char *suffix)
{
    size_t nw = strlen(w), ns = strlen(suffix);
    return nw > ns && strcmp(w + nw - ns, suffix) == 0;
}

static int dictionary(const char *w, unsigned variant, struct event *out,
                      int max, Phoneme *last)
{
    unsigned char d[WORDS_MAX_PH];
    int i, k;

    if ((k = words_find_variant(w, variant, d)) != 0)
        *last = (Phoneme)(d[k - 1] & 63);
    for (i = 0; i < k; i++)
        put(out, max, i, (Phoneme)(d[i] & 63), d[i] >> 6);
    return k;
}

static int rules(const char *w, struct event *out, int max, Phoneme *last)
{
    Phoneme ph[128], penultimate = PH_SIL;
    int i, k, n = 0, stressed = 0, vowels = 0;

    *last = PH_SIL;
    k = nrl_translate(w, ph, 128);
    if (k > 128)
        k = 128;
    for (i = 0; i < k; i++)
        if (phoneme_is_vowel(ph[i]) && ph[i] != PH_AX)
            vowels++;
    for (i = 0; i < k; i++) {
        if (i > 0 && ph[i] == ph[i - 1] && !phoneme_is_vowel(ph[i]))
            continue;
        put(out, max, n++, ph[i],
            !phoneme_is_vowel(ph[i]) || ph[i] == PH_AX ? 0
            : stressed                                 ? 2
                                                       : 1);
        penultimate = *last;
        *last = ph[i];
        if (phoneme_is_vowel(ph[i]) && ph[i] != PH_AX)
            stressed = 1;
    }
    if (vowels > 1 && ends_with(w, "ING") && n >= 2 && n - 2 < max &&
        penultimate == PH_IH && *last == PH_NG)
        out[n - 2].stress = 0;
    return n;
}

static int word(char *w, unsigned variant, struct event *out, int max,
                Phoneme *last)
{
    size_t len = strlen(w);
    char *r, *s;
    int n;

    if ((n = dictionary(w, variant, out, max, last)) != 0)
        return n;
    if (len > 2 && strcmp(w + len - 2, "'S") == 0 &&
        isalpha((unsigned char)w[len - 3])) {
        w[len - 2] = '\0';
        *last = PH_SIL;
        n = word(w, variant, out, max, last);
        if (memchr(SIBILANT, (int)*last, sizeof SIBILANT))
            put(out, max, n++, PH_IH, 0);
        *last = memchr(VOICELESS, (int)*last, sizeof VOICELESS) ? PH_S : PH_Z;
        put(out, max, n++, *last, 0);
        return n;
    }
    for (r = s = w; *r; r++)
        if (*r != '\'')
            *s++ = *r;
    *s = '\0';
    if (s != r && (n = dictionary(w, variant, out, max, last)) != 0)
        return n;
    return rules(w, out, max, last);
}

static int pause(int c)
{
    return c && strchr(".,;:!?()", c) != 0;
}

static int in_word(const unsigned char *s, int len)
{
    return isalpha(*s) || (*s == '\'' && len > 0 && isalpha(s[1]));
}

static const unsigned char *next_word(const unsigned char *s, char w[64])
{
    int len = 0;
    while (*s && !pause(*s) && !isalpha(*s))
        s++;
    while (in_word(s, len)) {
        if (len == 63)
            return NULL;
        w[len++] = (char)toupper(*s++);
    }
    w[len] = '\0';
    return s;
}

static int in_list(const char *w, const char *const *list, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (strcmp(w, list[i]) == 0)
            return 1;
    return 0;
}

/* WIND defaults to moving air; select winding only before a known object. */
static unsigned pronunciation(const char *w, const unsigned char *following)
{
    static const char *const determiners[] = {
        "A", "AN", "THE", "MY", "YOUR", "HIS", "HER", "ITS", "OUR", "THEIR"};
    static const char *const objects[] = {
        "CLOCK",   "CLOCKS", "WATCH", "WATCHES", "TOY",     "TOYS",   "SPRING",
        "SPRINGS", "ROPE",   "ROPES", "STRING",  "STRINGS", "THREAD", "TWINE"};
    char next[64];
    const unsigned char *s = following;
    if (strcmp(w, "WIND") != 0 && strcmp(w, "WINDS") != 0)
        return WORDS_DEFAULT;
    if (!(s = next_word(s, next)))
        return WORDS_DEFAULT;
    if (strcmp(next, "UP") == 0 && !(s = next_word(s, next)))
        return WORDS_DEFAULT;
    if (in_list(next, determiners,
                sizeof determiners / sizeof determiners[0]) &&
        !next_word(s, next))
        return WORDS_DEFAULT;
    return in_list(next, objects, sizeof objects / sizeof objects[0])
               ? WORDS_WINDING
               : WORDS_DEFAULT;
}

const char *text_phrase(const char *text, struct event *out, int max, int *n)
{
    const unsigned char *s = (const unsigned char *)text;
    char w[64];
    Phoneme last;
    int start, tune = TUNE_FALL;

    if (!n)
        return NULL;
    *n = -1;
    if (!text || max < 0 || (!out && max > 0))
        return NULL;
    *n = 0;
    while (*s && !pause(*s)) {
        s = next_word(s, w);
        if (!s) {
            *n = -1;
            return NULL;
        }
        if (!w[0])
            break;
        start = *n;
        int k = word(w, pronunciation(w, s),
                     out ? out + (*n < max ? *n : max) : NULL,
                     *n < max ? max - *n : 0, &last);

        if (k > INT_MAX - 1 - *n) {
            *n = -1;
            return NULL;
        }
        *n += k;
        if (*n > start && start < max)
            out[start].word_start = 1;
    }
    if (pause(*s))
        tune = TUNE_CONTINUE;
    for (; pause(*s); s++)
        if (*s == '?')
            tune = TUNE_RISE;
        else if ((*s == '.' || *s == '!') && tune != TUNE_RISE)
            tune = TUNE_FALL;
    if (*n) {
        put(out, max, *n, PH_SIL, 0);
        if (*n < max)
            out[*n].tune = (unsigned char)tune;
        (*n)++;
    }
    return (const char *)s;
}

int text_to_phonemes(const char *text, struct event *out, int max)
{
    int n = 0, k;

    if (!text || max < 0 || (!out && max > 0))
        return -1;
    while (*text) {
        text = text_phrase(text, out ? out + (n < max ? n : max) : NULL,
                           n < max ? max - n : 0, &k);
        if (!text || k < 0 || k > INT_MAX - n)
            return -1;
        n += k;
    }
    return n;
}
