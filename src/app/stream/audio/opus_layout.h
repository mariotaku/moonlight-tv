#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "Limelight.h"
#include "ss4s.h"

/**
 * The layout to ask the host for, or NULL if Opus won't be passed through in a fixed layout for this stream.
 *
 * @param capabilities Capabilities of the audio driver
 * @param preferred Codecs the audio driver prefers for this stream
 * @param channels Channel count of the stream
 */
const SS4S_OpusLayout *opus_layout_requested(const SS4S_AudioCapabilities *capabilities, SS4S_AudioCodec preferred,
                                             int channels);

/** Writes the value of the surroundParams launch argument which asks the host for this layout */
void opus_layout_surround_params(const SS4S_OpusLayout *layout, char *out, size_t size);

bool opus_layout_matches(const SS4S_OpusLayout *layout, const OPUS_MULTISTREAM_CONFIGURATION *config);

/**
 * Restores the mapping of the requested layout if moonlight-common-c has reordered it.
 *
 * @return true if config was changed
 */
bool opus_layout_restore_requested(const SS4S_OpusLayout *requested, OPUS_MULTISTREAM_CONFIGURATION *config);

/**
 * Writes the OpusHead header (RFC 7845) which describes packets of this configuration. Its channel mapping is listed in
 * the order the header uses, e.g. FL, C, FR, RL, RR, LFE for 5.1, while config uses FL, FR, C, LFE, RL, RR.
 *
 * @param data Receives the header, of 21 bytes plus one per channel
 * @return Size of the header
 */
size_t opus_head_serialize(const OPUS_MULTISTREAM_CONFIGURATION *config, unsigned char *data);
