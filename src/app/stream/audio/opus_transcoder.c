#include "opus_transcoder.h"

#include <assert.h>
#include <stdlib.h>

#include <opus_multistream.h>

struct opus_transcoder_t {
    int frame_size;
    float *pcm;
    unsigned char output[8192];
    OpusMSDecoder *decoder;
    OpusMSEncoder *encoder;
};

opus_transcoder_t *opus_transcoder_create(const OPUS_MULTISTREAM_CONFIGURATION *source, const SS4S_OpusLayout *target) {
    assert(source->channelCount == target->channels);
    opus_transcoder_t *transcoder = calloc(1, sizeof(opus_transcoder_t));
    if (transcoder == NULL) {
        return NULL;
    }
    // Also the decode limit, so a lost packet is concealed with the duration of one packet
    transcoder->frame_size = source->samplesPerFrame;
    transcoder->pcm = malloc(transcoder->frame_size * source->channelCount * sizeof(float));
    transcoder->decoder = opus_multistream_decoder_create(source->sampleRate, source->channelCount, source->streams,
                                                          source->coupledStreams, source->mapping, NULL);
    transcoder->encoder = opus_multistream_encoder_create(source->sampleRate, target->channels, target->streams,
                                                          target->coupled, target->mapping,
                                                          OPUS_APPLICATION_RESTRICTED_LOWDELAY, NULL);
    if (transcoder->pcm == NULL || transcoder->decoder == NULL || transcoder->encoder == NULL) {
        opus_transcoder_destroy(transcoder);
        return NULL;
    }
    return transcoder;
}

int opus_transcoder_process(opus_transcoder_t *transcoder, const unsigned char *data, int size,
                            const unsigned char **out) {
    int samples = opus_multistream_decode_float(transcoder->decoder, data, size, transcoder->pcm,
                                                transcoder->frame_size, 0);
    if (samples < 0) {
        return samples;
    }
    *out = transcoder->output;
    return opus_multistream_encode_float(transcoder->encoder, transcoder->pcm, samples, transcoder->output,
                                         sizeof(transcoder->output));
}

void opus_transcoder_destroy(opus_transcoder_t *transcoder) {
    if (transcoder->decoder != NULL) {
        opus_multistream_decoder_destroy(transcoder->decoder);
    }
    if (transcoder->encoder != NULL) {
        opus_multistream_encoder_destroy(transcoder->encoder);
    }
    free(transcoder->pcm);
    free(transcoder);
}
