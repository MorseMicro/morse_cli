/*
 * Copyright 2026 Morse Micro
 * SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
 */

#include <errno.h>
#include <stddef.h>
#include <string.h>

#include "error_codes.h"
#include "morse_error.h"
#include "portable_endian.h"
#include "utilities.h"

struct error_code_name
{
    int code;
    const char *name;
};

#define ERRNO_NAME_ENTRY(_name) { -(_name), #_name }

static enum morse_cmd_error_source tracked_error_source;
static int tracked_error_code;

static const struct error_code_name linux_errno_names[] = {
#ifdef EPERM
    ERRNO_NAME_ENTRY(EPERM),
#endif
#ifdef ENOENT
    ERRNO_NAME_ENTRY(ENOENT),
#endif
#ifdef ESRCH
    ERRNO_NAME_ENTRY(ESRCH),
#endif
#ifdef EINTR
    ERRNO_NAME_ENTRY(EINTR),
#endif
#ifdef EIO
    ERRNO_NAME_ENTRY(EIO),
#endif
#ifdef ENXIO
    ERRNO_NAME_ENTRY(ENXIO),
#endif
#ifdef E2BIG
    ERRNO_NAME_ENTRY(E2BIG),
#endif
#ifdef ENOEXEC
    ERRNO_NAME_ENTRY(ENOEXEC),
#endif
#ifdef EBADF
    ERRNO_NAME_ENTRY(EBADF),
#endif
#ifdef ECHILD
    ERRNO_NAME_ENTRY(ECHILD),
#endif
#ifdef EAGAIN
    ERRNO_NAME_ENTRY(EAGAIN),
#endif
#ifdef ENOMEM
    ERRNO_NAME_ENTRY(ENOMEM),
#endif
#ifdef EACCES
    ERRNO_NAME_ENTRY(EACCES),
#endif
#ifdef EFAULT
    ERRNO_NAME_ENTRY(EFAULT),
#endif
#ifdef ENOTBLK
    ERRNO_NAME_ENTRY(ENOTBLK),
#endif
#ifdef EBUSY
    ERRNO_NAME_ENTRY(EBUSY),
#endif
#ifdef EEXIST
    ERRNO_NAME_ENTRY(EEXIST),
#endif
#ifdef EXDEV
    ERRNO_NAME_ENTRY(EXDEV),
#endif
#ifdef ENODEV
    ERRNO_NAME_ENTRY(ENODEV),
#endif
#ifdef ENOTDIR
    ERRNO_NAME_ENTRY(ENOTDIR),
#endif
#ifdef EISDIR
    ERRNO_NAME_ENTRY(EISDIR),
#endif
#ifdef EINVAL
    ERRNO_NAME_ENTRY(EINVAL),
#endif
#ifdef ENFILE
    ERRNO_NAME_ENTRY(ENFILE),
#endif
#ifdef EMFILE
    ERRNO_NAME_ENTRY(EMFILE),
#endif
#ifdef ENOTTY
    ERRNO_NAME_ENTRY(ENOTTY),
#endif
#ifdef ETXTBSY
    ERRNO_NAME_ENTRY(ETXTBSY),
#endif
#ifdef EFBIG
    ERRNO_NAME_ENTRY(EFBIG),
#endif
#ifdef ENOSPC
    ERRNO_NAME_ENTRY(ENOSPC),
#endif
#ifdef ESPIPE
    ERRNO_NAME_ENTRY(ESPIPE),
#endif
#ifdef EROFS
    ERRNO_NAME_ENTRY(EROFS),
#endif
#ifdef EMLINK
    ERRNO_NAME_ENTRY(EMLINK),
#endif
#ifdef EPIPE
    ERRNO_NAME_ENTRY(EPIPE),
#endif
#ifdef EDOM
    ERRNO_NAME_ENTRY(EDOM),
#endif
#ifdef ERANGE
    ERRNO_NAME_ENTRY(ERANGE),
#endif
#ifdef EDEADLK
    ERRNO_NAME_ENTRY(EDEADLK),
#endif
#ifdef ENAMETOOLONG
    ERRNO_NAME_ENTRY(ENAMETOOLONG),
#endif
#ifdef ENOLCK
    ERRNO_NAME_ENTRY(ENOLCK),
#endif
#ifdef ENOSYS
    ERRNO_NAME_ENTRY(ENOSYS),
#endif
#ifdef ENOTEMPTY
    ERRNO_NAME_ENTRY(ENOTEMPTY),
#endif
#ifdef ELOOP
    ERRNO_NAME_ENTRY(ELOOP),
#endif
#ifdef EWOULDBLOCK
    ERRNO_NAME_ENTRY(EWOULDBLOCK),
#endif
#ifdef ENOMSG
    ERRNO_NAME_ENTRY(ENOMSG),
#endif
#ifdef EIDRM
    ERRNO_NAME_ENTRY(EIDRM),
#endif
#ifdef ECHRNG
    ERRNO_NAME_ENTRY(ECHRNG),
#endif
#ifdef EL2NSYNC
    ERRNO_NAME_ENTRY(EL2NSYNC),
#endif
#ifdef EL3HLT
    ERRNO_NAME_ENTRY(EL3HLT),
#endif
#ifdef EL3RST
    ERRNO_NAME_ENTRY(EL3RST),
#endif
#ifdef ELNRNG
    ERRNO_NAME_ENTRY(ELNRNG),
#endif
#ifdef EUNATCH
    ERRNO_NAME_ENTRY(EUNATCH),
#endif
#ifdef ENOCSI
    ERRNO_NAME_ENTRY(ENOCSI),
#endif
#ifdef EL2HLT
    ERRNO_NAME_ENTRY(EL2HLT),
#endif
#ifdef EBADE
    ERRNO_NAME_ENTRY(EBADE),
#endif
#ifdef EBADR
    ERRNO_NAME_ENTRY(EBADR),
#endif
#ifdef EXFULL
    ERRNO_NAME_ENTRY(EXFULL),
#endif
#ifdef ENOANO
    ERRNO_NAME_ENTRY(ENOANO),
#endif
#ifdef EBADRQC
    ERRNO_NAME_ENTRY(EBADRQC),
#endif
#ifdef EBADSLT
    ERRNO_NAME_ENTRY(EBADSLT),
#endif
#ifdef EDEADLOCK
    ERRNO_NAME_ENTRY(EDEADLOCK),
#endif
#ifdef EBFONT
    ERRNO_NAME_ENTRY(EBFONT),
#endif
#ifdef ENOSTR
    ERRNO_NAME_ENTRY(ENOSTR),
#endif
#ifdef ENODATA
    ERRNO_NAME_ENTRY(ENODATA),
#endif
#ifdef ETIME
    ERRNO_NAME_ENTRY(ETIME),
#endif
#ifdef ENOSR
    ERRNO_NAME_ENTRY(ENOSR),
#endif
#ifdef ENONET
    ERRNO_NAME_ENTRY(ENONET),
#endif
#ifdef ENOPKG
    ERRNO_NAME_ENTRY(ENOPKG),
#endif
#ifdef EREMOTE
    ERRNO_NAME_ENTRY(EREMOTE),
#endif
#ifdef ENOLINK
    ERRNO_NAME_ENTRY(ENOLINK),
#endif
#ifdef EADV
    ERRNO_NAME_ENTRY(EADV),
#endif
#ifdef ESRMNT
    ERRNO_NAME_ENTRY(ESRMNT),
#endif
#ifdef ECOMM
    ERRNO_NAME_ENTRY(ECOMM),
#endif
#ifdef EPROTO
    ERRNO_NAME_ENTRY(EPROTO),
#endif
#ifdef EMULTIHOP
    ERRNO_NAME_ENTRY(EMULTIHOP),
#endif
#ifdef EDOTDOT
    ERRNO_NAME_ENTRY(EDOTDOT),
#endif
#ifdef EBADMSG
    ERRNO_NAME_ENTRY(EBADMSG),
#endif
#ifdef EOVERFLOW
    ERRNO_NAME_ENTRY(EOVERFLOW),
#endif
#ifdef ENOTUNIQ
    ERRNO_NAME_ENTRY(ENOTUNIQ),
#endif
#ifdef EBADFD
    ERRNO_NAME_ENTRY(EBADFD),
#endif
#ifdef EREMCHG
    ERRNO_NAME_ENTRY(EREMCHG),
#endif
#ifdef ELIBACC
    ERRNO_NAME_ENTRY(ELIBACC),
#endif
#ifdef ELIBBAD
    ERRNO_NAME_ENTRY(ELIBBAD),
#endif
#ifdef ELIBSCN
    ERRNO_NAME_ENTRY(ELIBSCN),
#endif
#ifdef ELIBMAX
    ERRNO_NAME_ENTRY(ELIBMAX),
#endif
#ifdef ELIBEXEC
    ERRNO_NAME_ENTRY(ELIBEXEC),
#endif
#ifdef EILSEQ
    ERRNO_NAME_ENTRY(EILSEQ),
#endif
#ifdef ERESTART
    ERRNO_NAME_ENTRY(ERESTART),
#endif
#ifdef ESTRPIPE
    ERRNO_NAME_ENTRY(ESTRPIPE),
#endif
#ifdef EUSERS
    ERRNO_NAME_ENTRY(EUSERS),
#endif
#ifdef ENOTSOCK
    ERRNO_NAME_ENTRY(ENOTSOCK),
#endif
#ifdef EDESTADDRREQ
    ERRNO_NAME_ENTRY(EDESTADDRREQ),
#endif
#ifdef EMSGSIZE
    ERRNO_NAME_ENTRY(EMSGSIZE),
#endif
#ifdef EPROTOTYPE
    ERRNO_NAME_ENTRY(EPROTOTYPE),
#endif
#ifdef ENOPROTOOPT
    ERRNO_NAME_ENTRY(ENOPROTOOPT),
#endif
#ifdef EPROTONOSUPPORT
    ERRNO_NAME_ENTRY(EPROTONOSUPPORT),
#endif
#ifdef ESOCKTNOSUPPORT
    ERRNO_NAME_ENTRY(ESOCKTNOSUPPORT),
#endif
#ifdef EOPNOTSUPP
    ERRNO_NAME_ENTRY(EOPNOTSUPP),
#endif
#ifdef EPFNOSUPPORT
    ERRNO_NAME_ENTRY(EPFNOSUPPORT),
#endif
#ifdef EAFNOSUPPORT
    ERRNO_NAME_ENTRY(EAFNOSUPPORT),
#endif
#ifdef EADDRINUSE
    ERRNO_NAME_ENTRY(EADDRINUSE),
#endif
#ifdef EADDRNOTAVAIL
    ERRNO_NAME_ENTRY(EADDRNOTAVAIL),
#endif
#ifdef ENETDOWN
    ERRNO_NAME_ENTRY(ENETDOWN),
#endif
#ifdef ENETUNREACH
    ERRNO_NAME_ENTRY(ENETUNREACH),
#endif
#ifdef ENETRESET
    ERRNO_NAME_ENTRY(ENETRESET),
#endif
#ifdef ECONNABORTED
    ERRNO_NAME_ENTRY(ECONNABORTED),
#endif
#ifdef ECONNRESET
    ERRNO_NAME_ENTRY(ECONNRESET),
#endif
#ifdef ENOBUFS
    ERRNO_NAME_ENTRY(ENOBUFS),
#endif
#ifdef EISCONN
    ERRNO_NAME_ENTRY(EISCONN),
#endif
#ifdef ENOTCONN
    ERRNO_NAME_ENTRY(ENOTCONN),
#endif
#ifdef ESHUTDOWN
    ERRNO_NAME_ENTRY(ESHUTDOWN),
#endif
#ifdef ETOOMANYREFS
    ERRNO_NAME_ENTRY(ETOOMANYREFS),
#endif
#ifdef ETIMEDOUT
    ERRNO_NAME_ENTRY(ETIMEDOUT),
#endif
#ifdef ECONNREFUSED
    ERRNO_NAME_ENTRY(ECONNREFUSED),
#endif
#ifdef EHOSTDOWN
    ERRNO_NAME_ENTRY(EHOSTDOWN),
#endif
#ifdef EHOSTUNREACH
    ERRNO_NAME_ENTRY(EHOSTUNREACH),
#endif
#ifdef EALREADY
    ERRNO_NAME_ENTRY(EALREADY),
#endif
#ifdef EINPROGRESS
    ERRNO_NAME_ENTRY(EINPROGRESS),
#endif
#ifdef ESTALE
    ERRNO_NAME_ENTRY(ESTALE),
#endif
#ifdef EUCLEAN
    ERRNO_NAME_ENTRY(EUCLEAN),
#endif
#ifdef ENOTNAM
    ERRNO_NAME_ENTRY(ENOTNAM),
#endif
#ifdef ENAVAIL
    ERRNO_NAME_ENTRY(ENAVAIL),
#endif
#ifdef EISNAM
    ERRNO_NAME_ENTRY(EISNAM),
#endif
#ifdef EREMOTEIO
    ERRNO_NAME_ENTRY(EREMOTEIO),
#endif
#ifdef EDQUOT
    ERRNO_NAME_ENTRY(EDQUOT),
#endif
#ifdef ENOMEDIUM
    ERRNO_NAME_ENTRY(ENOMEDIUM),
#endif
#ifdef EMEDIUMTYPE
    ERRNO_NAME_ENTRY(EMEDIUMTYPE),
#endif
#ifdef ECANCELED
    ERRNO_NAME_ENTRY(ECANCELED),
#endif
#ifdef ENOKEY
    ERRNO_NAME_ENTRY(ENOKEY),
#endif
#ifdef EKEYEXPIRED
    ERRNO_NAME_ENTRY(EKEYEXPIRED),
#endif
#ifdef EKEYREVOKED
    ERRNO_NAME_ENTRY(EKEYREVOKED),
#endif
#ifdef EKEYREJECTED
    ERRNO_NAME_ENTRY(EKEYREJECTED),
#endif
#ifdef EOWNERDEAD
    ERRNO_NAME_ENTRY(EOWNERDEAD),
#endif
#ifdef ENOTRECOVERABLE
    ERRNO_NAME_ENTRY(ENOTRECOVERABLE),
#endif
#ifdef ERFKILL
    ERRNO_NAME_ENTRY(ERFKILL),
#endif
#ifdef EHWPOISON
    ERRNO_NAME_ENTRY(EHWPOISON),
#endif
};

