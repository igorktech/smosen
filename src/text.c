#include "text.h"
#include "synth.h"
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

static const unsigned char *token_start(const unsigned char *s)
{
    while (*s && !pause(*s) && !isalpha(*s) && !isdigit(*s))
        ++s;
    return s;
}

static const unsigned char *next_word(const unsigned char *s, char w[64])
{
    int len = 0;
    s = token_start(s);
    while (*s) {
        int step = 1;
        if (!isalpha(*s)) {
            if (!len)
                break;
            if (s[0] == 0xe2 && s[1] == 0x80 && (s[2] == 0x99 || s[2] == 0x98))
                step = 3;
            else if (*s != '\'')
                break;
            if (!isalpha(s[step]))
                break;
        }
        if (len == 63)
            return NULL;
        w[len++] = step == 3 ? '\'' : (char)toupper(*s);
        s += step;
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

#define LISTED(w, list) in_list(w, list, sizeof(list) / sizeof((list)[0]))

/* Small cardinals, otherwise read identifiers one digit at a time. */
static const unsigned char *number(const unsigned char *s, char w[64],
                                   int continued)
{
    static const char *const small[] = {
        "ZERO",    "ONE",     "TWO",       "THREE",    "FOUR",
        "FIVE",    "SIX",     "SEVEN",     "EIGHT",    "NINE",
        "TEN",     "ELEVEN",  "TWELVE",    "THIRTEEN", "FOURTEEN",
        "FIFTEEN", "SIXTEEN", "SEVENTEEN", "EIGHTEEN", "NINETEEN"};
    static const char *const tens[] = {"TWENTY", "THIRTY",  "FORTY",  "FIFTY",
                                       "SIXTY",  "SEVENTY", "EIGHTY", "NINETY"};
    int a = *s++ - '0';
    if (!continued && a && isdigit(*s) && !isdigit(s[1])) {
        if (a == 1) {
            strcpy(w, small[10 + *s - '0']);
            return s + 1;
        }
        strcpy(w, tens[a - 2]);
        return s + (*s == '0');
    }
    strcpy(w, small[a]);
    return s;
}

/* Return a dictionary spelling with the requested pronunciation. */
static const char *reading(const char *w, const char *prev,
                           const unsigned char *s)
{
    static const char *const articles[] = {"A",     "AN",   "THE",  "MY",
                                           "HIS",   "HER",  "YOUR", "OUR",
                                           "THEIR", "THIS", "THAT"};
    static const char *const modal[] = {
        "TO", "WILL", "CAN", "COULD", "WOULD", "MUST", "SHOULD", "DID", "DO"};
    if (!strcmp(w, "RECORD") && LISTED(prev, articles))
        return NULL; /* noun has no alternative spelling in the lexicon */
    if (!strcmp(w, "READ")) {
        if (LISTED(prev, modal))
            return "REED";
        char next[64];
        for (int j = 0; j < 4; ++j) {
            s = next_word(s, next);
            if (!s || !next[0])
                break;
            if (!strcmp(next, "EVERY") || !strcmp(next, "DAILY") ||
                !strcmp(next, "OFTEN"))
                return "REED";
        }
    }
    return w;
}

static int content_word(const char *w)
{
    static const char *const weak[] = {
        "A",    "AN",   "THE", "AND",  "OR",  "BUT",  "TO",   "OF",  "FOR",
        "IN",   "AT",   "ON",  "IS",   "ARE", "WAS",  "WERE", "DO",  "DID",
        "DOES", "HAVE", "HAS", "HAD",  "CAN", "WILL", "I",    "WE",  "YOU",
        "HE",   "SHE",  "IT",  "THEY", "ME",  "US",   "HIM",  "HER", "THEM"};
    return !LISTED(w, weak);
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
    static const char *const wh[] = {"WHO",   "WHAT", "WHERE", "WHEN", "WHY",
                                     "WHICH", "HOW",  "WHOSE", "WHOM"};
    char prev[64] = {0};
    int question = 0, mixed = 0, continued = 0, words = 0;
    for (const unsigned char *q = s; *q && !pause(*q); ++q)
        if (islower(*q)) {
            mixed = 1;
            break;
        }
    while (*s && !pause(*s)) {
        const unsigned char *token = token_start(s);
        if (isdigit(*token)) {
            s = number(token, w, continued && token == s);
            continued = isdigit(*s);
        } else {
            continued = 0;
            s = next_word(token, w);
        }
        if (!s) {
            *n = -1;
            return NULL;
        }
        if (!w[0])
            break;
        start = *n;
        struct event *dst = out ? out + (start < max ? start : max) : NULL;
        int room = start < max ? max - start : 0;
        int k;
        if (!words)
            question = LISTED(w, wh);
        if (words < 2)
            words++;
        int emphasis = mixed && isupper(token[0]) && isupper(token[1]);
        for (const unsigned char *q = token; emphasis && q < s; ++q)
            if (islower(*q))
                emphasis = 0;
        int content = content_word(w);
        const char *choice = reading(w, prev, s);
        strcpy(prev, w);
        if (!choice) {
            static const Phoneme noun[] = {PH_R, PH_EH, PH_K, PH_ER, PH_D};
            k = sizeof noun / sizeof noun[0];
            for (int j = 0; j < k; ++j)
                put(dst, room, j, noun[j], j == 1);
        } else {
            if (choice != w)
                strcpy(w, choice);
            k = word(w, pronunciation(w, s), dst, room, &last);
        }
        /* A truncated event list must match the full prefix. Never
         * retroactively flag an unstressed vowel based on later events. */
        if (content || emphasis)
            for (int j = 0; j < k && j < room; ++j)
                if (phoneme_is_vowel(dst[j].ph) &&
                    (dst[j].stress == 1 || (emphasis && !content))) {
                    dst[j].tune = emphasis ? TUNE_FOCUS : TUNE_CONTENT;
                    break;
                }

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
    if (question && words > 1 && tune == TUNE_RISE)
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
