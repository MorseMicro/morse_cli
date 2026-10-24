/*
 * Copyright 2022 Morse Micro
 * SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
 */

#include <errno.h>
#include <string.h>

#include "command.h"

int morsectrl_send_command(struct morsectrl_transport *transport,
                           int message_id,
                           struct morsectrl_transport_buff *req,
                           struct morsectrl_transport_buff *resp)
{
    int ret = 0;
    struct request *request;
    struct response *response;

    morse_cmd_error_source_set(MORSE_CMD_ERROR_SOURCE_NONE, 0);

    if (!req || !resp)
    {
        ret = -ENOMEM;
        goto exit;
    }

    request = (struct request *)req->data;
    memset(&request->hdr, 0, sizeof(request->hdr));
    request->hdr.message_id = htole16(message_id);
    request->hdr.len = htole16(req->data_len - sizeof(struct request));
    request->hdr.flags = htole16(MORSE_CMD_TYPE_REQ);
    response = (struct response *)resp->data;

    ret = morsectrl_transport_send(transport, req, resp);
    if (ret < 0)
    {
        morsectrl_transport_debug(transport, "Message failed %d\n", ret);
        goto exit;
    }

    ret = response->status;
    if (ret)
    {
        if (message_id >= MORSE_CMD_ID_DRIVER_START && message_id < MORSE_CMD_ID_DRIVER_END)
        {
            morse_cmd_error_source_set(MORSE_CMD_ERROR_SOURCE_DRIVER, ret);
        }
        /* The nl80211 driver wrapper leaves len unset for errors generated before FW submission. */
        else if (!strcmp(morsectrl_transport_name(transport), "nl80211") &&
                 le16toh(response->hdr.len) == 0)
        {
            morse_cmd_error_source_set(MORSE_CMD_ERROR_SOURCE_DRIVER, ret);
        }
        else
        {
            morse_cmd_error_source_set(MORSE_CMD_ERROR_SOURCE_FIRMWARE, ret);
        }

        if (ret != 110)
        {
            morsectrl_transport_debug(transport, "Command failed\n");
        }

        goto exit;
    }

exit:
    return ret;
} // NOLINT - checkstyle.py seems to think this brace is in the wrong place.
