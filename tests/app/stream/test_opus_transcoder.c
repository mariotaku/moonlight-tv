#include <math.h>
#include <stdio.h>
#include <string.h>

#include <opus_multistream.h>

#include "unity.h"
#include "stream/audio/opus_transcoder.h"

#define CHANNELS 6
#define FRAME 240
#define FRAMES 100
/* Skips the codec delay and the start of the tones */
#define SKIPPED_FRAMES 20
#define PI 3.14159265358979323846

static const SS4S_OpusLayout lg_surround = {
        .channels = CHANNELS,
        .streams = 4,
        .coupled = 2,
        .mapping = {0, 1, 4, 5, 2, 3},
};

/* One tone per speaker: FL, FR, C, LFE, RL, RR */
static const int tones[CHANNELS] = {400, 700, 1000, 1300, 1600, 1900};

void setUp() {
}

void tearDown() {
}

static OPUS_MULTISTREAM_CONFIGURATION make_source(int streams, int coupled, const unsigned char *mapping, int frame) {
    OPUS_MULTISTREAM_CONFIGURATION source = {
            .sampleRate = 48000,
            .channelCount = CHANNELS,
            .streams = streams,
            .coupledStreams = coupled,
            .samplesPerFrame = frame,
    };
    memcpy(source.mapping, mapping, CHANNELS);
    return source;
}

/* Amplitude of one frequency in one channel */
static double amplitude(const float *pcm, int samples, int channel, int frequency) {
    double re = 0, im = 0;
    for (int i = 0; i < samples; i++) {
        double phase = 2 * PI * frequency * i / 48000;
        re += pcm[i * CHANNELS + channel] * cos(phase);
        im += pcm[i * CHANNELS + channel] * sin(phase);
    }
    return 2 * sqrt(re * re + im * im) / samples;
}

static void assert_speakers_keep_their_signal(int streams, int coupled, const unsigned char *mapping) {
    static float input[FRAME * CHANNELS], output[FRAMES * FRAME * CHANNELS];
    OPUS_MULTISTREAM_CONFIGURATION source = make_source(streams, coupled, mapping, FRAME);
    OpusMSEncoder *host = opus_multistream_encoder_create(48000, CHANNELS, streams, coupled, mapping,
                                                          OPUS_APPLICATION_RESTRICTED_LOWDELAY, NULL);
    OpusMSDecoder *tv = opus_multistream_decoder_create(48000, CHANNELS, lg_surround.streams, lg_surround.coupled,
                                                        lg_surround.mapping, NULL);
    opus_transcoder_t *transcoder = opus_transcoder_create(&source, &lg_surround);
    TEST_ASSERT_NOT_NULL(host);
    TEST_ASSERT_NOT_NULL(tv);
    TEST_ASSERT_NOT_NULL(transcoder);
    for (int frame = 0; frame < FRAMES; frame++) {
        for (int i = 0; i < FRAME; i++) {
            for (int channel = 0; channel < CHANNELS; channel++) {
                double time = (frame * FRAME + i) / 48000.0;
                input[i * CHANNELS + channel] = (float) (0.25 * sin(2 * PI * tones[channel] * time));
            }
        }
        unsigned char packet[4096];
        int size = opus_multistream_encode_float(host, input, FRAME, packet, sizeof(packet));
        TEST_ASSERT_GREATER_THAN(0, size);
        const unsigned char *transcoded = NULL;
        size = opus_transcoder_process(transcoder, packet, size, &transcoded);
        TEST_ASSERT_GREATER_THAN(0, size);
        TEST_ASSERT_EQUAL(FRAME, opus_multistream_decode_float(tv, transcoded, size,
                                                               &output[frame * FRAME * CHANNELS], FRAME, 0));
    }
    for (int channel = 0; channel < CHANNELS; channel++) {
        for (int tone = 0; tone < CHANNELS; tone++) {
            double level = amplitude(&output[SKIPPED_FRAMES * FRAME * CHANNELS], (FRAMES - SKIPPED_FRAMES) * FRAME,
                                     channel, tones[tone]);
            char message[64];
            snprintf(message, sizeof(message), "speaker %d, %d Hz: %.3f", channel, tones[tone], level);
            TEST_ASSERT_TRUE_MESSAGE(channel == tone ? level > 0.15 : level < 0.05, message);
        }
    }
    opus_transcoder_destroy(transcoder);
    opus_multistream_decoder_destroy(tv);
    opus_multistream_encoder_destroy(host);
}

void test_uncoupled_source() {
    static const unsigned char mapping[CHANNELS] = {0, 1, 2, 3, 4, 5};
    assert_speakers_keep_their_signal(6, 0, mapping);
}

void test_coupled_source() {
    static const unsigned char mapping[CHANNELS] = {0, 1, 2, 3, 4, 5};
    assert_speakers_keep_their_signal(4, 2, mapping);
}

void test_gfe_source() {
    static const unsigned char mapping[CHANNELS] = {0, 4, 1, 5, 2, 3};
    assert_speakers_keep_their_signal(4, 2, mapping);
}

static void assert_lost_packet_conceals_one_packet(int frame) {
    static const unsigned char mapping[CHANNELS] = {0, 1, 2, 3, 4, 5};
    static float output[5760 * CHANNELS];
    OPUS_MULTISTREAM_CONFIGURATION source = make_source(6, 0, mapping, frame);
    opus_transcoder_t *transcoder = opus_transcoder_create(&source, &lg_surround);
    OpusMSDecoder *tv = opus_multistream_decoder_create(48000, CHANNELS, lg_surround.streams, lg_surround.coupled,
                                                        lg_surround.mapping, NULL);
    TEST_ASSERT_NOT_NULL(transcoder);
    TEST_ASSERT_NOT_NULL(tv);
    const unsigned char *packet = NULL;
    int size = opus_transcoder_process(transcoder, NULL, 0, &packet);
    TEST_ASSERT_GREATER_THAN(0, size);
    TEST_ASSERT_EQUAL(frame, opus_multistream_decode_float(tv, packet, size, output, 5760, 0));
    opus_multistream_decoder_destroy(tv);
    opus_transcoder_destroy(transcoder);
}

void test_lost_packet() {
    assert_lost_packet_conceals_one_packet(240);
    assert_lost_packet_conceals_one_packet(480);
}

void test_broken_packet_is_an_error() {
    static const unsigned char mapping[CHANNELS] = {0, 1, 2, 3, 4, 5};
    OPUS_MULTISTREAM_CONFIGURATION source = make_source(6, 0, mapping, FRAME);
    opus_transcoder_t *transcoder = opus_transcoder_create(&source, &lg_surround);
    TEST_ASSERT_NOT_NULL(transcoder);
    static const unsigned char broken[1] = {0};
    const unsigned char *packet = NULL;
    TEST_ASSERT_LESS_THAN(0, opus_transcoder_process(transcoder, broken, sizeof(broken), &packet));
    opus_transcoder_destroy(transcoder);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_uncoupled_source);
    RUN_TEST(test_coupled_source);
    RUN_TEST(test_gfe_source);
    RUN_TEST(test_lost_packet);
    RUN_TEST(test_broken_packet_is_an_error);
    return UNITY_END();
}
