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
#include "test.h"
#include <cstdio>
#include <cstring>
#include <vector>

static int callback_failed;

static void on_event(const event *ev, int begin, int end, void *user)
{
    if (!ev || begin < 0 || end < begin)
        callback_failed = 1;
    ++*static_cast<int *>(user);
}

static int test_cpp(void)
{
    TEST_ASSERT_TRUE(!std::strcmp(phoneme_name(PH_AA), "AA"));
    TEST_ASSERT_TRUE(!std::strcmp(phoneme_label(PH_AA, 1), "AA1"));
    TEST_ASSERT_TRUE(phoneme_is_vowel(PH_AA));
    TEST_ASSERT_TRUE(phoneme_viseme(PH_SIL) == V_SIL);
    TEST_ASSERT_TRUE(phoneme_dur_ms[PH_AA] > 0);

    Phoneme phones[64];
    unsigned char pronunciation[WORDS_MAX_PH];
    TEST_ASSERT_TRUE(nrl_translate("CUP", phones, 64) > 0);
    TEST_ASSERT_TRUE(words_find("CUP", pronunciation) > 0);
    TEST_ASSERT_TRUE(words_find_variant("WIND", WORDS_WINDING, pronunciation) >
                     0);

    event events[TTS_MAX_SEQ];
    const char *text = "A cup of tea.";
    int count = text_to_phonemes(text, events, TTS_MAX_SEQ), phrase_count = 0;
    TEST_ASSERT_TRUE(count > 0);
    TEST_ASSERT_TRUE(text_phrase(text, events, TTS_MAX_SEQ, &phrase_count));
    TEST_ASSERT_TRUE(phrase_count == count);

    tts_controls controls;
    voice v;
    synth s;
    tts_default_controls(&controls);
    synth_default_voice(&v);
    tts_voice_from_controls(&v, &controls);
    synth_init(&s, &v);
    int samples = tts_measure(text, &v), total_events = 0;
    TEST_ASSERT_TRUE(samples > 0);
    TEST_ASSERT_TRUE(tts_measure_events(text, &v, &total_events) == samples);
    TEST_ASSERT_TRUE(total_events == count);
    TEST_ASSERT_TRUE(synth_measure(&v, events, count) == samples);
    std::vector<int16_t> pcm(samples), repeated(samples);
    int callbacks = 0;
    TEST_ASSERT_TRUE(tts_render(&s, text, pcm.data(), samples, on_event,
                                &callbacks) == samples);
    TEST_ASSERT_TRUE(!callback_failed && callbacks == count);
    TEST_ASSERT_TRUE(tts_speak(&s, text, &v, repeated.data(), samples) ==
                     samples);
    TEST_ASSERT_TRUE(pcm == repeated);
    synth_reset(&s);
    TEST_ASSERT_TRUE(synth_speak(&s, events, count, repeated.data(), samples) ==
                     samples);
    TEST_ASSERT_TRUE(pcm == repeated);
    std::puts("C++ headers, C linkage and rendering passed");
    return 0;
}

int main(void)
{
    TEST_VERIFY(test_cpp);
    printf("%d tests passed\n", tests_run);
    return tests_failed != 0;
}
