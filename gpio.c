/*
 * Copyright 2023 Morse Micro
 * SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
 */
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

#include "command.h"
#include "utilities.h"
#include "transport/transport.h"
#include "portable_endian.h"

/** Width of the pin_mask found in gpio_config */
#define PIN_MASK_MAX_WIDTH (32)
#define PIN_MASK_MIN_WIDTH (0)

#define GPIO_PIN_GLOSSARY  "Pins to configure"
#define GPIO_PIN_REM1      "The <pin> parameter accepts two formats:"
#define GPIO_PIN_REM2      "Space-separated decimal numbers: 0 1 3 represents pins 0, 1 and 3"
#define GPIO_PIN_REM3 \
    "A single hexadecimal bitmask prefixed with '0x': 0x0B represents pins 0, 1 and 3"
#define GPIO_FORCE_GLOSSARY \
    "Force the operation on pins reserved for firmware use (disabled by default)"

static struct
{
    struct arg_lit *force;
    struct arg_rex *command;
} args;

static struct mm_argtable state;
static struct mm_argtable mode;
static struct mm_argtable info;

static struct mm_argtable *subcmds[] = { &state, &mode, &info };

static struct
{
    struct arg_rex *high;
    struct arg_str *pins;
} state_args;

static struct
{
    struct arg_rex *direction;
    struct arg_lit *speed;
    struct arg_lit *pullup;
    struct arg_str *pins;
} mode_args;

static struct
{
    struct arg_lit *json;
    struct arg_str *pins;
} info_args;

int gpio_control_init(struct morsectrl *mors, struct mm_argtable *mm_args)
{
    MM_INIT_ARGTABLE(
        mm_args,
        "Get (default) or set the state of GPIO pins",
        args.force = arg_lit0("f", NULL, GPIO_FORCE_GLOSSARY),
        args.command =
            arg_rex1(NULL, NULL, "(state|mode|info)", "{state|mode|info}", 0, "GPIO subcommand"));

    args.command->hdr.flag |= ARG_STOPPARSE;

    MM_INIT_ARGTABLE(
        &state,
        "Configure state for <pin>",
        state_args.high =
            arg_rex1(NULL, NULL, "(high|low)", "{high|low}", 0, "Drive <pin> high or low"),
        state_args.pins = arg_strn(NULL, NULL, "<pin>", 1, PIN_MASK_MAX_WIDTH, GPIO_PIN_GLOSSARY),
        arg_rem(NULL, GPIO_PIN_REM1),
        arg_rem(NULL, GPIO_PIN_REM2),
        arg_rem(NULL, GPIO_PIN_REM3));

    MM_INIT_ARGTABLE(
        &mode,
        "Configure mode for <pin>",
        mode_args.direction =
            arg_rex1(NULL, NULL, "(output|input)", "{output|input}", 0, "Set pin direction"),
        mode_args.speed = arg_lit0("s", NULL, "Set drive speed to fast (for output mode only)"),
        mode_args.pullup =
            arg_lit0("p", NULL, "Set pull-up resistor to enabled (for input mode only)"),
        mode_args.pins = arg_strn(NULL, NULL, "<pin>", 1, PIN_MASK_MAX_WIDTH, GPIO_PIN_GLOSSARY),
        arg_rem(NULL, GPIO_PIN_REM1),
        arg_rem(NULL, GPIO_PIN_REM2),
        arg_rem(NULL, GPIO_PIN_REM3));

    MM_INIT_ARGTABLE(
        &info,
        "Get the current configuration for <pin>",
        info_args.json = arg_lit0("j", NULL, "Print configuration of pins in JSON format"),
        info_args.pins = arg_strn(NULL, NULL, "<pin>", 1, PIN_MASK_MAX_WIDTH, GPIO_PIN_GLOSSARY),
        arg_rem(NULL, GPIO_PIN_REM1),
        arg_rem(NULL, GPIO_PIN_REM2),
        arg_rem(NULL, GPIO_PIN_REM3));
    return 0;
}

