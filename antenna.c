/*
 * Copyright 2022 Morse Micro
 * SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
 */

#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>
#include <math.h>
#include "portable_endian.h"

#include "command.h"
#include "channel.h"

/** Fields of a -b value, in the order given. */
enum band_field
{
    BAND_FIELD_START,
    BAND_FIELD_END,
    BAND_FIELD_GAIN,
    BAND_FIELD_TX_ANTENNA,
    BAND_FIELD_RX_ANTENNA,
    BAND_NUM_FIELDS,
};

/** The firmware takes gains in quarter-dBi. */
#define QDBI_PER_DBI (4.0)

/** Most digits in a frequency in kHz, as many as UINT32_MAX has. */
#define KHZ_MAX_DIGITS (10)

/** Longest -b value: two 10-digit frequencies, a gain and two antennas, with the commas. */
#define BAND_MAX_LEN (32)

/** Room for the TLVs of an ANTENNA_CONFIG GET response. */
#define ANTENNA_CONFIG_RESP_TLV_ROOM (1024)

/** Width of the label column in "In use" and "BCF Tx gains", e.g. "TX antenna:". */
#define LABEL_WIDTH (20)

/** Widths of the band table columns, in characters. RX is last and is not padded. */
#define BAND_COL_FREQ_RANGE_WIDTH (20)
#define BAND_COL_GAIN_WIDTH       (11)
#define BAND_COL_TX_WIDTH         (4)

/** Room for a band's frequency range text, e.g. "4294967295-4294967295 kHz". */
#define BAND_FREQ_RANGE_TEXT_LEN (32)

static struct mm_argtable set_cmd;
static struct mm_argtable clear_cmd;

static struct mm_argtable *subcmds[] = {
    &set_cmd,
    &clear_cmd,
};

static struct
{
    struct arg_rex *command;
} args;

static struct
{
    struct arg_rex *bands;
} set_args;

/**
 * @brief Convert a gain in dBi to the quarter-dBi the firmware takes, reporting it if it does
 * not fit.
 *
 * @param dbi   Gain in dBi, a multiple of 0.25.
 * @param qdbi  Out, the same gain in quarter-dBi.
 * @return 0 on success, -EINVAL if out of range.
 */
static int dbi_to_qdbi(double dbi, int8_t *qdbi)
{
    if ((dbi < (INT8_MIN / QDBI_PER_DBI)) || (dbi > (INT8_MAX / QDBI_PER_DBI)))
    {
        mctrl_err("Gain %.2f dBi is outside the range %.2f to %.2f dBi\n",
                  dbi,
                  INT8_MIN / QDBI_PER_DBI,
                  INT8_MAX / QDBI_PER_DBI);
        return -EINVAL;
    }
    *qdbi = (int8_t)lround(dbi * QDBI_PER_DBI);
    return 0;
}

/** Whether a field of a -b value was given and is not empty. */
static bool field_is_set(const char *field)
{
    return field && *field;
}

/**
 * @brief Parse a frequency field of a -b value.
 *
 * @param str  The field.
 * @param n    Band number for errors, 1 for the first band.
 * @param khz  Out, the frequency.
 * @return 0 on success, -EINVAL if it is not a frequency in kHz from MIN_FREQ_KHZ to
 *         MAX_FREQ_KHZ.
 */
static int parse_khz(const char *str, int n, uint32_t *khz)
{
    uint64_t val = strtoull(str, NULL, 10);

    if ((strspn(str, "0123456789") != strlen(str)) ||
        (strlen(str) > KHZ_MAX_DIGITS) ||
        (val < MIN_FREQ_KHZ) ||
        (val > MAX_FREQ_KHZ))
    {
        mctrl_err("Band %d: '%s' is not a frequency from %d to %d kHz\n",
                  n,
                  str,
                  MIN_FREQ_KHZ,
                  MAX_FREQ_KHZ);
        return -EINVAL;
    }
    *khz = (uint32_t)val;
    return 0;
}

