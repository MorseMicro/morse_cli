/*
 * Copyright 2026 Morse Micro
 * SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
 */

/*
 * IOCTL interface shared with the Morse Micro Windows USB driver.
 * Kept in sync with drv/usb/generic/inc/mm_cli.h in the driver repository.
 */

#pragma once

#include <devioctl.h>

/* The interface GUID used to enumerate the Morse Micro driver instances:
 * {7ED53F2C-B391-4EC9-8E27-B264CF06C1FF}
 */
DEFINE_GUID(GUID_DEVINTERFACE_MORSE_CONTROL,
            0x7ed53f2c,
            0xb391,
            0x4ec9,
            0x8e,
            0x27,
            0xb2,
            0x64,
            0xcf,
            0x6,
            0xc1,
            0xff);

/* The device type. This makes the IOCTLs unique to avoid processing of wrong IOCTLs */
#define FILE_DEVICE_MORSE 0x8981

/* get MAC address */
#define IOCTL_MORSE_GET_MAC_ADDRESS \
    CTL_CODE(FILE_DEVICE_MORSE, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)

/* process CLI command */
#define IOCTL_MORSE_CLI_CMD CTL_CODE(FILE_DEVICE_MORSE, 0x810, METHOD_BUFFERED, FILE_ANY_ACCESS)

#define MAC_ADDRESS_LENGTH  6
#include <pshpack1.h>

typedef struct _MORSE_MAC_ADDRESS
{
    unsigned char address[MAC_ADDRESS_LENGTH];
} MORSE_MAC_ADDRESS;

#include <poppack.h>
