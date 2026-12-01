#include "nrl.h"
#include <string.h>

struct rule {
    const char *left, *targ, *right;
    unsigned char out[5];
};

#include "rules.inc"

static int inset(const char *set, int c)
{
    return c && strchr(set, c) != 0;
}
static int letter(int c)
{
    return c >= 'A' && c <= 'Z';
}
static int vowel(int c)
{
    return inset("AEIOUY", c);
}
static int cons(int c)
{
    return inset("BCDFGHJKLMNPQRSTVWXZ", c);
}
static int voiced(int c)
{
    return inset("BDVGJLMNRWZ", c);
}
static int front(int c)
{
    return inset("EIY", c);
}

static int suffix(const char *s, int i)
{
    static const char *suf[] = {"ING", "ELY", "ER", "ES", "ED", "E"};
    int k, n;

    for (k = 0; k < 6; k++) {
        n = strlen(suf[k]);
        if (strncmp(s + i, suf[k], n) == 0)
            return n;
    }
    return 0;
}

static int sibilant(const char *s, int i)
{
    if (s[i] == 'H' && i > 0 && (s[i - 1] == 'C' || s[i - 1] == 'S'))
        return 2;
    return inset("SCGZXJ", s[i]) ? 1 : 0;
}

static int longu(const char *s, int i)
{
    if (s[i] == 'H' && i > 0 && inset("TCS", s[i - 1]))
        return 2;
    return inset("TSRDLZNJ", s[i]) ? 1 : 0;
}

static int rmatch(const char *p, const char *s, int i)
{
    int j, k;

    for (;; p++) {
        switch (*p) {
        case '\0':
            return 1;
        case ' ':
            if (letter(s[i]))
                return 0;
            if (s[i])
                i++;
            break;
        case '^':
            if (!cons(s[i]))
                return 0;
            i++;
            break;
        case '+':
            if (!front(s[i]))
                return 0;
            i++;
            break;
        case '%':
            if (!(k = suffix(s, i)))
                return 0;
            i += k;
            break;
        case '#':
            for (j = i; vowel(s[j]); j++)
                ;
            for (; j > i; j--)
                if (rmatch(p + 1, s, j))
                    return 1;
            return 0;
        case ':':
            for (j = i; cons(s[j]); j++)
                ;
            for (; j >= i; j--)
                if (rmatch(p + 1, s, j))
                    return 1;
            return 0;
        default:
            if (s[i] != *p)
                return 0;
            i++;
            break;
        }
    }
}

static int lmatch(const char *p, int n, const char *s, int i)
{
    int j, k;

    for (;; n--) {
        if (n == 0)
            return 1;
        if (i < 0)
            return 0;
        switch (p[n - 1]) {
        case ' ':
            if (letter(s[i]))
                return 0;
            i--;
            break;
        case '^':
            if (!cons(s[i]))
                return 0;
            i--;
            break;
        case '+':
            if (!front(s[i]))
                return 0;
            i--;
            break;
        case '.':
            if (!voiced(s[i]))
                return 0;
            i--;
            break;
        case '&':
            if (!(k = sibilant(s, i)))
                return 0;
            i -= k;
            break;
        case '@':
            if (!(k = longu(s, i)))
                return 0;
            i -= k;
            break;
        case '#':
            for (j = i; j >= 0 && vowel(s[j]); j--)
                ;
            for (; j < i; j++)
                if (lmatch(p, n - 1, s, j))
                    return 1;
            return 0;
        case ':':
            for (j = i; j >= 0 && cons(s[j]); j--)
                ;
            for (; j <= i; j++)
                if (lmatch(p, n - 1, s, j))
                    return 1;
            return 0;
        default:
            if (s[i] != p[n - 1])
                return 0;
            i--;
            break;
        }
    }
}

int nrl_translate(const char *word, Phoneme *out, int max)
{
    char s[66];
    const struct rule *u;
    int i, k, r, tl, n = 0;

    s[0] = ' ';
    for (i = 1; i < 64 && letter(*word); word++)
        s[i++] = *word;
    s[i++] = ' ';
    s[i] = '\0';
    for (i = 1; s[i] != ' ';) {
        for (r = first[s[i] - 'A'];; r++) {
            u = &rules[r];
            tl = strlen(u->targ);
            if (strncmp(s + i, u->targ, tl) != 0)
                continue;
            if (!lmatch(u->left, strlen(u->left), s, i - 1))
                continue;
            if (!rmatch(u->right, s, i + tl))
                continue;
            for (k = 0; u->out[k]; k++, n++)
                if (n < max)
                    out[n] = (Phoneme)u->out[k];
            i += tl;
            break;
        }
    }
    return n;
}