int gpio_control_help(void)
{
    mm_help_argtable("gpio_control state", &state);
    mm_help_argtable("gpio_control mode", &mode);
    mm_help_argtable("gpio_control info", &info);
    return 0;
}

/**
 * @brief Checks if the pin exceeds the bitsize of the pin_mask flag
 * @param pin number which represents the GPIO pin number
 * @return true if pin is within bitsize of morse_cmd_resp_gpio_control parameter pin_mask,
 *         false otherwise
 */
static inline bool is_valid_pin(int32_t pin)
{
    return (pin >= PIN_MASK_MIN_WIDTH && pin < PIN_MASK_MAX_WIDTH) ? true : false;
}

/**
 * @brief Checks if the output mode flag is set
 * @param flags bit flags from gpio_control_flags_t
 * @return true if output flag is set, false otherwise
 */
static inline bool is_mode_output(uint32_t flags)
{
    return !!(flags & MORSE_CMD_GPIO_CTRL_FLAG_OUTPUT);
}

/**
 * @brief Prints a row with the sizing adjusted to the print_header function.
 *
 * @param pin gpio number
 * @param mode gpio direction
 * @param state gpio state
 * @param speed gpio drive speed
 * @param pullup gpio input pull-up resistor
 * @param reserved whether the gpio is reserved for firmware use
 */
static void print_row(int32_t pin,
                      char *mode,
                      char *state,
                      char *speed,
                      char *pullup,
                      char *reserved,
                      bool json)
{
    if (json)
    {
        mctrl_print("{\"Pin\":%d,\"Mode\":\"%s\",\"State\":\"%s\",\"Speed\":\"%s\","
                    "\"Pull-up\":\"%s\",\"Reserved\":\"%s\"}",
                    pin,
                    mode,
                    state,
                    speed,
                    pullup,
                    reserved);
    }
    else
    {
        mctrl_print("%-3d\t%-6s\t%-5s\t%-5s\t%-7s\t%-8s\n",
                    pin,
                    mode,
                    state,
                    speed,
                    pullup,
                    reserved);
    }
}

/**
 * @brief Prints a header for the with fields corresponding to GPIO configuration
 */
static void print_header(bool json)
{
    if (json)
    {
        mctrl_print("[");
    }
    else
    {
        mctrl_print("Pin\tMode\tState\tSpeed\tPull-up\tReserved\n");
    }
}

/**
 * @brief Identifies the command type and sets the appropriate flag
 *
 * @param cmd flags to set
 *
 * @return 0 if success, otherwise negative return code
 */
static int get_cmd(uint32_t *cmd)
{
    uint32_t mode;

    if (strcmp(args.command->sval[0], "state") == 0)
    {
        mode = MORSE_CMD_GPIO_CONTROL_OPCODE_STATE;
    }
    else if (strcmp(args.command->sval[0], "mode") == 0)
    {
        mode = MORSE_CMD_GPIO_CONTROL_OPCODE_MODE;
    }
    else if (strcmp(args.command->sval[0], "info") == 0)
    {
        mode = MORSE_CMD_GPIO_CONTROL_OPCODE_INFO;
    }
    else
    {
        mctrl_err("Invalid subcommand - %s\n", args.command->sval[0]);
        return -ENXIO;
    }

    *cmd |= BMSET(mode, MORSE_CMD_GPIO_CTRL_MASK);

    return 0;
}

/**
 * @brief Sets the pin mask based on the specified action
 *
 * @param argc argument counter
 * @param argv string list of arguments
 * @param pin_mask pin indices to set and send to the firmware
 * @param pin_offset different starting locations based on command type
 *
 * @return 0 if success, otherwise negative return code
 */
