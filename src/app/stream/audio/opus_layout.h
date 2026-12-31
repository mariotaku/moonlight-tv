#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "Limelight.h"

/** The only 5.1 layout LG's decoder plays: FL, FR, C, LFE, RL, RR. Only channel and stream fields are set */
extern const OPUS_MULTISTREAM_CONFIGURATION opus_layout_lg_surround;

/** Writes the value of the surroundParams launch argument which asks the host for this layout */
void opus_layout_surround_params(const OPUS_MULTISTREAM_CONFIGURATION *layout, char *out, size_t size);

/**
 * Restores the mapping of the requested layout if moonlight-common-c has reordered it.
 *
 * @return true if config was changed
 */
bool opus_layout_restore_requested(const OPUS_MULTISTREAM_CONFIGURATION *requested,
                                   OPUS_MULTISTREAM_CONFIGURATION *config);