/**
 * @brief Parse an antenna field of a -b value.
 *
 * @param str      The field.
 * @param n        Band number for errors, 1 for the first band.
 * @param antenna  Out, 1-4.
 * @return 0 on success, -EINVAL if it is not 1-4.
 */
static int parse_antenna(const char *str, int n, uint8_t *antenna)
{
    if ((strlen(str) != 1) ||
        (str[0] < '1') ||
        (str[0] > ('0' + MORSE_CMD_ANTENNA_CONFIG_MAX_ANTENNAS)))
    {
        mctrl_err("Band %d: antenna '%s' is not 1-%d\n",
                  n,
                  str,
                  MORSE_CMD_ANTENNA_CONFIG_MAX_ANTENNAS);
        return -EINVAL;
    }
    *antenna = (uint8_t)(str[0] - '0');
    return 0;
}

/**
 * @brief Parse a gain field of a -b value.
 *
 * @param str   The field.
 * @param n     Band number for errors, 1 for the first band.
 * @param qdbi  Out, the gain in quarter-dBi.
 * @return 0 on success, -EINVAL if it is not a gain in steps of 0.25 within range.
 */
static int parse_gain(const char *str, int n, int8_t *qdbi)
{
    char *end;
    double dbi = strtod(str, &end);

    if ((end == str) || (*end != '\0') || ((dbi * QDBI_PER_DBI) != floor(dbi * QDBI_PER_DBI)))
    {
        mctrl_err("Band %d: gain '%s' is not in steps of 0.25 dBi\n", n, str);
        return -EINVAL;
    }
    return dbi_to_qdbi(dbi, qdbi);
}

/**
 * @brief Convert a -b value into a BAND TLV value.
 *
 * @param str   "<start_khz>,<end_khz>,<gain_dbi>,<tx_antenna>,<rx_antenna>". Every field is
 *              optional and trailing commas can be left out. An empty start or end leaves that
 *              end of the range open.
 * @param n     Band number for errors, 1 for the first band.
 * @param band  Out, filled on success, little-endian.
 * @return 0 on success, -EINVAL for a field that does not parse, too many fields, a band that
 *         starts after it ends, a band that sets nothing, or a gain without a TX antenna.
 */
static int parse_band(const char *str, int n, struct morse_cmd_antenna_config_band *band)
{
    char buf[BAND_MAX_LEN + 1];
    char *field[BAND_NUM_FIELDS] = { 0 };
    char *p = buf;
    uint32_t start = 0;
    uint32_t end = UINT32_MAX;
    int i;

    if (strlen(str) > BAND_MAX_LEN)
    {
        mctrl_err("Band %d: '%s' is too long\n", n, str);
        return -EINVAL;
    }
    snprintf(buf, sizeof(buf), "%s", str);

    for (i = 0; p; i++)
    {
        if (i == BAND_NUM_FIELDS)
        {
            mctrl_err("Band %d: more than %d fields\n", n, BAND_NUM_FIELDS);
            return -EINVAL;
        }
        field[i] = p;
        p = strchr(p, ',');
        if (p)
        {
            *p++ = '\0';
        }
    }

    memset(band, 0, sizeof(*band));
    if ((field_is_set(field[BAND_FIELD_START]) && parse_khz(field[BAND_FIELD_START], n, &start)) ||
        (field_is_set(field[BAND_FIELD_END]) && parse_khz(field[BAND_FIELD_END], n, &end)))
    {
        return -EINVAL;
    }
    if (start > end)
    {
        mctrl_err("Band %d starts after it ends (%" PRIu32 "-%" PRIu32 " kHz)\n", n, start, end);
        return -EINVAL;
    }
    if (field_is_set(field[BAND_FIELD_GAIN]))
    {
        if (parse_gain(field[BAND_FIELD_GAIN], n, &band->gain_qdbi))
        {
            return -EINVAL;
        }
        band->fields |= MORSE_CMD_ANTENNA_CONFIG_BAND_FIELDS_GAIN;
    }
    if (field_is_set(field[BAND_FIELD_TX_ANTENNA]))
    {
        if (parse_antenna(field[BAND_FIELD_TX_ANTENNA], n, &band->tx_antenna))
        {
            return -EINVAL;
        }
        band->fields |= MORSE_CMD_ANTENNA_CONFIG_BAND_FIELDS_TX_ANTENNA;
    }
    if (field_is_set(field[BAND_FIELD_RX_ANTENNA]))
    {
        if (parse_antenna(field[BAND_FIELD_RX_ANTENNA], n, &band->rx_antenna))
        {
            return -EINVAL;
        }
        band->fields |= MORSE_CMD_ANTENNA_CONFIG_BAND_FIELDS_RX_ANTENNA;
    }
    if (band->fields == 0)
    {
        mctrl_err("Band %d sets nothing\n", n);
        return -EINVAL;
    }
    if ((band->fields & MORSE_CMD_ANTENNA_CONFIG_BAND_FIELDS_GAIN) &&
        !(band->fields & MORSE_CMD_ANTENNA_CONFIG_BAND_FIELDS_TX_ANTENNA))
    {
        mctrl_err("Band %d sets a gain without a TX antenna\n", n);
        return -EINVAL;
    }

    band->start_khz = htole32(start);
    band->end_khz = htole32(end);
    return 0;
}

