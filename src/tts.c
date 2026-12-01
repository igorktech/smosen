#include "tts.h"
#include <limits.h>

void tts_default_controls(struct tts_controls *c)
{
    *c = (struct tts_controls){185, 100, 100, 100};
}

static int bound_control(int x, int lo, int hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

void tts_voice_from_controls(struct voice *v,
                             const struct tts_controls *controls)
{
    struct tts_controls c;
    tts_default_controls(&c);
    if (controls)
        c = *controls;
    synth_default_voice(v);
    v->pitch = bound_control(c.pitch, 100, 300);
    int rate = bound_control(c.speed, 75, 150);
    v->speed = (10400 + rate / 2) / rate;
    v->throat = 92;
    v->formant_scale[0] = bound_control(c.mouth, 85, 115) / 100.0f;
    v->formant_scale[1] = bound_control(c.throat, 85, 115) / 100.0f;
}

int tts_measure_events(const char *text, const struct voice *v, int *events)
{
    struct event ev[TTS_MAX_SEQ];
    int n, total = 0, count = 0;

    if (!text)
        return -1;
    while (*text) {
        text = text_phrase(text, ev, TTS_MAX_SEQ, &n);
        if (!text || n < 0 || n > TTS_MAX_SEQ || n > INT_MAX - count)
            return -1;
        int size = synth_measure(v, ev, n);
        if (size < 0 || size > INT_MAX - total)
            return -1;
        total += size;
        count += n;
    }
    if (events)
        *events = count;
    return total;
}

int tts_measure(const char *text, const struct voice *v)
{
    return tts_measure_events(text, v, NULL);
}

struct event_sink {
    const struct event *ev;
    tts_on_event callback;
    void *user;
    int base;
};

static void on_phone(int i, int t0, int t1, void *user)
{
    struct event_sink *sink = user;
    sink->callback(&sink->ev[i], sink->base + t0, sink->base + t1, sink->user);
}

static int render(struct synth *s, const char *text, int16_t *out, int cap,
                  tts_on_event callback, void *user)
{
    struct event ev[TTS_MAX_SEQ];
    struct event_sink sink = {ev, callback, user, 0};
    int n, total = 0;
    s->on_phone = callback ? on_phone : NULL;
    s->on_phone_user = callback ? &sink : NULL;
    while (*text) {
        text = text_phrase(text, ev, TTS_MAX_SEQ, &n);
        sink.base = total;
        total += synth_speak(s, ev, n, out && total < cap ? out + total : NULL,
                             total < cap ? cap - total : 0);
    }
    /* Do not retain the stack-backed callback context. */
    s->on_phone = NULL;
    s->on_phone_user = NULL;
    return total;
}

int tts_render(struct synth *s, const char *text, int16_t *out, int cap,
               tts_on_event callback, void *user)
{
    if (!s || cap < 0 || tts_measure(text, &s->v) < 0)
        return -1;
    synth_reset(s);
    return render(s, text, out, cap, callback, user);
}

int tts_speak(struct synth *s, const char *text, const struct voice *v,
              int16_t *out, int cap)
{
    struct voice dv;
    if (!s || cap < 0)
        return -1;
    if (v)
        dv = *v;
    else
        synth_default_voice(&dv);
    /* Caller storage may be uninitialized; never inspect it for a cached voice.
     */
    if (tts_measure(text, &dv) < 0)
        return -1;
    synth_init(s, &dv);
    return render(s, text, out, cap, NULL, NULL);
}

unsigned char tts_u8(int sample)
{
    if (sample < -32768)
        sample = -32768;
    if (sample > 32767)
        sample = 32767;
    return (unsigned char)((sample + 32768) / 256);
}
