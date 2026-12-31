#include "opus_layout.h"

#include <stdio.h>
#include <string.h>

const SS4S_OpusLayout *opus_layout_requested(const SS4S_AudioCapabilities *capabilities, SS4S_AudioCodec preferred,
                                             int channels) {
    if (!(capabilities->codecs & SS4S_AUDIO_OPUS) || !(preferred & SS4S_AUDIO_OPUS) ||
        capabilities->opusSurroundLayout.channels != channels) {
        return NULL;
    }
    return &capabilities->opusSurroundLayout;
}

void opus_layout_surround_params(const SS4S_OpusLayout *layout, char *out, size_t size) {
    int len = snprintf(out, size, "%d%d%d", layout->channels, layout->streams, layout->coupled);
    for (int i = 0; i < layout->channels && len >= 0 && (size_t) len < size; i++) {
        len += snprintf(out + len, size - len, "%d", layout->mapping[i]);
    }
}

bool opus_layout_matches(const SS4S_OpusLayout *layout, const OPUS_MULTISTREAM_CONFIGURATION *config) {
    return config->channelCount == layout->channels && config->streams == layout->streams &&
           config->coupledStreams == layout->coupled && memcmp(config->mapping, layout->mapping, layout->channels) == 0;
}

bool opus_layout_restore_requested(const SS4S_OpusLayout *requested, OPUS_MULTISTREAM_CONFIGURATION *config) {
    int channels = requested->channels;
    if ((channels != 6 && channels != 8) || config->channelCount != channels ||
        config->streams != requested->streams || config->coupledStreams != requested->coupled) {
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