static int gpio_pin_handler(struct arg_str *pins, uint32_t *pin_mask)
{
    uint64_t pin;
    const char **values = pins->sval;

    for (int i = 0; i < pins->count; i++)
    {
        if (str_to_uint64(values[i], &pin) < 0)
        {
            mctrl_err("Invalid argument - %s\n", values[i]);
            return -EINVAL;
        }

        /* Hexadecimal handler */
        if (strncasecmp(values[i], "0x", strlen("0x")) == 0)
        {
            /* Check that only one hex mask is provided and no decimal arguments are also present*/
            if ((i != (pins->count - 1)) || i != 0)
            {
                mctrl_err("Too many arguments\n");
                return -EINVAL;
            }

            if (pin > UINT32_MAX)
            {
                mctrl_err("Invalid hexadecimal string %s - must be between 0x01 and 0x%lX\n",
                          values[i],
                          UINT32_MAX);
                return -EINVAL;
            }

            *pin_mask = pin;
            break;
        }

        /* Decimal handler */
        if (pin > (PIN_MASK_MAX_WIDTH - 1) || values[i][0] == '-')
        {
            mctrl_err("Pin position %s is invalid - must be between %d and %d\n",
                      values[i],
                      PIN_MASK_MIN_WIDTH,
                      (PIN_MASK_MAX_WIDTH - 1));
            return -ENODEV;
        }

        *pin_mask |= BIT(pin);
    }

    return 0;
}

/**
 * @brief Handler for the returned data for the INFO command
 *
 * @param req contains information about the command
 * @param resp contains the return data
 *
 * @return 0 if success, otherwise negative return code
 */
static int gpio_control_cfm_info(struct morse_cmd_req_gpio_control *req,
                                 struct morse_cmd_resp_gpio_control *resp,
                                 bool json)
{
    int32_t pin;
    uint32_t req_pin_mask = le32toh(req->pin_mask);
    uint32_t resp_pin_mask = le32toh(resp->pin_mask);
    uint32_t flags = le32toh(resp->flags);
    char *reserved;

    /* Get first set bit */
    pin = ctz(req_pin_mask);

    /* If pin index exceeds the bitwidth of the command structure or index does not exist */
    if (pin < 0 || !is_valid_pin(pin))
    {
        return -ENXIO;
    }

    if (!resp_pin_mask && !flags)
    {
        print_row(pin, "invalid", "-", "-", "-", "-", json);
        return 0;
    }

    reserved = (flags & MORSE_CMD_GPIO_CTRL_FLAG_FORCE_RESERVED) ? "yes" : "no";

    if (MORSE_IS_BIT_SET(resp_pin_mask, pin))
    {
        if (is_mode_output(flags))
        {
            print_row(pin,
                      "output",
                      (flags & MORSE_CMD_GPIO_CTRL_FLAG_HIGH) ? "high" : "low",
                      (flags & MORSE_CMD_GPIO_CTRL_FLAG_SPEED) ? "fast" : "slow",
                      "-",
                      reserved,
                      json);
        }
        else
        {
            print_row(pin,
                      "input",
                      (flags & MORSE_CMD_GPIO_CTRL_FLAG_HIGH) ? "high" : "low",
                      "-",
                      (flags & MORSE_CMD_GPIO_CTRL_FLAG_PULLUP) ? "enabled" : "disabled",
                      reserved,
                      json);
        }
    }
    else if (MORSE_IS_BIT_SET(req_pin_mask, pin))
    {
        print_row(pin, is_mode_output(flags) ? "iof" : "none", "-", "-", "-", reserved, json);
    }

    return 0;
}

/**
 * @brief Handler for the returned data for the mode and state command
 *
 * Prints an error message indicating the failed to set pin.
 *
 * @param req contains information about the command
 * @param resp contains the return data
 */
static void gpio_control_cfm_set(struct morse_cmd_req_gpio_control *req,
                                 struct morse_cmd_resp_gpio_control *resp)
{
    uint32_t req_pin_mask = le32toh(req->pin_mask);
    uint32_t resp_pin_mask = le32toh(resp->pin_mask);