int antenna_init(struct morsectrl *mors, struct mm_argtable *mm_args)
{
    MM_INIT_ARGTABLE(mm_args,
                     "Get (default) or configure the antennas and their declared gain",
                     args.command = arg_rex0(NULL,
                                             NULL,
                                             "(set|clear)",
                                             "{set|clear}",
                                             0,
                                             "Subcommand - omit to get the antenna configuration"));
    args.command->hdr.flag |= ARG_STOPPARSE;

    MM_INIT_ARGTABLE(
        &set_cmd,
        "Override the BCF antennas and gain by frequency band",
        set_args.bands = arg_rexn("b",
                                  "band",
                                  "[-.,0-9]+",
                                  "<start kHz>,<end kHz>,<TX gain dBi>,<TX antenna>,<RX antenna>",
                                  1,
                                  MORSE_CMD_ANTENNA_CONFIG_MAX_BANDS,
                                  0,
                                  "Override for a band (frequency range)."),
        arg_rem(NULL, "Up to " STR(MORSE_CMD_ANTENNA_CONFIG_MAX_BANDS) " bands can be specified."),
        arg_rem(NULL, "The first band matching the centre frequency is applied."),
        arg_rem(NULL, "If no band is matched, the BCF is applied."),
        arg_rem(NULL, "Every field is optional. Trailing commas can be omitted."),
        arg_rem(NULL, "An empty start or end leaves that end of the range open."),
        arg_rem(NULL, "Start and end are from " STR(MIN_FREQ_KHZ) " to " STR(MAX_FREQ_KHZ) " kHz."),
        arg_rem(NULL, "An empty gain, TX or RX antenna leaves the BCF's in use."),
        arg_rem(NULL, "A gain needs a TX antenna."),
        arg_rem(NULL, "TX gain: -32 to 31.75 dBi, in steps of 0.25."),
        arg_rem(NULL, "Antennas: 1-" STR(MORSE_CMD_ANTENNA_CONFIG_MAX_ANTENNAS) "."),
        arg_rem(NULL, "Example, TX gain and TX antenna: -b 902000,928000,2.25,1"),
        arg_rem(NULL, "Example, TX and RX antenna only: -b ,,,1,2"));

    MM_INIT_ARGTABLE(&clear_cmd, "Remove the band overrides and use the BCF values");
    return 0;
}

