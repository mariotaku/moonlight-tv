#include "opus_layout.h"

#include <stdio.h>
#include <string.h>

const OPUS_MULTISTREAM_CONFIGURATION opus_layout_lg_surround = {
        .channelCount = 6,
        .streams = 4,
        .coupledStreams = 2,
        .mapping = {0, 1, 4, 5, 2, 3},
};

void opus_layout_surround_params(const OPUS_MULTISTREAM_CONFIGURATION *layout, char *out, size_t size) {
    int len = snprintf(out, size, "%d%d%d", layout->channelCount, layout->streams, layout->coupledStreams);
    for (int i = 0; i < layout->channelCount && len >= 0 && (size_t) len < size; i++) {
        len += snprintf(out + len, size - len, "%d", layout->mapping[i]);
    }
}

bool opus_layout_restore_requested(const OPUS_MULTISTREAM_CONFIGURATION *requested,
                                   OPUS_MULTISTREAM_CONFIGURATION *config) {
    int channels = requested->channelCount;
    if ((channels != 6 && channels != 8) || config->channelCount != channels ||
        config->streams != requested->streams || config->coupledStreams != requested->coupledStreams) {
        return false;
    }
    // GeForce Experience advertises its normal quality mapping as FL FR C RL RR [SL SR] LFE, so moonlight-common-c
    // always moves the last entry after C. It does the same to a layout we requested, which needs no correction.
    unsigned char reordered[AUDIO_CONFIGURATION_MAX_CHANNEL_COUNT];
    memcpy(reordered, requested->mapping, 3);
    reordered[3] = requested->mapping[channels - 1];
    memcpy(&reordered[4], &requested->mapping[3], channels - 4);
    if (memcmp(config->mapping, reordered, channels) != 0) {
        return false;
    }
    memcpy(config->mapping, requested->mapping, channels);
    return true;
}
