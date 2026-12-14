/*
 * Copyright 2026 Morse Micro
 * SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include "portable_endian.h"

#include "command.h"
#include "heartbeat.h"
#include "utilities.h"

/* Limits on the heartbeat interval, expressed in milliseconds */
#define HEARTBEAT_INTERVAL_MIN 1000
#define HEARTBEAT_INTERVAL_MAX 3600000

/* Pin numbers accepted by the gpio command */
#define HEARTBEAT_GPIO_MIN 0
#define HEARTBEAT_GPIO_MAX 31

/* Limits on the pulse width, expressed in milliseconds */
#define HEARTBEAT_WIDTH_MIN 1
#define HEARTBEAT_WIDTH_MAX 50
/* Firmware default, and the fixed width of firmware that does not report one */
#define HEARTBEAT_WIDTH_DEFAULT 1

static struct
{
    struct arg_rex *enable;
    struct arg_int *interval_ms;
    struct arg_int *gpio;
    struct arg_rex *polarity;
    struct arg_int *pulse_width_ms;
} args;

int heartbeat_init(struct morsectrl *mors, struct mm_argtable *mm_args)
{
    MM_INIT_ARGTABLE(mm_args,
                     "Query (default) or configure the heartbeat",
                     args.enable = arg_rex0(NULL,
                                            NULL,
                                            "(enable|disable)",
                                            "{enable|disable}",
                                            0,
                                            "Enable/disable the heartbeat"),
                     arg_rem(NULL, "enable: Pulse <gpio>, at most <interval> msecs apart"),
                     arg_rem(NULL, "disable: Stop pulsing and release the GPIO"),
                     args.interval_ms =
                         arg_rint0("i",
                                   "interval",
                                   "<interval>",
                                   HEARTBEAT_INTERVAL_MIN,
                                   HEARTBEAT_INTERVAL_MAX,
                                   "Maximum gap between two pulses in msecs (" STR(
                                       HEARTBEAT_INTERVAL_MIN) "-" STR(HEARTBEAT_INTERVAL_MAX) ")"),
                     args.gpio = arg_rint0("g",
                                           "gpio",
                                           "<gpio>",
                                           HEARTBEAT_GPIO_MIN,
                                           HEARTBEAT_GPIO_MAX,
                                           "GPIO to pulse (required when enabling)"),
                     args.polarity = arg_rex0("p",
                                              "polarity",
                                              "(active_high|active_low)",
                                              "{active_high|active_low}",
                                              0,
                                              "Pulse polarity"),
                     arg_rem(NULL, "Default polarity: active_high"),
                     args.pulse_width_ms = arg_rint0(
                         "w",
                         "width",
                         "<width>",
                         HEARTBEAT_WIDTH_MIN,
                         HEARTBEAT_WIDTH_MAX,
                         "Pulse width in msecs (" STR(HEARTBEAT_WIDTH_MIN) "-" STR(
                             HEARTBEAT_WIDTH_MAX) ", default " STR(HEARTBEAT_WIDTH_DEFAULT) ")"));
    return 0;
}

/**
 * @brief Fill the request payload.
 *
 * @param req pointer to request buffer
 * @param opcode operation code
 * @param interval_ms Heartbeat interval in milliseconds
 * @param gpio GPIO number
 * @param flags flags to indicate polarity
 * @param pulse_width_ms Pulse width in milliseconds, 0 for the firmware default
 */
static void heartbeat_fill_request(struct morse_cmd_req_heartbeat *req,
                                   uint32_t opcode,
                                   uint32_t interval_ms,
                                   int32_t gpio,
                                   uint32_t flags,
                                   uint32_t pulse_width_ms)
{
    req->opcode = htole32(opcode);
    req->interval_ms = htole32(interval_ms);
    req->gpio = htole32(gpio);
    req->flags = htole32(flags);
    req->pulse_width_ms = htole32(pulse_width_ms);
}

/* Older firmware ends the response before the pulse width */
static bool heartbeat_resp_has_pulse_width(const struct morsectrl_transport_buff *rsp_tbuff)
{
    const struct response *response = (const struct response *)rsp_tbuff->data;

    return le16toh(response->hdr.len) >=
           sizeof(response->status) +
               offsetof(struct morse_cmd_resp_heartbeat, pulse_width_ms) +
               sizeof(uint32_t);
}