int antenna_help(void)
{
    mm_help_argtable("antenna set", &set_cmd);
    mm_help_argtable("antenna clear", &clear_cmd);
    return 0;
}

/** Append one TLV at @p off and return the offset after it. The caller sized the buffer. */
static size_t put_tlv(uint8_t *buf, size_t off, uint16_t tag, const void *value, uint16_t len)
{
    struct morse_cmd_antenna_config_tlv hdr = { .tag = htole16(tag), .len = htole16(len) };

    memcpy(buf + off, &hdr, sizeof(hdr));
    memcpy(buf + off + sizeof(hdr), value, len);
    return off + sizeof(hdr) + len;
}

/**
 * @brief Step to the next TLV of a GET response.
 *
 * @param buf    The TLV bytes.
 * @param len    Length of @p buf.
 * @param off    In, where the TLV starts; out, where the next one starts.
 * @param tag    Out, the TLV's tag.
 * @param value  Out, the TLV's value.
 * @param vlen   Out, the length of @p value.
 * @return true if a whole TLV was read, false at the end or on a TLV that runs past it.
 */
static bool next_tlv(const uint8_t *buf,
                     size_t len,
                     size_t *off,
                     uint16_t *tag,
                     const uint8_t **value,
                     uint16_t *vlen)
{
    struct morse_cmd_antenna_config_tlv hdr;

    if ((len - *off) < sizeof(hdr))
    {
        return false;
    }
    memcpy(&hdr, buf + *off, sizeof(hdr));
    *tag = le16toh(hdr.tag);
    *vlen = le16toh(hdr.len);
    if (*vlen > (len - *off - sizeof(hdr)))
    {
        return false;
    }
    *value = buf + *off + sizeof(hdr);
    *off += sizeof(hdr) + *vlen;
    return true;
}

/**
 * @brief Read a BAND TLV value. A value without rx_antenna reads it as 0.
 *
 * @param value  The TLV value.
 * @param vlen   Length of @p value.
 * @param band   Out, the band, little-endian.
 * @return true if @p value holds a band.
 */
static bool read_band(const uint8_t *value,
                      uint16_t vlen,
                      struct morse_cmd_antenna_config_band *band)
{
    if (vlen < offsetof(struct morse_cmd_antenna_config_band, rx_antenna))
    {
        return false;
    }
    memset(band, 0, sizeof(*band));
    memcpy(band, value, (vlen < sizeof(*band)) ? vlen : sizeof(*band));
    return true;
}

/** Print the BCF_GAIN TLVs of a GET response, or "none" if there are none. */
static void print_bcf_gains(const uint8_t *buf, size_t len)
{
    size_t off = 0;
    uint16_t tag;
    const uint8_t *value;
    uint16_t vlen;
    bool any = false;

    mctrl_print("BCF Tx gains:\n");
    while (next_tlv(buf, len, &off, &tag, &value, &vlen))
    {
        struct morse_cmd_antenna_config_bcf_gain gain;
        char label[LABEL_WIDTH + 1];

        if ((tag != MORSE_CMD_ANTENNA_CONFIG_TLV_TAG_BCF_GAIN) || (vlen < sizeof(gain)))
        {
            continue;
        }
        memcpy(&gain, value, sizeof(gain));
        snprintf(label, sizeof(label), "Antenna %u:", gain.antenna);
        mctrl_print("    %-*s%.2f dBi\n", LABEL_WIDTH, label, gain.gain_qdbi / QDBI_PER_DBI);
        any = true;
    }
    if (!any)
    {
        mctrl_print("    none\n");
    }
}

/** Print an antenna column of a band, or "-" if the band does not set it. */
static void print_band_antenna(uint8_t fields, uint8_t bit, uint8_t antenna, int width)
{
    if (fields & bit)
    {
        mctrl_print("%-*u", width, antenna);
    }
    else
    {
        mctrl_print("%-*s", width, "-");
    }
}