    for (int i = PIN_MASK_MIN_WIDTH; i < PIN_MASK_MAX_WIDTH; i++)
    {
        if (!MORSE_IS_BIT_SET(resp_pin_mask, i) && MORSE_IS_BIT_SET(req_pin_mask, i))
        {
            mctrl_err("Failed to set pin %d\n", i);
        }
    }
}

/**
 * @brief Command handler for the returned data
 *
 * @param req contains information about the command
 * @param results contains the return data
 *
 * @return 0 if success, otherwise negative return code
 */
static int gpio_control_cfm_handler(struct morse_cmd_req_gpio_control *req,
                                    struct morse_cmd_resp_gpio_control *results)
{
    int ret = 0;
    struct morse_cmd_resp_gpio_control resp;
    uint32_t flags;

    resp.flags = results->flags;
    resp.pin_mask = results->pin_mask;

    flags = le32toh(req->flags);
    switch (BMGET(flags, MORSE_CMD_GPIO_CTRL_MASK))
    {
        case MORSE_CMD_GPIO_CONTROL_OPCODE_STATE:
            gpio_control_cfm_set(req, &resp);
            break;
        case MORSE_CMD_GPIO_CONTROL_OPCODE_MODE:
            gpio_control_cfm_set(req, &resp);
            break;
        default:
            ret = -ESRCH;
            break;
    }

    return ret;
}

/**
 * @brief Handler for the information command
 *
 *  Info command sends individual pins to the firmware due to the command structure. Error handling
 *  will be self-contained.
 *
 * @param argc argument counter
 * @param argv string list of arguments
 * @param pin_mask pin indices to set and send to the firmware
 *
 * @return 0 if success, otherwise negative return code
 */
static int gpio_control_cmd_info(struct morsectrl *mors,
                                 int argc,
                                 char *argv[],
                                 uint32_t *flags,
                                 struct morse_cmd_req_gpio_control *req,
                                 struct morse_cmd_resp_gpio_control *resp,
                                 struct morsectrl_transport_buff *req_tbuff,
                                 struct morsectrl_transport_buff *resp_tbuff)
{
    uint32_t pin = 0;
    bool json = false;
    uint8_t pins;
    uint8_t count = 1;
    struct morse_cmd_resp_gpio_control results;

    int ret = mm_parse_argtable("gpio_control info", &info, argc, argv);
    if (ret != 0)
    {
        return ret;
    }

    json = info_args.json->count > 0 ? true : false;
    ret = gpio_pin_handler(info_args.pins, &pin);
    if (ret < 0)
    {
        return ret;
    }

    /* Track pin status to determine JSON/header prints */
    pins = popcount(pin);

    for (int i = PIN_MASK_MIN_WIDTH; i < PIN_MASK_MAX_WIDTH; i++)
    {
        if (MORSE_IS_BIT_SET(pin, i))
        {
            resp->flags = 0;
            resp->pin_mask = 0;
            req->pin_mask = htole32(BIT(i));
            req->flags = htole32(*flags);

            ret = morsectrl_send_command(mors->transport,
                                         MORSE_CMD_ID_GPIO_CONTROL,
                                         req_tbuff,
                                         resp_tbuff);
            /* ENXIO is an invalid pin - do not exit early */
            if (ret < 0 && ret != MORSE_ENXIO)
            {
                return ret;
            }

            ret = 0;

            if (count == 1)
            {
                print_header(json);
            }

            results.flags = resp->flags;
            results.pin_mask = resp->pin_mask;

            ret = gpio_control_cfm_info(req, &results, json);
            if (ret < 0)
            {
                return ret;
            }

            if (json)
            {
                if (count < pins)
                {
                    mctrl_print(",");
                }
                else if (count == pins)
                {
                    mctrl_print("]");
                }
            }

            /*
             * Response transport buffer length is trimmed when using the FTDI over SPI transport
             * this causes failures for subsequent commmands which use the same transport as the
             * resp->data_len is smaller than the required size.
             */
            count++;
        }
    }

