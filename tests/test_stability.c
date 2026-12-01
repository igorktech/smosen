#include "../src/synth.h"
#include <assert.h>
#include <fenv.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct synth s;
static int end, calls;
static void mark(int i, int a, int b, void *user)
{
    (void)user;
    assert(i == calls++ && a == end && b >= a);
    end = b;
}

int main(void)
{
    struct event ev[PH_COUNT * 3];
    int n = 0, renders = 0;

    for (int ph = 1; ph < PH_COUNT; ph++) {
        ev[n++] = (struct event){PH_AA, 1, 1, TUNE_FALL};
        ev[n++] = (struct event){(Phoneme)ph, 2, 0, TUNE_FALL};
        ev[n++] = (struct event){PH_IY, 0, 0, TUNE_FALL};
    }
    ev[n++] = (struct event){PH_SIL, 0, 0, TUNE_FALL};
    for (int source = SYNTH_SOURCE_KLATT; source <= SYNTH_SOURCE_LF; source++) {
        for (int mode = 0; mode < 5; mode++) {
            struct voice v;
            synth_default_voice(&v);
            v.source = source;
            if (mode == 1) {
                v.pitch = 185;
                v.throat = 92;
            } else if (mode >= 2) {
                int high = mode == 2;
                v.pitch = high ? INT_MAX : INT_MIN;
                v.speed = high ? 100 : INT_MIN;
                v.throat = high ? INT_MAX : INT_MIN;
                v.mouth = high ? INT_MAX : 100;
                v.nfc = high ? INT_MAX : INT_MIN;
                float x = mode == 4 ? NAN : (high ? INFINITY : -INFINITY);
                v.flutter = v.jitter = v.shimmer = v.tilt = v.gv = v.gh = v.gf =
                    x;
                v.oq = v.breath = v.bnp = v.bnz = v.f4 = v.f5 = x;
                v.bwscale = v.declination = v.lf_return = x;
                for (int i = 0; i < 6; i++)
                    v.bpar[i] = x;
            }
            feclearexcept(FE_ALL_EXCEPT);
            synth_init(&s, &v);

            int count = synth_measure(&v, ev, n);
            assert(count > 0);
            /* Clamping NaN may raise FE_INVALID; isolate exceptions from actual
             * DSP. */
            assert(isfinite(s.v.jitter) && isfinite(s.v.oq) &&
                   isfinite(s.v.gv));
            feclearexcept(FE_ALL_EXCEPT);
            int16_t *a = malloc((size_t)count * sizeof *a);
            int16_t *b = malloc((size_t)count * sizeof *b);
            assert(a && b);
            end = calls = 0;
            s.on_phone = mark;
            assert(synth_speak(&s, ev, n, a, count) == count);
            assert(end == count && calls == n);
            if (fetestexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW)) {
                fprintf(stderr,
                        "nonfinite exception source=%d mode=%d flags=%d\n",
                        source, mode,
                        fetestexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW));
                abort();
            }
            synth_reset(&s);
            assert(synth_speak(&s, ev, n, b, count) == count);
            assert(!memcmp(a, b, (size_t)count * sizeof *a));
            if (fetestexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW)) {
                fprintf(stderr,
                        "nonfinite exception source=%d mode=%d flags=%d\n",
                        source, mode,
                        fetestexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW));
                abort();
            }
            free(a);
            free(b);
            renders += 2;
        }
    }
    printf("%d deterministic, finite renders at %d Hz passed\n", renders,
           SYNTH_SAMPLE_RATE);
    return 0;
}
