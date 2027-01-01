/*
 * The OpusHead header has to describe the packets passed through to the TV. For each kind of host, this runs the steps of
 * aud_init and aud_feed (they need a session and a player, so the functions they use are called from here), then decodes
 * the packets with nothing but the header, read as RFC 7845 says.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <opus_multistream.h>

#include "unity.h"
#include "stream/audio/opus_layout.h"
#include "stream/audio/opus_transcoder.h"

#define MAX_CHANNELS 6
#define FRAME 240
#define FRAMES 100
/* Skips the codec delay and the start of the tones */
#define SKIPPED_FRAMES 20
#define PI 3.14159265358979323846

static const SS4S_OpusLayout lg_surround = {
        .channels = 6,
        .streams = 4,
        .coupled = 2,
        .mapping = {0, 1, 4, 5, 2, 3},
};

/* One tone per speaker, in the order the host captures them: FL, FR, C, LFE, RL, RR */
static const int tones[MAX_CHANNELS] = {400, 700, 1000, 1300, 1600, 1900};

/* The host channel which belongs at each output of a header: FL, C, FR, RL, RR, LFE for 5.1 (RFC 7845) */
static const int surround_speakers[MAX_CHANNELS] = {0, 2, 1, 4, 5, 3};
static const int stereo_speakers[2] = {0, 1};

typedef struct host_t {
    const char *name;
    int channels, streams, coupled;
    /* How the host encodes the packets */
    unsigned char packets[MAX_CHANNELS];
    /* The mapping moonlight-common-c reports for them */
    unsigned char reported[MAX_CHANNELS];
} host_t;

static const host_t sunshine_high_quality = {"Sunshine high quality", 6, 6, 0, {0, 1, 2, 3, 4, 5}, {0, 1, 2, 3, 4, 5}};
static const host_t sunshine_normal = {"Sunshine normal quality", 6, 4, 2, {0, 1, 2, 3, 4, 5}, {0, 1, 2, 3, 4, 5}};
static const host_t gfe = {"GeForce Experience", 6, 4, 2, {0, 4, 1, 5, 2, 3}, {0, 4, 1, 5, 2, 3}};
static const host_t requested_layout = {"Requested layout", 6, 4, 2, {0, 1, 4, 5, 2, 3}, {0, 1, 4, 5, 2, 3}};
static const host_t rotated_label = {"Rotated label", 6, 4, 2, {0, 1, 4, 5, 2, 3}, {0, 1, 4, 3, 5, 2}};
static const host_t stereo = {"Stereo", 2, 1, 1, {0, 1}, {0, 1}};

/* Decoded with the header only */
static float output[FRAMES * FRAME * MAX_CHANNELS];

void setUp() {
}

void tearDown() {
}

/**
 * Passes tones from the host through, and decodes them as the header says.
 *
 * @param header_mapping If not NULL, replaces the mapping in the header
 */
static void play(const host_t *host, unsigned char *header, const unsigned char *header_mapping) {
    int channels = host->channels;
    OPUS_MULTISTREAM_CONFIGURATION config = {
            .sampleRate = 48000,
            .channelCount = channels,
            .streams = host->streams,
            .coupledStreams = host->coupled,
            .samplesPerFrame = FRAME,
    };
    memcpy(config.mapping, host->reported, channels);

    SS4S_AudioCapabilities capabilities = {
            .codecs = SS4S_AUDIO_OPUS,
            .maxChannels = 6,
            .opusSurroundLayout = lg_surround,
    };
    const SS4S_OpusLayout *requested = opus_layout_requested(&capabilities, SS4S_AUDIO_OPUS, channels);
    if (requested != NULL) {
        opus_layout_restore_requested(requested, &config);
    }
    opus_transcoder_t *transcoder = NULL;
    if (lg_surround.channels == config.channelCount && !opus_layout_matches(&lg_surround, &config)) {
        transcoder = opus_transcoder_create(&config, &lg_surround);
        TEST_ASSERT_NOT_NULL(transcoder);
        config.streams = lg_surround.streams;
        config.coupledStreams = lg_surround.coupled;
        memcpy(config.mapping, lg_surround.mapping, lg_surround.channels);
    }
    TEST_ASSERT_EQUAL(21 + channels, opus_head_serialize(&config, header));
    if (header_mapping != NULL) {
        memcpy(&header[21], header_mapping, channels);
    }

    TEST_ASSERT_EQUAL_MEMORY("OpusHead", header, 8);
    TEST_ASSERT_EQUAL(1, header[18]);
    OpusMSEncoder *encoder = opus_multistream_encoder_create(48000, channels, host->streams, host->coupled,
                                                             host->packets, OPUS_APPLICATION_RESTRICTED_LOWDELAY,
                                                             NULL);
    OpusMSDecoder *decoder = opus_multistream_decoder_create(48000, header[9], header[19], header[20], &header[21],
                                                             NULL);
    TEST_ASSERT_NOT_NULL(encoder);
    TEST_ASSERT_NOT_NULL(decoder);
    static float input[FRAME * MAX_CHANNELS];
    for (int frame = 0; frame < FRAMES; frame++) {
        for (int i = 0; i < FRAME; i++) {
            for (int channel = 0; channel < channels; channel++) {
                double time = (frame * FRAME + i) / 48000.0;
                input[i * channels + channel] = (float) (0.25 * sin(2 * PI * tones[channel] * time));
            }
        }
        unsigned char packet[4096];
        int size = opus_multistream_encode_float(encoder, input, FRAME, packet, sizeof(packet));
        TEST_ASSERT_GREATER_THAN(0, size);
        const unsigned char *fed = packet;
        if (transcoder != NULL) {
            size = opus_transcoder_process(transcoder, packet, size, &fed);
            TEST_ASSERT_GREATER_THAN(0, size);
        }
        TEST_ASSERT_EQUAL(FRAME, opus_multistream_decode_float(decoder, fed, size, &output[frame * FRAME * channels],
                                                               FRAME, 0));
    }
    if (transcoder != NULL) {
        opus_transcoder_destroy(transcoder);
    }
    opus_multistream_decoder_destroy(decoder);
    opus_multistream_encoder_destroy(encoder);
}

