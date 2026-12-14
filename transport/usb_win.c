/*
 * Copyright 2026 Morse Micro
 * SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
 */

/*
 * Windows USB control transport.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winsock2.h>
#include <windows.h>
#include <cfgmgr32.h>
#include <wchar.h>
/* initguid.h has to precede mm_cli.h so its DEFINE_GUID allocates storage here. */
#include <initguid.h>
#pragma pack(push, 8)
#include <iphlpapi.h>
#include <netioapi.h>
#pragma pack(pop)

#include "transport.h"
#include "transport_private.h"

#include "usb_win/mm_cli.h"
#include "usb_win.h"

/* For struct response */
#include "../command.h"
#include "../utilities.h"

static const struct morsectrl_transport_ops win_usb_ops;

static BOOL GetMacByInterfaceName(const CHAR *interfaceName, BYTE *outMacBuffer)
{
    ULONG buflen = 15000;
    PIP_ADAPTER_ADDRESSES addresses;
    BOOL found = FALSE;
    WCHAR interfaceNameW[MAX_PATH] = { 0 };

    if (MultiByteToWideChar(CP_ACP, 0, interfaceName, -1, interfaceNameW, MAX_PATH) == 0)
    {
        mctrl_err("Could not convert interface name: %lu\n", GetLastError());
        return FALSE;
    }

    addresses = (PIP_ADAPTER_ADDRESSES)malloc(buflen);
    if (addresses == NULL)
    {
        return FALSE;
    }

    ULONG ret = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_PREFIX, NULL, addresses, &buflen);
    if (ret == ERROR_BUFFER_OVERFLOW)
    {
        /* A failed realloc must not lose the original block */
        PIP_ADAPTER_ADDRESSES resized = (PIP_ADAPTER_ADDRESSES)realloc(addresses, buflen);

        if (resized == NULL)
        {
            free(addresses);
            return FALSE;
        }
        addresses = resized;
        ret = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_PREFIX, NULL, addresses, &buflen);
    }

    if (ret == NO_ERROR)
    {
        PIP_ADAPTER_ADDRESSES curr = addresses;
        while (curr)
        {
            if (wcscmp(curr->FriendlyName, interfaceNameW) == 0)
            {
                if (curr->PhysicalAddressLength == 6)
                {
                    memcpy(outMacBuffer, curr->PhysicalAddress, 6);
                    found = TRUE;
                    break;
                }
            }
            curr = curr->Next;
        }
    }
    else
    {
        mctrl_err("GetAdaptersAddresses error: %lu\n", ret);
    }

    free(addresses);
    return found;
}

struct usb_win_ctx
{
    HANDLE hnd;
};

struct morsectrl_usb_win_transport
{
    struct morsectrl_transport common;
    struct usb_win_config usb_win_config;
    struct usb_win_ctx usb_win_ctx;
};

/**
 * @brief Given a pointer to a @ref morsectrl_transport instance, return a reference to the
 *        usb_win_config field.
 */
static struct usb_win_config *usb_win_cfg(struct morsectrl_transport *transport)
{
    struct morsectrl_usb_win_transport *usb_win_transport =
        (struct morsectrl_usb_win_transport *)transport;
    return &usb_win_transport->usb_win_config;
}

static struct usb_win_ctx *usb_win_ctx(struct morsectrl_transport *transport)
{
    struct morsectrl_usb_win_transport *usb_win_transport =
        (struct morsectrl_usb_win_transport *)transport;
    return &usb_win_transport->usb_win_ctx;
}

/**
 * @brief Parse the configuration for the USB win interface.
 *
 * @param transport     The transport structure.
 * @param debug         Indicates whether debug print statements are enabled.
 * @param iface_opts    String containing the interface to use. May be NULL.
 * @param cfg_opts      Comma separated string with configuration options.
 * @return              0 on success otherwise relevant error.
 */
static int usb_win_parse(struct morsectrl_transport **transport,
                         bool debug,
                         const char *iface_opts,
                         const char *cfg_opts)
{
    struct usb_win_config *config;

    struct morsectrl_usb_win_transport *usb_win_transport = calloc(1, sizeof(*usb_win_transport));
    if (!usb_win_transport)
    {
        mctrl_err("Transport memory allocation failure\n");
        return -ETRANSNOMEM;
    }

    usb_win_transport->common.debug = debug;
    usb_win_transport->common.tops = &win_usb_ops;
    *transport = &usb_win_transport->common;
    config = usb_win_cfg(*transport);

    /* -i is mandatory; no default interface is applied */
    config->interface_name = iface_opts;

    return 0;
}