int heartbeat_flags_from_polarity(const char *polarity, uint32_t *flags_out)
{
    if (!polarity || (strcmp(polarity, "active_high") == 0))
    {
        *flags_out = 0;
        return 0;
    }

    if (strcmp(polarity, "active_low") == 0)
    {
        *flags_out = MORSE_CMD_HEARTBEAT_FLAGS_ACTIVE_LOW;
        return 0;
    }

    return -1;
}

enum heartbeat_arg_fault heartbeat_resolve_args(const char *action,
                                                const uint32_t *interval_ms,
                                                const int32_t *gpio,
                                                const char *polarity,
                                                const uint32_t *pulse_width_ms,
                                                struct heartbeat_request *req)
{
    uint32_t flags = 0;

    if (!action)
    {
        if (interval_ms || gpio || polarity || pulse_width_ms)
        {
            return HEARTBEAT_ARG_ACTION_REQUIRED;
        }

        req->opcode = MORSE_CMD_HEARTBEAT_OPCODE_GET;
        req->interval_ms = 0;
        req->gpio = MORSE_CMD_HEARTBEAT_GPIO_NONE;
        req->flags = 0;
        req->pulse_width_ms = 0;
        return HEARTBEAT_ARG_OK;
    }

    switch (expression_to_int(action))
    {
        case 0:
            /* A disable takes no configuration */
            req->opcode = MORSE_CMD_HEARTBEAT_OPCODE_DISABLE;
            req->interval_ms = 0;
            req->gpio = MORSE_CMD_HEARTBEAT_GPIO_NONE;
            req->flags = 0;
            req->pulse_width_ms = 0;
            return HEARTBEAT_ARG_OK;

        case 1:
            break;

        default:
            return HEARTBEAT_ARG_BAD_ACTION;
    }

    if (!interval_ms)
    {
        return HEARTBEAT_ARG_INTERVAL_REQUIRED;
    }

    if (!gpio)
    {
        return HEARTBEAT_ARG_GPIO_REQUIRED;
    }

    if (heartbeat_flags_from_polarity(polarity, &flags) < 0)
    {
        return HEARTBEAT_ARG_BAD_POLARITY;
    }

    req->opcode = MORSE_CMD_HEARTBEAT_OPCODE_ENABLE;
    req->interval_ms = *interval_ms;
    req->gpio = *gpio;
    req->flags = flags;
    req->pulse_width_ms = pulse_width_ms ? *pulse_width_ms : 0;
    return HEARTBEAT_ARG_OK;
}

static int get_heartbeat(struct morsectrl *mors)
{
    int ret = -1;
    struct morse_cmd_req_heartbeat *req;
    struct morse_cmd_resp_heartbeat *resp;
    struct morsectrl_transport_buff *req_tbuff =
        morsectrl_transport_cmd_alloc(mors->transport, sizeof(*req));
    struct morsectrl_transport_buff *rsp_tbuff =
        morsectrl_transport_resp_alloc(mors->transport, sizeof(*resp));

    if (!req_tbuff || !rsp_tbuff)
    {
        goto exit;
    }

    req = TBUFF_TO_REQ(req_tbuff, struct morse_cmd_req_heartbeat);
    resp = TBUFF_TO_RSP(rsp_tbuff, struct morse_cmd_resp_heartbeat);

    heartbeat_fill_request(req,
                           MORSE_CMD_HEARTBEAT_OPCODE_GET,
                           0,
                           MORSE_CMD_HEARTBEAT_GPIO_NONE,
                           0,
                           0);

    ret = morsectrl_send_command(mors->transport, MORSE_CMD_ID_HEARTBEAT, req_tbuff, rsp_tbuff);

    if (ret < 0)
    {
        mctrl_err("Failed to read heartbeat configuration\n");
        goto exit;
    }

    if (le32toh(resp->interval_ms) == 0)
    {
        mctrl_print("Heartbeat: disabled\n");
        goto exit;
    }

    mctrl_print("Heartbeat: enabled\n");
    mctrl_print("Maximum gap between pulses: %u ms\n", le32toh(resp->interval_ms));
    mctrl_print("GPIO: %d\n", (int32_t)le32toh(resp->gpio));
    mctrl_print("Polarity: %s\n",
                (le32toh(resp->flags) & MORSE_CMD_HEARTBEAT_FLAGS_ACTIVE_LOW) ? "active_low" :
                                                                                "active_high");
    mctrl_print("Pulse width: %u ms\n",
                heartbeat_resp_has_pulse_width(rsp_tbuff) ? le32toh(resp->pulse_width_ms) :
                                                            HEARTBEAT_WIDTH_DEFAULT);
    mctrl_print("Pulses emitted: %u\n", le32toh(resp->pulse_count));

exit:
    morsectrl_transport_buff_free(req_tbuff);
    morsectrl_transport_buff_free(rsp_tbuff);
    return ret;
}

