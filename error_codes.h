/*
 * Copyright 2026 Morse Micro
 * SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
 */

#pragma once

#include <stdbool.h>

/**
 * Module that set a returned error or status code.
 */
enum morse_cmd_error_source
{
    MORSE_CMD_ERROR_SOURCE_NONE,
    MORSE_CMD_ERROR_SOURCE_FIRMWARE,
    MORSE_CMD_ERROR_SOURCE_DRIVER,
    MORSE_CMD_ERROR_SOURCE_KERNEL,
    MORSE_CMD_ERROR_SOURCE_TRANSPORT,
};

/**
 * @brief Return a text string or symbolic name for an error or command status code.
 *
 * Linux errno values are resolved from the target platform's errno macros at build time.
 * Morse command return codes are from enum morse_error.
 *
 * @param error_code Negative error code.
 * @param from_response Whether the error code came from the command response structure.
 * @return One of:
 *     - Command status description for response errors.
 *     - Linux errno name string, such as "EINVAL", for host errors.
 *     - NULL if error code is unknown.
 */
const char *morse_cmd_error_code_name(int error_code, bool from_response);

/**
 * @brief Return a description for an error or command status error code.
 *
 * @param error_code Negative error code.
 * @param from_response Whether the error code came from the command response structure.
 * @return Error description, or NULL if unknown.
 */
const char *morse_cmd_error_code_desc(int error_code, bool from_response);

/**
 * @brief Mark an error code as having come from the given source.
 *
 * @param source Error source.
 * @param error_code Error code from the source operation.
 */
void morse_cmd_error_source_set(enum morse_cmd_error_source source, int error_code);

/**
 * @brief Return the tracked origin of an error code.
 *
 * @param error_code Error code to check, usually negative.
 * @return Tracked source for error code, or MORSE_CMD_ERROR_SOURCE_NONE.
 */
enum morse_cmd_error_source morse_cmd_error_code_source(int error_code);

/**
 * @brief Return display text for an error source, or NULL when no source should be printed.
 */
const char *morse_cmd_error_source_name(enum morse_cmd_error_source source);