    return 0;
}

/**
 * @brief Handler for the mode command
 *
 * If the action is identified as set an additional argument will be parsed and the pin_offset for
 * the gpio_pin_handler() will be updated. Optional args may need to be parsed.
 *
 * @param argc argument counter
 * @param flags flags to set
 * @param pin_mask pin to set
 *
 * @return 0 if success, otherwise negative return code
 */
static int gpio_control_cmd_mode(int argc, char *argv[], uint32_t *flags, uint32_t *pin_mask)
{
    int ret = mm_parse_argtable("gpio_control mode", &mode, argc, argv);
    if (ret != 0)
    {
        return ret;
    }

    if (strcmp(mode_args.direction->sval[0], "input") == 0)
    {
        *flags &= ~MORSE_CMD_GPIO_CTRL_FLAG_OUTPUT;
    }
    else
    {
        *flags |= MORSE_CMD_GPIO_CTRL_FLAG_OUTPUT;
    }

    if (mode_args.pullup->count)
    {
        *flags |= MORSE_CMD_GPIO_CTRL_FLAG_PULLUP;
    }
    if (mode_args.speed->count)
    {
        *flags |= MORSE_CMD_GPIO_CTRL_FLAG_SPEED;
    }
    ret = gpio_pin_handler(mode_args.pins, pin_mask);

    return ret;
}

/**
 * @brief Handler for the state command
 *
 * If the action is identified as set an additional argument will be parsed and the pin_offset for
 * the gpio_pin_handler() will be updated.
 *
 * @param argc argument counter
 * @param argv string list of arguments
 * @param flags flags to set
 * @param pin_mask pin to set
 *
 * @return 0 if success, otherwise negative return code
 */
static int gpio_control_cmd_state(int argc, char *argv[], uint32_t *flags, uint32_t *pin_mask)
{
    int ret = mm_parse_argtable("gpio_control state", &state, argc, argv);
    if (ret != 0)
    {
        return ret;
    }

    if (strcmp(state_args.high->sval[0], "high") == 0)
    {
        *flags |= MORSE_CMD_GPIO_CTRL_FLAG_HIGH;
    }
    else
    {
        *flags &= ~MORSE_CMD_GPIO_CTRL_FLAG_HIGH;
    }
    ret = gpio_pin_handler(state_args.pins, pin_mask);
    return ret;
}

/**
 * @brief Command handler based on the command flag
 *
 * @param mors morsectrl object
 * @param argc argument counter
 * @param argv string of command arguments
 * @param req structure to store the command request
 *
 * @return 0 if success, otherwise negative return code
 */
static int gpio_control_command_handler(struct morsectrl *mors,
                                        int argc,
                                        char *argv[],
                                        struct morse_cmd_req_gpio_control *req,
                                        struct morse_cmd_resp_gpio_control *resp,
                                        struct morsectrl_transport_buff *req_tbuff,
                                        struct morsectrl_transport_buff *resp_tbuff)
{
    int ret = 0;
    uint32_t flags = 0;
    uint32_t pin_mask = 0;

    ret = get_cmd(&flags);
    if (ret < 0)
    {
        return ret;
    }

    /* Force applies to the whole command, not to individual pins */
    if (args.force->count)
    {
        flags |= MORSE_CMD_GPIO_CTRL_FLAG_FORCE_RESERVED;
    }

    /* Options belonging to gpio_control itself have already been parsed, skip over them. */
    argc -= args.command->hdr.idx - 1;
    argv += args.command->hdr.idx - 1;

