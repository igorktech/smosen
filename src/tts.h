#ifndef SMOSEN_TTS_H
#define SMOSEN_TTS_H

#include "phoneme.h"
#include "synth.h"
#include "text.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TTS_MAX_SEQ SYNTH_MAX_SEQ

/* Speed increases speaking rate; Mouth/Throat scale F1/F2. Volume is separate.
 */
struct tts_controls {
    int pitch;  /* Hz, 100..300; default 185 */
    int speed;  /* rate percent, 75..150; default 100 */
    int mouth;  /* F1 percent, 85..115; default 100 */
    int throat; /* F2 percent, 85..115; default 100 */
};

void tts_default_controls(struct tts_controls *controls);
/* NULL controls selects defaults; out must be non-NULL. Clamps ranges.
   Reinitialize the synth after changing controls. */
void tts_voice_from_controls(struct voice *out,
                             const struct tts_controls *controls);

/* Counts are PCM samples, including any beyond cap. NULL output discards PCM.
   Invalid text, a phrase over TTS_MAX_SEQ, count overflow, NULL synth or
   negative cap return -1. tts_speak validates the whole input before changing
   state or output; valid calls initialize/reset the synth, including its
   callbacks. v=NULL selects defaults. Text/output must not overlap or change
   during a call. */
int tts_measure(const char *text, const struct voice *v);
int tts_speak(struct synth *s, const char *text, const struct voice *v,
              int16_t *out, int cap);

/* Like tts_measure, also returns the total event count (including pauses).
   events may be NULL. On failure the caller's count is unchanged. */
int tts_measure_events(const char *text, const struct voice *v, int *events);

/* Event is valid only during the callback. Times are absolute sample offsets
   within the whole text, even across phrases or with truncated/NULL output. */
typedef void (*tts_on_event)(const struct event *event, int t0, int t1,
                             void *user);

/* Reuse a synth initialized with synth_init. Validate the entire text, then
   reset playback state while preserving voice/calibration and render it.
   Callbacks must not reenter the synth or alter text, voice or output.
   On failure synth/output/callbacks are untouched. On success old callbacks
   are cleared; the supplied callback is installed only for this call.
   Count/capacity semantics match tts_speak. No allocation or global cache. */
int tts_render(struct synth *s, const char *text, int16_t *out, int cap,
               tts_on_event callback, void *user);

/* Saturate signed PCM to [-32768,32767], then convert to unsigned 8-bit PCM. */
unsigned char tts_u8(int sample);

#ifdef __cplusplus
}
#endif

#endif
