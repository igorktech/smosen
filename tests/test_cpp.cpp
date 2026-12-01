#include "../src/nrl.h"
#include "../src/nrl.h"
#include "../src/phoneme.h"
#include "../src/phoneme.h"
#include "../src/synth.h"
#include "../src/synth.h"
#include "../src/text.h"
#include "../src/text.h"
#include "../src/tts.h"
#include "../src/tts.h"
#include "../src/words.h"
#include "../src/words.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

static void on_event(const event *ev, int begin, int end, void *user)
{
    assert(ev && begin >= 0 && end >= begin);
    ++*static_cast<int *>(user);
}

int main()
{
    assert(!std::strcmp(phoneme_name(PH_AA), "AA"));
    assert(!std::strcmp(phoneme_label(PH_AA, 1), "AA1"));
    assert(phoneme_is_vowel(PH_AA));
    assert(phoneme_viseme(PH_SIL) == V_SIL);
    assert(phoneme_dur_ms[PH_AA] > 0);

    Phoneme phones[64];
    unsigned char pronunciation[WORDS_MAX_PH];
    assert(nrl_translate("CUP", phones, 64) > 0);
    assert(words_find("CUP", pronunciation) > 0);
    assert(words_find_variant("WIND", WORDS_WINDING, pronunciation) > 0);

    event events[TTS_MAX_SEQ];
    const char *text = "A cup of tea.";
    int count = text_to_phonemes(text, events, TTS_MAX_SEQ), phrase_count = 0;
    assert(count > 0);
    assert(text_phrase(text, events, TTS_MAX_SEQ, &phrase_count));
    assert(phrase_count == count);

    tts_controls controls;
    voice v;
    synth s;
    tts_default_controls(&controls);
    synth_default_voice(&v);
    tts_voice_from_controls(&v, &controls);
    synth_init(&s, &v);
    int samples = tts_measure(text, &v), total_events = 0;
    assert(samples > 0);
    assert(tts_measure_events(text, &v, &total_events) == samples);
    assert(total_events == count);
    assert(synth_measure(&v, events, count) == samples);
    std::vector<int16_t> pcm(samples), repeated(samples);
    int callbacks = 0;
    assert(tts_render(&s, text, pcm.data(), samples, on_event, &callbacks) ==
           samples);
    assert(callbacks == count);
    assert(tts_speak(&s, text, &v, repeated.data(), samples) == samples);
    assert(pcm == repeated);
    synth_reset(&s);
    assert(synth_speak(&s, events, count, repeated.data(), samples) == samples);
    assert(pcm == repeated);
    assert(tts_u8(0) == 128);
    std::puts("C++ headers, C linkage and rendering passed");
}
