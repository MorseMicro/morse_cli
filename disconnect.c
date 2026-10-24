/*
 * Copyright 2025 Morse Micro
 * SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
 */

#include <errno.h>

#include "morsectrl.h"
#include "transport/transport.h"

int disconnect_init(struct morsectrl *mors, struct mm_argtable *mm_args)
{
    MM_INIT_ARGTABLE(mm_args,
                     "Disconnect from a network (like `iw disconnect`)"
                     " (nl80211 transport only)");
    return 0;
}

int disconnect_handler(struct morsectrl *mors, int argc, char *argv[])
{
    return morsectrl_transport_disconnect(mors->transport);
}

MM_CLI_HANDLER_CUSTOM_FUNC(disconnect,
                           disconnect_handler,
                           MM_INTF_REQUIRED,
                           MM_DIRECT_CHIP_NOT_SUPPORTED);
