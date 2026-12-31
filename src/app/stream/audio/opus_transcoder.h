#pragma once

#include "Limelight.h"
#include "ss4s.h"

/** Re-encodes multistream Opus into another layout with the same channel count and order */
typedef struct opus_transcoder_t opus_transcoder_t;

opus_transcoder_t *opus_transcoder_create(const OPUS_MULTISTREAM_CONFIGURATION *source, const SS4S_OpusLayout *target);

/**
 * @param data Packet in the source layout, or NULL with size 0 to conceal a lost packet
 * @param out Receives the packet in the target layout, valid until the next call
 * @return Size of the packet, or a negative Opus error code
 */
int opus_transcoder_process(opus_transcoder_t *transcoder, const unsigned char *data, int size,
                            const unsigned char **out);

void opus_transcoder_destroy(opus_transcoder_t *transcoder);