/**
 * @brief Print the BAND TLVs of a GET response, or "none" if there are none.
 *
 * @param buf     The TLV bytes.
 * @param len     Length of @p buf.
 * @param marked  Band number to mark as in use, 1 for the first band, or 0 for none.
 */
static void print_band_tlvs(const uint8_t *buf, size_t len, unsigned int marked)
{
    size_t off = 0;
    uint16_t tag;
    const uint8_t *value;
    uint16_t vlen;
    unsigned int n = 0;

    mctrl_print("Band overrides (first match applies):\n");
    while (next_tlv(buf, len, &off, &tag, &value, &vlen))
    {
        struct morse_cmd_antenna_config_band band;
        char range[BAND_FREQ_RANGE_TEXT_LEN];
        char gain[BAND_COL_GAIN_WIDTH + 1];
        uint32_t start;
        uint32_t end;

        if ((tag != MORSE_CMD_ANTENNA_CONFIG_TLV_TAG_BAND) || !read_band(value, vlen, &band))
        {
            continue;
        }
        start = le32toh(band.start_khz);
        end = le32toh(band.end_khz);
        if (n++ == 0)
        {
            mctrl_print("       %-*s%-*s%-*s%s\n",
                        BAND_COL_FREQ_RANGE_WIDTH,
                        "Range",
                        BAND_COL_GAIN_WIDTH,
                        "Gain",
                        BAND_COL_TX_WIDTH,
                        "TX",
                        "RX");
        }
        if ((start == 0) && (end == UINT32_MAX))
        {
            snprintf(range, sizeof(range), "Any frequency");
        }
        else if (start == 0)
        {
            snprintf(range, sizeof(range), "Up to %" PRIu32 " kHz", end);
        }
        else if (end == UINT32_MAX)
        {
            snprintf(range, sizeof(range), "From %" PRIu32 " kHz", start);
        }
        else
        {
            snprintf(range, sizeof(range), "%" PRIu32 "-%" PRIu32 " kHz", start, end);
        }
        if (band.fields & MORSE_CMD_ANTENNA_CONFIG_BAND_FIELDS_GAIN)
        {
            snprintf(gain, sizeof(gain), "%.2f dBi", band.gain_qdbi / QDBI_PER_DBI);
        }
        else
        {
            snprintf(gain, sizeof(gain), "-");
        }
        mctrl_print("    %c%-2u%-*s%-*s",
                    (n == marked) ? '*' : ' ',
                    n,
                    BAND_COL_FREQ_RANGE_WIDTH,
                    range,
                    BAND_COL_GAIN_WIDTH,
                    gain);
        print_band_antenna(band.fields,
                           MORSE_CMD_ANTENNA_CONFIG_BAND_FIELDS_TX_ANTENNA,
                           band.tx_antenna,
                           BAND_COL_TX_WIDTH);
        print_band_antenna(band.fields,
                           MORSE_CMD_ANTENNA_CONFIG_BAND_FIELDS_RX_ANTENNA,
                           band.rx_antenna,
                           0);
        mctrl_print("\n");
    }
    if (n == 0)
    {
        mctrl_print("    none\n");
    }
}

/** Print the band a value in use came from, and end the line. */
static void print_band_source(unsigned int band)
{
    if (band)
    {
        mctrl_print(" (from band override %u)\n", band);
    }
    else
    {
        mctrl_print(" (from band override)\n");
    }
}

/** Print what selected an antenna in use, and end the line. */
static void print_antenna_source(uint8_t src, unsigned int band)
{
    switch (src)
    {
        case MORSE_CMD_ANTENNA_CONFIG_ANTENNA_SELECTOR_BCF:
            mctrl_print(" (from BCF)\n");
            break;
        case MORSE_CMD_ANTENNA_CONFIG_ANTENNA_SELECTOR_BAND:
            print_band_source(band);
            break;
        case MORSE_CMD_ANTENNA_CONFIG_ANTENNA_SELECTOR_MANUAL:
            mctrl_print(" (manual selection)\n");
            break;
        default:
            mctrl_print(" (from unknown source %u)\n", src);
            break;
    }
}

