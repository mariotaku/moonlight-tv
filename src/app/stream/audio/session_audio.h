/*
 * Copyright (c) 2023 Ningyuan Li <https://github.com/mariotaku>.
 * 
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 3 of the License, or (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 * 
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 *
 */

#pragma once
#include "Limelight.h"
#include "ss4s.h"
#include "stream/session.h"

extern AUDIO_RENDERER_CALLBACKS ss4s_aud_callbacks;

/** The Opus layout to ask the host for when starting this session's stream, or NULL for none */
const SS4S_OpusLayout *session_audio_requested_layout(const session_t *session, int audioConfiguration);

