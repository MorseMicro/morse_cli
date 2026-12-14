/*
 * Copyright 2026 Morse Micro
 * SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
 */

/*
 * Windows USB control transport API.
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include "../utilities.h"

struct usb_win_ctx;

struct usb_win_config
{
    const char *interface_name;
};