/** Print where the gain in use came from, and end the line. */
static void print_gain_source(uint8_t src, unsigned int band)
{
    switch (src)
    {
        case MORSE_CMD_ANTENNA_CONFIG_GAIN_SOURCE_BCF:
            mctrl_print(" (from BCF)\n");
            break;
        case MORSE_CMD_ANTENNA_CONFIG_GAIN_SOURCE_BAND:
            print_band_source(band);
            break;
        default:
            mctrl_print(" (from unknown source %u)\n", src);
            break;
    }
}

/** Get and print the antenna configuration. */
static int antenna_get(struct morsectrl *mors)
{
    int ret = -1;
    struct morse_cmd_req_antenna_config *req;
    struct morse_cmd_resp_antenna_config *resp;
    struct morsectrl_transport_buff *req_tbuff;
    struct morsectrl_transport_buff *rsp_tbuff;
    size_t resp_len;
    size_t tlv_len;
    size_t off = 0;
    uint16_t tag;
    const uint8_t *value;
    uint16_t vlen;

    req_tbuff = morsectrl_transport_cmd_alloc(mors->transport, sizeof(*req));
    rsp_tbuff = morsectrl_transport_resp_alloc(mors->transport,
                                               sizeof(*resp) + ANTENNA_CONFIG_RESP_TLV_ROOM);

    if (!req_tbuff || !rsp_tbuff)
    {
        goto exit;
    }

    req = TBUFF_TO_REQ(req_tbuff, struct morse_cmd_req_antenna_config);
    memset(req, 0, sizeof(*req));
    req->opcode = MORSE_CMD_ANTENNA_CONFIG_OPCODE_GET;

    ret =
        morsectrl_send_command(mors->transport, MORSE_CMD_ID_ANTENNA_CONFIG, req_tbuff, rsp_tbuff);
    if (ret)
    {
        goto exit;
    }

    resp = TBUFF_TO_RSP(rsp_tbuff, struct morse_cmd_resp_antenna_config);

    /* The header length covers the status word, the fixed fields and the TLVs. */
    resp_len = le16toh(((struct response *)rsp_tbuff->data)->hdr.len);
    if ((resp_len < (sizeof(uint32_t) + sizeof(*resp))) ||
        ((resp_len - sizeof(uint32_t) - sizeof(*resp)) > ANTENNA_CONFIG_RESP_TLV_ROOM))
    {
        mctrl_err("Antenna response has an unexpected length (%zu bytes)\n", resp_len);
        ret = -EPROTO;
        goto exit;
    }
    tlv_len = resp_len - sizeof(uint32_t) - sizeof(*resp);

    while (next_tlv(resp->variable, tlv_len, &off, &tag, &value, &vlen))
    {
    }
    if (off != tlv_len)
    {
        mctrl_err("Antenna response is malformed at byte %zu of %zu\n", off, tlv_len);
        ret = -EPROTO;
        goto exit;
    }

    mctrl_print("In use:\n");
    mctrl_print("    %-*s%" PRIu32 " kHz, %u MHz\n",
                LABEL_WIDTH,
                "Operating channel:",
                le32toh(resp->op_freq_khz),
                resp->op_bw_mhz);
    mctrl_print("    %-*s%u", LABEL_WIDTH, "TX antenna:", resp->tx_antenna);
    print_antenna_source(resp->tx_antenna_source, resp->band_in_use);
    mctrl_print("    %-*s%u", LABEL_WIDTH, "RX antenna:", resp->rx_antenna);
    print_antenna_source(resp->rx_antenna_source, resp->band_in_use);
    mctrl_print("    %-*s%.2f dBi", LABEL_WIDTH, "Gain:", resp->gain_in_use_qdbi / QDBI_PER_DBI);
    print_gain_source(resp->gain_source, resp->band_in_use);

    print_bcf_gains(resp->variable, tlv_len);

    print_band_tlvs(resp->variable, tlv_len, resp->band_in_use);

exit:
    morsectrl_transport_buff_free(req_tbuff);
    morsectrl_transport_buff_free(rsp_tbuff);
    return ret;
}