static int set_heartbeat(struct morsectrl *mors,
                         uint32_t opcode,
                         uint32_t interval_ms,
                         int32_t gpio,
                         uint32_t flags,
                         uint32_t pulse_width_ms)
{
    int ret = -1;
    struct morse_cmd_req_heartbeat *req;
    struct morse_cmd_resp_heartbeat *resp;
    struct morsectrl_transport_buff *req_tbuff =
        morsectrl_transport_cmd_alloc(mors->transport, sizeof(*req));
    struct morsectrl_transport_buff *rsp_tbuff =
        morsectrl_transport_resp_alloc(mors->transport, sizeof(*resp));

    if (!req_tbuff || !rsp_tbuff)
    {
        goto exit;
    }

    req = TBUFF_TO_REQ(req_tbuff, struct morse_cmd_req_heartbeat);

    /* Range checked by caller */
    heartbeat_fill_request(req, opcode, interval_ms, gpio, flags, pulse_width_ms);

    ret = morsectrl_send_command(mors->transport, MORSE_CMD_ID_HEARTBEAT, req_tbuff, rsp_tbuff);

    if (ret < 0)
    {
        mctrl_err("Failed to %s heartbeat\n",
                  (opcode == MORSE_CMD_HEARTBEAT_OPCODE_DISABLE) ? "disable" : "enable");
    }
    else if ((opcode == MORSE_CMD_HEARTBEAT_OPCODE_ENABLE) &&
             pulse_width_ms &&
             !heartbeat_resp_has_pulse_width(rsp_tbuff))
    {
        /* Older firmware ignores the width and enables the heartbeat with its default */
        mctrl_err("Firmware does not support -w: heartbeat enabled with the default %u ms pulse "
                  "width\n",
                  HEARTBEAT_WIDTH_DEFAULT);
    }

exit:
    morsectrl_transport_buff_free(req_tbuff);
    morsectrl_transport_buff_free(rsp_tbuff);
    return ret;
}

int heartbeat(struct morsectrl *mors, int argc, char *argv[])
{
    struct heartbeat_request req;
    uint32_t interval_ms = 0;
    int32_t gpio = 0;
    uint32_t pulse_width_ms = 0;

    if (args.interval_ms->count)
    {
        interval_ms = (uint32_t)args.interval_ms->ival[0];
    }

    if (args.gpio->count)
    {
        gpio = (int32_t)args.gpio->ival[0];
    }

    if (args.pulse_width_ms->count)
    {
        pulse_width_ms = (uint32_t)args.pulse_width_ms->ival[0];
    }

    switch (heartbeat_resolve_args(args.enable->count ? args.enable->sval[0] : NULL,
                                   args.interval_ms->count ? &interval_ms : NULL,
                                   args.gpio->count ? &gpio : NULL,
                                   args.polarity->count ? args.polarity->sval[0] : NULL,
                                   args.pulse_width_ms->count ? &pulse_width_ms : NULL,
                                   &req))
    {
        case HEARTBEAT_ARG_OK:
            break;

        /* Both also constrained by the argtable regex */
        case HEARTBEAT_ARG_ACTION_REQUIRED:
        case HEARTBEAT_ARG_BAD_ACTION:
            mm_print_missing_argument(&args.enable->hdr);
            return -1;

        case HEARTBEAT_ARG_INTERVAL_REQUIRED:
            mm_print_missing_argument(&args.interval_ms->hdr);
            return -1;

        case HEARTBEAT_ARG_GPIO_REQUIRED:
            mm_print_missing_argument(&args.gpio->hdr);
            return -1;

        case HEARTBEAT_ARG_BAD_POLARITY:
            mctrl_err("Invalid polarity '%s'\n", args.polarity->sval[0]);
            return -1;
    }

    if (req.opcode == MORSE_CMD_HEARTBEAT_OPCODE_GET)
    {
        return get_heartbeat(mors);
    }

    return set_heartbeat(mors,
                         req.opcode,
                         req.interval_ms,
                         req.gpio,
                         req.flags,
                         req.pulse_width_ms);
}

MM_CLI_HANDLER(heartbeat, MM_INTF_REQUIRED, MM_DIRECT_CHIP_NOT_SUPPORTED);
