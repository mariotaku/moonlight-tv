#include "opus_layout.h"

#include <stdio.h>
#include <string.h>

#include <SDL_endian.h>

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

size_t opus_head_serialize(const OPUS_MULTISTREAM_CONFIGURATION *config, unsigned char *data) {
    unsigned char *ptr = data;
    // 1. Magic Signature:
    ptr = memcpy(ptr, "OpusHead", 8) + 8;
    // 2. Version (8 bits, unsigned):
    *ptr++ = 1;
    // 3. Output Channel Count 'C' (8 bits, unsigned):
    *ptr++ = config->channelCount;
    // 4. Pre-skip (16 bits, unsigned, little-endian):
    uint16_t preskip = SDL_SwapLE16(0);
    ptr = memcpy(ptr, &preskip, 2) + 2;
    // 5. Input Sample Rate (32 bits, unsigned, little-endian):
    uint32_t sampleRate = SDL_SwapLE32(config->sampleRate);
    ptr = memcpy(ptr, &sampleRate, 4) + 4;
    // 6. Output Gain (16 bits, signed, little-endian):
    int16_t outputGain = SDL_SwapLE16(0);
    ptr = memcpy(ptr, &outputGain, 2) + 2;
    // 7. Channel Mapping Family (8 bits, unsigned):
    *ptr++ = 1;
    // 8.1. Stream Count 'N' (8 bits, unsigned):
    *ptr++ = config->streams;
    // 8.2. Coupled Stream Count 'M' (8 bits, unsigned):
    *ptr++ = config->coupledStreams;
    // 8.3. Channel Mapping (8*C bits):
    // Some TVs read it, so it has to be in the header's channel order. These are the positions of those channels in
    // config: FL C FR RL RR LFE for 5.1, and FL C FR SL SR RL RR LFE for 7.1.
    static const unsigned char order_51[6] = {0, 2, 1, 4, 5, 3};
    static const unsigned char order_71[8] = {0, 2, 1, 6, 7, 4, 5, 3};
    const unsigned char *order = NULL;
    if (config->channelCount == 6) {
        order = order_51;
    } else if (config->channelCount == 8) {
        order = order_71;
    }
    for (int i = 0; i < config->channelCount; i++) {
        *ptr++ = config->mapping[order != NULL ? order[i] : i];
    }
    return ptr - data;
}