static int usb_win_init(struct morsectrl_transport *transport)
{
    struct usb_win_config *config = usb_win_cfg(transport);
    BYTE mac[6];
    PSTR deviceInterfaceList = NULL;
    ULONG deviceInterfaceListLength = 0;

    if (!config->interface_name)
    {
        mctrl_err("No interface specified, use '-i <interface>'\n");
        return -ETRANSNODEV;
    }

    BOOL found = GetMacByInterfaceName(config->interface_name, mac);
    if (!found)
    {
        mctrl_err("Cannot get MAC for interface: %s\n", config->interface_name);
        return -ETRANSNODEV;
    }

    if (CM_Get_Device_Interface_List_Size(&deviceInterfaceListLength,
                                          (LPGUID)&GUID_DEVINTERFACE_MORSE_CONTROL,
                                          NULL,
                                          CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS)
    {
        mctrl_err("Could not size the Morse control device interface list\n");
        return -ETRANSNODEV;
    }

    deviceInterfaceList = (PSTR)malloc(deviceInterfaceListLength);
    if (!deviceInterfaceList)
    {
        return -ETRANSNOMEM;
    }

    if (CM_Get_Device_Interface_List((LPGUID)&GUID_DEVINTERFACE_MORSE_CONTROL,
                                     NULL,
                                     deviceInterfaceList,
                                     deviceInterfaceListLength,
                                     CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS)
    {
        mctrl_err("Could not enumerate the Morse control device interfaces\n");
        free(deviceInterfaceList);
        return -ETRANSNODEV;
    }

    PSTR currentDevicePath = deviceInterfaceList;

    while (*currentDevicePath != '\0')
    {
        HANDLE hDevice = CreateFile(currentDevicePath,
                                    GENERIC_READ | GENERIC_WRITE,
                                    0,
                                    NULL,
                                    OPEN_EXISTING,
                                    0,
                                    NULL);

        /* Skip a device we cannot open */
        if (hDevice != INVALID_HANDLE_VALUE)
        {
            MORSE_MAC_ADDRESS mac_addr = { 0 };
            DWORD bytesReturned = 0;
            BOOL success = DeviceIoControl(hDevice,
                                           IOCTL_MORSE_GET_MAC_ADDRESS,
                                           NULL,
                                           0, /* no input buffer */
                                           &mac_addr,
                                           sizeof(mac_addr),
                                           &bytesReturned,
                                           NULL);
            if (!success)
            {
                mctrl_err("IOCTL_MORSE_GET_MAC_ADDRESS failed with %lu\n", GetLastError());
            }
            else if (memcmp(mac, mac_addr.address, sizeof(mac)) == 0)
            {
                usb_win_ctx(transport)->hnd = hDevice;
                /* do not close handle here */
                free(deviceInterfaceList);
                return ETRANSSUCC;
            }
            CloseHandle(hDevice);
        }
        currentDevicePath += strlen(currentDevicePath) + 1;
    }

    free(deviceInterfaceList);
    return -ETRANSNODEV;
}

/**
 * @brief De-initialise an USB WIN Transport.
 *
 * @param transport The transport structure.
 * @return          0 on success otherwise relevant error.
 */
static int usb_win_deinit(struct morsectrl_transport *transport)
{
    struct usb_win_ctx *ctx = usb_win_ctx(transport);
    if (ctx->hnd)
    {
        CloseHandle(ctx->hnd);
        ctx->hnd = NULL;
    }
    return 0;
}

static int usb_win_write(struct morsectrl_transport *transport,
                         struct morsectrl_transport_buff *req,
                         struct morsectrl_transport_buff *resp)
{
    int status = -ETRANSNODEV;
    struct usb_win_ctx *ctx = usb_win_ctx(transport);
    if (ctx->hnd)
    {
        DWORD bytes_returned = 0;
        BOOL success = DeviceIoControl(ctx->hnd,
                                       IOCTL_MORSE_CLI_CMD,
                                       req->data,
                                       req->data_len,
                                       resp->data,
                                       resp->capacity,
                                       &bytes_returned,
                                       NULL);
        if (!success)
        {
            status = -ETRANSNOTSUP;
            resp->data_len = 0;
        }
        else if (bytes_returned < sizeof(struct response))
        {
            /* A response shorter than the header did not come back from the chip */
            mctrl_err("Command returned %lu bytes, too short for a response header (%zu)\n",
                      bytes_returned,
                      sizeof(struct response));
            status = -ETRANSERR;
            resp->data_len = 0;
        }
        else
        {
            status = ETRANSSUCC;
            resp->data_len = bytes_returned;
        }
    }
    return status;
}

static struct morsectrl_transport_buff *usb_win_alloc(struct morsectrl_transport *transport,
                                                      size_t size)
{
    struct morsectrl_transport_buff *buff;

    if (!transport)
    {
        return NULL;
    }

    if (size == 0)
    {
        return NULL;
    }

    buff = calloc(1, sizeof(*buff));
    if (!buff)
    {
        return NULL;
    }

    buff->capacity = size;
    buff->memblock = calloc(1, buff->capacity);
    if (!buff->memblock)
    {
        free(buff);
        return NULL;
    }
    buff->data = buff->memblock;
    buff->data_len = size;

    return buff;
}

static const struct morsectrl_transport_ops win_usb_ops = {
    .name = "usb_win",
    .description = "The windows control interface",
    .has_reset = false,
    .has_driver = false,
    .parse = usb_win_parse,
    .init = usb_win_init,
    .deinit = usb_win_deinit,
    .write_alloc = usb_win_alloc,
    .read_alloc = usb_win_alloc,
    .send = usb_win_write,
    .reg_read = NULL,
    .reg_write = NULL,
    .mem_read = NULL,
    .mem_write = NULL,
    .raw_read = NULL,
    .raw_write = NULL,
    .raw_read_write = NULL,
    .reset_device = NULL,
    .get_ifname = NULL,
};

REGISTER_TRANSPORT(win_usb_ops);