/* Amplitude of one frequency in one output channel */
static double amplitude(int channels, int channel, int frequency) {
    const float *pcm = &output[SKIPPED_FRAMES * FRAME * channels];
    int samples = (FRAMES - SKIPPED_FRAMES) * FRAME;
    double re = 0, im = 0;
    for (int i = 0; i < samples; i++) {
        double phase = 2 * PI * frequency * i / 48000;
        re += pcm[i * channels + channel] * cos(phase);
        im += pcm[i * channels + channel] * sin(phase);
    }
    return 2 * sqrt(re * re + im * im) / samples;
}

/* Number of speakers which don't carry their own tone, and only that */
static int wrong_speakers(int channels) {
    const int *speakers = channels == 2 ? stereo_speakers : surround_speakers;
    int wrong = 0;
    for (int channel = 0; channel < channels; channel++) {
        for (int tone = 0; tone < channels; tone++) {
            double level = amplitude(channels, channel, tones[tone]);
            if (tone == speakers[channel] ? level <= 0.15 : level >= 0.05) {
                printf("output %d, %d Hz: %.3f\n", channel, tones[tone], level);
                wrong++;
                break;
            }
        }
    }
    return wrong;
}

static void assert_surround_host(const host_t *host) {
    static const unsigned char mapping[6] = {0, 4, 1, 2, 3, 5};
    unsigned char header[32];
    play(host, header, NULL);
    TEST_ASSERT_EQUAL_MESSAGE(6, header[9], host->name);
    TEST_ASSERT_EQUAL_MESSAGE(4, header[19], host->name);
    TEST_ASSERT_EQUAL_MESSAGE(2, header[20], host->name);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(mapping, &header[21], sizeof(mapping), host->name);
    TEST_ASSERT_EQUAL_MESSAGE(0, wrong_speakers(6), host->name);
}

void test_sunshine_high_quality() {
    assert_surround_host(&sunshine_high_quality);
}

void test_sunshine_normal_quality() {
    assert_surround_host(&sunshine_normal);
}

void test_gfe() {
    assert_surround_host(&gfe);
}

void test_requested_layout() {
    assert_surround_host(&requested_layout);
}

void test_rotated_label() {
    assert_surround_host(&rotated_label);
}

void test_stereo() {
    unsigned char header[32];
    play(&stereo, header, NULL);
    static const unsigned char expected[] = {1, 1, 0, 1};
    TEST_ASSERT_EQUAL_MEMORY(expected, &header[19], sizeof(expected));
    TEST_ASSERT_EQUAL(0, wrong_speakers(2));
}

/* The check has to fail if the header lists the mapping in the host's channel order */
void test_mapping_in_host_order_is_wrong() {
    unsigned char header[32];
    play(&requested_layout, header, lg_surround.mapping);
    TEST_ASSERT_GREATER_THAN(0, wrong_speakers(6));
}

void test_surround_71_header_order() {
    OPUS_MULTISTREAM_CONFIGURATION config = {
            .sampleRate = 48000,
            .channelCount = 8,
            .streams = 5,
            .coupledStreams = 3,
            .mapping = {0, 1, 2, 3, 4, 5, 6, 7},
    };
    static const unsigned char mapping[8] = {0, 2, 1, 6, 7, 4, 5, 3};
    unsigned char header[32];
    TEST_ASSERT_EQUAL(29, opus_head_serialize(&config, header));
    TEST_ASSERT_EQUAL_MEMORY(mapping, &header[21], sizeof(mapping));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_sunshine_high_quality);
    RUN_TEST(test_sunshine_normal_quality);
    RUN_TEST(test_gfe);
    RUN_TEST(test_requested_layout);
    RUN_TEST(test_rotated_label);
    RUN_TEST(test_stereo);
    RUN_TEST(test_mapping_in_host_order_is_wrong);
    RUN_TEST(test_surround_71_header_order);
    return UNITY_END();
}