void morse_cmd_error_source_set(enum morse_cmd_error_source source, int error_code)
{
    tracked_error_source = source;
    tracked_error_code = error_code;
}

static const char *get_error_code_name(const struct error_code_name *names,
                                       size_t count,
                                       int error_code)
{
    size_t i;

    for (i = 0; i < count; i++)
    {
        if (names[i].code == error_code)
        {
            return names[i].name;
        }
    }

    return NULL;
}

const char *morse_cmd_error_code_name(int error_code, bool from_response)
{
    int code = error_code;

    if (code > 0)
    {
        code = -code;
    }

    if (from_response)
    {
        return morse_cmd_error_name(code);
    }

    return get_error_code_name(linux_errno_names, MORSE_ARRAY_SIZE(linux_errno_names), code);
}

const char *morse_cmd_error_code_desc(int error_code, bool from_response)
{
    int code = error_code;

    if (code > 0)
    {
        code = -code;
    }

    if (from_response)
    {
        return morse_cmd_error_description(code);
    }

    if (get_error_code_name(linux_errno_names, MORSE_ARRAY_SIZE(linux_errno_names), code))
    {
        return strerror(-code);
    }

    return NULL;
}

enum morse_cmd_error_source morse_cmd_error_code_source(int error_code)
{
    if (error_code == tracked_error_code)
    {
        return tracked_error_source;
    }
    else
    {
        return MORSE_CMD_ERROR_SOURCE_NONE;
    }
}

const char *morse_cmd_error_source_name(enum morse_cmd_error_source source)
{
    switch (source)
    {
        case MORSE_CMD_ERROR_SOURCE_FIRMWARE:
            return "firmware";
        case MORSE_CMD_ERROR_SOURCE_DRIVER:
            return "driver";
        case MORSE_CMD_ERROR_SOURCE_KERNEL:
            return "kernel";
        case MORSE_CMD_ERROR_SOURCE_TRANSPORT:
            return "transport";
        case MORSE_CMD_ERROR_SOURCE_NONE:
        default:
            return NULL;
    }
}
