#include <string.h>

#include "unity.h"
#include "stream/audio/opus_layout.h"

void setUp() {
}

void tearDown() {
}

static OPUS_MULTISTREAM_CONFIGURATION make_config(int channels, int streams, int coupled, const char *mapping) {
    OPUS_MULTISTREAM_CONFIGURATION config = {
            .sampleRate = 48000,
            .channelCount = channels,
            .streams = streams,
            .coupledStreams = coupled,
            .samplesPerFrame = 240,
    };
    for (int i = 0; i < channels; i++) {
        config.mapping[i] = mapping[i] - '0';
    }
    return config;
}

static void assert_untouched(int channels, int streams, int coupled, const char *mapping) {
    OPUS_MULTISTREAM_CONFIGURATION config = make_config(channels, streams, coupled, mapping);
    OPUS_MULTISTREAM_CONFIGURATION expected = config;
    TEST_ASSERT_FALSE_MESSAGE(opus_layout_restore_requested(&opus_layout_lg_surround, &config), mapping);
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(&expected, &config, sizeof(config), mapping);
}

void test_reordered_request_is_restored() {
    // moonlight-common-c turns the requested {0,1,4,5,2,3} into this under 15 Mbps
    OPUS_MULTISTREAM_CONFIGURATION config = make_config(6, 4, 2, "014352");
    OPUS_MULTISTREAM_CONFIGURATION expected = make_config(6, 4, 2, "014523");
    TEST_ASSERT_TRUE(opus_layout_restore_requested(&opus_layout_lg_surround, &config));
    TEST_ASSERT_EQUAL_MEMORY(&expected, &config, sizeof(config));
}

void test_other_configs_are_untouched() {
    assert_untouched(6, 4, 2, "014523");
    assert_untouched(6, 4, 2, "012345");
    assert_untouched(6, 4, 2, "041523");
    assert_untouched(6, 6, 0, "012345");
    assert_untouched(2, 1, 1, "01");
    assert_untouched(8, 5, 3, "01234567");
    assert_untouched(8, 8, 0, "01234567");
}

void test_surround_params() {
    char params[16];
    opus_layout_surround_params(&opus_layout_lg_surround, params, sizeof(params));
    TEST_ASSERT_EQUAL_STRING("642014523", params);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_reordered_request_is_restored);
    RUN_TEST(test_other_configs_are_untouched);
    RUN_TEST(test_surround_params);
    return UNITY_END();
}