    switch (BMGET(flags, MORSE_CMD_GPIO_CTRL_MASK))
    {
        case MORSE_CMD_GPIO_CONTROL_OPCODE_STATE:
            ret = gpio_control_cmd_state(argc, argv, &flags, &pin_mask);
            break;
        case MORSE_CMD_GPIO_CONTROL_OPCODE_MODE:
            ret = gpio_control_cmd_mode(argc, argv, &flags, &pin_mask);
            break;
        case MORSE_CMD_GPIO_CONTROL_OPCODE_INFO:
            ret = gpio_control_cmd_info(mors, argc, argv, &flags, req, resp, req_tbuff, resp_tbuff);
            return ret;
        default:
            mctrl_err("Invalid command\n");
            ret = -ENXIO;
            break;
    }

    if (ret < 0)
    {
        return ret;
    }

    req->flags = htole32(flags);
    req->pin_mask = htole32(pin_mask);
    return ret;
}

/**
 * @brief Handler for gpio_control command
 *
 * @param mors morsectrl object
 * @param argc argument counter
 * @param argv command line string of args
 *
 * @return 0 if success, otherwise a negative return code
 */
int gpio_control(struct morsectrl *mors, int argc, char *argv[])
{
    int ret = 0;
    int i;
    struct morsectrl_transport_buff *req_tbuff = NULL;
    struct morsectrl_transport_buff *rsp_tbuff = NULL;
    struct morse_cmd_req_gpio_control *req;
    struct morse_cmd_resp_gpio_control *cfm;
    uint32_t flags;

    req_tbuff = morsectrl_transport_cmd_alloc(mors->transport, sizeof(*req));
    rsp_tbuff = morsectrl_transport_resp_alloc(mors->transport, sizeof(*cfm));
    if (!req_tbuff || !rsp_tbuff)
    {
        ret = -ENOMEM;
        goto exit;
    }

    req = TBUFF_TO_REQ(req_tbuff, struct morse_cmd_req_gpio_control);
    cfm = TBUFF_TO_RSP(rsp_tbuff, struct morse_cmd_resp_gpio_control);

    ret = gpio_control_command_handler(mors, argc, argv, req, cfm, req_tbuff, rsp_tbuff);
    if (ret != 0)
    {
        goto exit;
    }

    flags = le32toh(req->flags);
    /* Info command is sent in gpio_control_command_handler */
    if (BMGET(flags, MORSE_CMD_GPIO_CTRL_MASK) == MORSE_CMD_GPIO_CONTROL_OPCODE_INFO)
    {
        goto exit;
    }

    ret = morsectrl_send_command(mors->transport, MORSE_CMD_ID_GPIO_CONTROL, req_tbuff, rsp_tbuff);
    if (ret < 0)
    {
        /* Print errors generated by the firmware */
        if (ret == MORSE_EPERM)
        {
            mctrl_err("Unable to set all specified pins. Not all pins were in output mode\n");
        }
        else if (ret == MORSE_ENXIO)
        {
            mctrl_err("Invalid pin\n");
        }
        else if (ret == MORSE_EINVAL)
        {
            mctrl_err("Invalid command arguments\n");
        }
        else if (ret == MORSE_EEXIST)
        {
            mctrl_err("Pin reserved for firmware use. Override with -f\n");
        }
        goto exit;
    }

    ret = gpio_control_cfm_handler(req, cfm);

exit:
    /* Check if the reason we got here is because --help was given */
    if (mm_check_help_argtable(subcmds, MORSE_ARRAY_SIZE(subcmds)))
    {
        ret = 0;
    }

    for (i = 0; i < MORSE_ARRAY_SIZE(subcmds); i++)
    {
        mm_free_argtable(subcmds[i]);
    }

    morsectrl_transport_buff_free(req_tbuff);
    morsectrl_transport_buff_free(rsp_tbuff);
    return ret;
}

#ifndef MORSE_TRANS_USB_WIN
MM_CLI_HANDLER_CUSTOM_HELP(gpio_control, MM_INTF_REQUIRED, MM_DIRECT_CHIP_SUPPORTED);
#endif