/** Send a set or clear of the band overrides. */
static int antenna_set(struct morsectrl *mors, bool clear)
{
    int ret = -1;
    int i;
    struct morse_cmd_antenna_config_band bands[MORSE_CMD_ANTENNA_CONFIG_MAX_BANDS];
    int n_bands = clear ? 0 : set_args.bands->count;
    size_t tlv_len;
    size_t off = 0;
    struct morse_cmd_req_antenna_config *req;
    struct morsectrl_transport_buff *req_tbuff = NULL;
    struct morsectrl_transport_buff *rsp_tbuff = NULL;

    for (i = 0; i < n_bands; i++)
    {
        if (parse_band(set_args.bands->sval[i], i + 1, &bands[i]))
        {
            ret = -EINVAL;
            goto exit;
        }
    }

    tlv_len = n_bands * (sizeof(struct morse_cmd_antenna_config_tlv) +
                         sizeof(struct morse_cmd_antenna_config_band));

    req_tbuff = morsectrl_transport_cmd_alloc(mors->transport, sizeof(*req) + tlv_len);
    rsp_tbuff = morsectrl_transport_resp_alloc(mors->transport, 0);

    if (!req_tbuff || !rsp_tbuff)
    {
        goto exit;
    }

    req = TBUFF_TO_REQ(req_tbuff, struct morse_cmd_req_antenna_config);
    memset(req, 0, sizeof(*req));
    req->opcode = clear ? MORSE_CMD_ANTENNA_CONFIG_OPCODE_CLEAR :
                          MORSE_CMD_ANTENNA_CONFIG_OPCODE_SET;

    for (i = 0; i < n_bands; i++)
    {
        off = put_tlv(req->variable,
                      off,
                      MORSE_CMD_ANTENNA_CONFIG_TLV_TAG_BAND,
                      &bands[i],
                      sizeof(bands[i]));
    }

    ret =
        morsectrl_send_command(mors->transport, MORSE_CMD_ID_ANTENNA_CONFIG, req_tbuff, rsp_tbuff);
    if (ret == MORSE_EPERM)
    {
        mctrl_err("Channel power adjustment off, enable with 'tx_pwr_adj -c 1'\n");
    }

exit:
    morsectrl_transport_buff_free(req_tbuff);
    morsectrl_transport_buff_free(rsp_tbuff);
    return ret;
}

int antenna(struct morsectrl *mors, int argc, char *argv[])
{
    int ret;
    size_t i;

    if ((args.command->count > 0) && !strcmp(args.command->sval[0], "set"))
    {
        ret = mm_parse_argtable("antenna set", &set_cmd, argc, argv);
        ret = ret ? ret : antenna_set(mors, false);
    }
    else if ((args.command->count > 0) && !strcmp(args.command->sval[0], "clear"))
    {
        ret = mm_parse_argtable("antenna clear", &clear_cmd, argc, argv);
        ret = ret ? ret : antenna_set(mors, true);
    }
    else
    {
        ret = antenna_get(mors);
    }

    if (mm_check_help_argtable(subcmds, MORSE_ARRAY_SIZE(subcmds)))
    {
        ret = 0;
    }

    for (i = 0; i < MORSE_ARRAY_SIZE(subcmds); i++)
    {
        mm_free_argtable(subcmds[i]);
    }
    return ret;
}

MM_CLI_HANDLER_CUSTOM_HELP(antenna, MM_INTF_REQUIRED, MM_DIRECT_CHIP_SUPPORTED);
