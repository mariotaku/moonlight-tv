#include <stdlib.h>
#include <assert.h>

#include <opus_multistream.h>

#include "ss4s.h"
#include "opus_layout.h"
#include "opus_transcoder.h"
#include "session_audio.h"
#include "stream/connection/session_connection.h"
#include "stream/session_priv.h"
#include "logging.h"

#define SAMPLES_PER_FRAME  240

static session_t *session = NULL;
static SS4S_Player *player = NULL;
static OpusMSDecoder *decoder = NULL;
static opus_transcoder_t *transcoder = NULL;
static unsigned char *buffer = NULL;
static int frame_size = 0, unit_size = 0;

AUDIO_INFO audio_stream_info;

static size_t opus_head_serialize(const OPUS_MULTISTREAM_CONFIGURATION *config, unsigned char *data);

static void aud_buffers_free();

static SS4S_AudioInfo audio_info(int channels, int sampleRate) {
    SS4S_AudioInfo info = {
            .numOfChannels = channels,
            .appName = "Moonlight",
            .streamName = "Streaming",
            .sampleRate = sampleRate,
            .samplesPerFrame = SAMPLES_PER_FRAME,
    };
    return info;
}

const SS4S_OpusLayout *session_audio_requested_layout(const session_t *session, int audioConfiguration) {
    int channels = CHANNEL_COUNT_FROM_AUDIO_CONFIGURATION(audioConfiguration);
    // Hosts always send 48 kHz audio
    SS4S_AudioInfo info = audio_info(channels, 48000);
    return opus_layout_requested(&session->audio_cap, SS4S_GetAudioPreferredCodecs(&info), channels);
}

static int aud_init(int audioConfiguration, const POPUS_MULTISTREAM_CONFIGURATION hostConfig, void *context,
                    int arFlags) {
    (void) arFlags;
    memset(&audio_stream_info, 0, sizeof(audio_stream_info));
    session = context;
    player = session->player;
    OPUS_MULTISTREAM_CONFIGURATION config = *hostConfig;
    const OPUS_MULTISTREAM_CONFIGURATION *opusConfig = &config;
    const SS4S_OpusLayout *requested = session_audio_requested_layout(session, audioConfiguration);
    if (requested != NULL) {
        opus_layout_restore_requested(requested, &config);
    }
    SS4S_AudioCodec codec = SS4S_AUDIO_PCM_S16LE;
    size_t codecDataLen = 0;
    SS4S_AudioInfo info = audio_info(opusConfig->channelCount, opusConfig->sampleRate);
    if (session->audio_cap.codecs & SS4S_AUDIO_OPUS && SS4S_GetAudioPreferredCodecs(&info) & SS4S_AUDIO_OPUS) {
        codec = SS4S_AUDIO_OPUS;
        decoder = NULL;
        buffer = calloc(1024, sizeof(unsigned char));
        if (buffer == NULL) {
            commons_log_error("Session", "Audio init: failed to allocate codec data buffer");
            return -1;
        }
        const SS4S_OpusLayout *layout = &session->audio_cap.opusSurroundLayout;
        if (layout->channels == config.channelCount && !opus_layout_matches(layout, &config)) {
            commons_log_warn("Session", "Host sends an unsupported channel layout, enabling re-encoding. "
                                        "This will introduce audio latency");
            transcoder = opus_transcoder_create(&config, layout);
            if (transcoder == NULL) {
                commons_log_error("Session", "Audio init: failed to create Opus transcoder");
                aud_buffers_free();
                return -1;
            }
            config.streams = layout->streams;
            config.coupledStreams = layout->coupled;
            memcpy(config.mapping, layout->mapping, layout->channels);
        }
        codecDataLen = opus_head_serialize(&config, buffer);
    } else {
        int rc;
        decoder = opus_multistream_decoder_create(opusConfig->sampleRate, opusConfig->channelCount, opusConfig->streams,
                                                  opusConfig->coupledStreams, opusConfig->mapping, &rc);
        if (rc != 0) {
            return rc;
        }
        frame_size = opusConfig->samplesPerFrame;
        unit_size = (int) (opusConfig->channelCount * sizeof(int16_t));
        buffer = calloc(unit_size, frame_size);
        if (buffer == NULL) {
            commons_log_error("Session", "Audio init: failed to allocate decode buffer");
            aud_buffers_free();
            return -1;
        }
    }
    audio_stream_info.format = SS4S_AudioCodecName(codec);
    switch (audioConfiguration) {
        case AUDIO_CONFIGURATION_STEREO:
            audio_stream_info.channels = "Stereo";
            break;
        case AUDIO_CONFIGURATION_51_SURROUND:
            audio_stream_info.channels = "5.1ch";
            break;
        case AUDIO_CONFIGURATION_71_SURROUND:
            audio_stream_info.channels = "7.1ch";
            break;
        default:
            audio_stream_info.channels = "Unknown";
            break;
    }
    info.codec = codec;
    info.codecData = buffer;
    info.codecDataLen = codecDataLen;
    // aud_cleanup only runs once the audio stream has started, so a failed init has to release
    // what it allocated itself.
    SS4S_AudioOpenResult result = SS4S_PlayerAudioOpen(player, &info);
    if (result != SS4S_AUDIO_OPEN_OK) {
        aud_buffers_free();
    }
    return result;
}

static void aud_cleanup() {
    if (player != NULL) {
        SS4S_PlayerAudioClose(player);
        player = NULL;
    }
    aud_buffers_free();
    session = NULL;
}

static void aud_buffers_free() {
    if (decoder != NULL) {
        opus_multistream_decoder_destroy(decoder);
        decoder = NULL;
    }
    if (transcoder != NULL) {
        opus_transcoder_destroy(transcoder);
        transcoder = NULL;
    }
    free(buffer);
    buffer = NULL;
}

static void aud_feed(char *sampleData, int sampleLength) {
    if (decoder != NULL) {
        int decode_len = opus_multistream_decode(decoder, (unsigned char *) sampleData, sampleLength,
                                                 (opus_int16 *) buffer, frame_size, 0);
        SS4S_PlayerAudioFeed(player, buffer, unit_size * decode_len);
    } else if (transcoder != NULL) {
        const unsigned char *packet = NULL;
        int size = opus_transcoder_process(transcoder, (unsigned char *) sampleData, sampleLength, &packet);
        if (size < 0) {
            commons_log_warn("Session", "Failed to re-encode audio packet: %s", opus_strerror(size));
            return;
        }
        SS4S_PlayerAudioFeed(player, packet, size);
    } else {
        SS4S_PlayerAudioFeed(player, (unsigned char *) sampleData, sampleLength);
    }
}

static size_t opus_head_serialize(const OPUS_MULTISTREAM_CONFIGURATION *config, unsigned char *data) {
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
    ptr = memcpy(ptr, config->mapping, config->channelCount) + config->channelCount;
    return ptr - data;
}

AUDIO_RENDERER_CALLBACKS ss4s_aud_callbacks = {
        .init = aud_init,
        .cleanup = aud_cleanup,
        .decodeAndPlaySample = aud_feed,
        .capabilities = CAPABILITY_DIRECT_SUBMIT,
};