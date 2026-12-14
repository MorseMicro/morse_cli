/*
 * Copyright 2026 Morse Micro
 * SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
 */
#pragma once

#include <stdint.h>

/** Fault found while resolving the heartbeat command line */
enum heartbeat_arg_fault
{
    HEARTBEAT_ARG_OK,
    HEARTBEAT_ARG_ACTION_REQUIRED,
    HEARTBEAT_ARG_BAD_ACTION,
    HEARTBEAT_ARG_INTERVAL_REQUIRED,
    HEARTBEAT_ARG_GPIO_REQUIRED,
    HEARTBEAT_ARG_BAD_POLARITY,
};

/** Request resolved from the command line */
struct heartbeat_request
{
    uint32_t opcode;
    uint32_t interval_ms;
    int32_t gpio;
    uint32_t flags;
    uint32_t pulse_width_ms;
};

/**
 * Map the polarity argument onto the request flags, defaulting to active high when omitted.
 *
 * Returns 0 on success, -1 if the polarity is not recognised.
 */
int heartbeat_flags_from_polarity(const char *polarity, uint32_t *flags_out);

/**
 * Resolve the parsed command line into a request. A NULL argument was not supplied.
 *
 * @param action      "enable", "disable", or NULL to read the configuration back
 * @param interval_ms Maximum gap between pulses in msecs
 * @param gpio        GPIO to pulse
 * @param polarity    Pulse polarity
 * @param pulse_width_ms Pulse width in msecs, sent as 0 (firmware default) when omitted
 * @param req         Filled on HEARTBEAT_ARG_OK, untouched otherwise
 */
enum heartbeat_arg_fault heartbeat_resolve_args(const char *action,
                                                const uint32_t *interval_ms,
                                                const int32_t *gpio,
                                                const char *polarity,
                                                const uint32_t *pulse_width_ms,
                                                struct heartbeat_request *req);
