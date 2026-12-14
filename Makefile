#
# Copyright 2020-2026 Morse Micro
# SPDX-License-Identifier: GPL-2.0-or-later OR LicenseRef-MorseMicroCommercial
#
# Makefile for the morse-ctrl collection of utilities

# Note: this will default to hiding away the command lines of executed commands to make
#       the console output easier to read.
#       This can be disabled by overriding V to a value other than 0.
V ?= 0

ifeq ($(V),0)
Q = @
endif


override MORSECTRL_VERSION_STRING = "rel_mm8108_2_3_1_2026_Nov_12"
# No default interface for Windows USB; -i is mandatory
ifneq ($(CONFIG_MORSE_TRANS_USB_WIN),1)
DEFAULT_INTERFACE_NAME ?= "wlan0"
endif
PKG_CONFIG ?= pkg-config

# Object files are built here rather than beside their sources, one subdirectory per target
# variant. Set it on the command line to relocate the whole build tree, e.g.
# BUILD_DIR=/tmp/morsectrl-obj. Kept relative by default so buildroot's per-package build
# directory stays self-contained.
BUILD_DIR ?= build

MORSECTRL_CFLAGS_COMMON := $(CFLAGS)
MORSECTRL_CFLAGS_COMMON += -Wall -Werror
MORSECTRL_CFLAGS_COMMON += -DMORSECTRL_VERSION_STRING="\"$(MORSECTRL_VERSION_STRING)\""

# Workaround for build failures under -std=gnu23
MORSECTRL_STD ?= gnu17
MORSECTRL_CFLAGS_COMMON += -std=$(MORSECTRL_STD)
MORSECTRL_CFLAGS += $(MORSECTRL_CFLAGS_COMMON)
ifdef DEFAULT_INTERFACE_NAME
MORSECTRL_CFLAGS += -DDEFAULT_INTERFACE_NAME="\"$(DEFAULT_INTERFACE_NAME)\""
endif
MORSECTRL_LDFLAGS_COMMON := $(LDFLAGS)

DEPS := $(wildcard *.h)
DEPS += $(wildcard */*.h)

STATS_DECODER_SRCS := elf_file_read.c
STATS_DECODER_SRCS += offchip_statistics.c
STATS_DECODER_SRCS += utilities.c
STATS_DECODER_SRCS += stats_decode.c
STATS_DECODER_SRCS += stats_format.c
STATS_DECODER_SRCS += stats_format_regular.c
STATS_DECODER_SRCS += stats_format_json.c

SRCS := morsectrl.c
SRCS += config_file.c
SRCS += elf_file_load.c
SRCS += command.c
SRCS += error_codes.c
SRCS += version.c
SRCS += hw_version.c
SRCS += stats.c
SRCS += channel.c
SRCS += bsscolor.c
SRCS += ampdu.c
SRCS += raw.c
SRCS += health.c
SRCS += cts_self_ps.c
SRCS += long_sleep.c
SRCS += duty_cycle.c
SRCS += coredump.c
SRCS += opclass.c
SRCS += tx_pkt_lifetime_us.c
SRCS += maxampdulen.c
SRCS += macaddr.c
SRCS += reset.c
SRCS += wakeaction.c
SRCS += standby.c
SRCS += mpsw.c
SRCS += dhcpc.c
SRCS += keep_alive.c
SRCS += tcp_keepalive.c
SRCS += vendor_ie.c
SRCS += twt.c
SRCS += cac.c
SRCS += params.c
SRCS += uapsd.c
SRCS += li.c
SRCS += whitelist.c
SRCS += arp_periodic_refresh.c
SRCS += otp.c
SRCS += boardtype.c
SRCS += country_code.c
SRCS += power.c
SRCS += rc_stats.c
SRCS += tx_polar.c
SRCS += medium_eval.c
SRCS += connect.c
SRCS += disconnect.c
SRCS += hmi.c
SRCS += rtc.c
SRCS += gpio.c
SRCS += antenna.c
SRCS += heartbeat.c
SRCS += $(STATS_DECODER_SRCS)

SRCS += transport/transport.c

LIB_SRCS += argtable3/argtable3.c

WIN_LIB_SRCS += win/strsep.c
LINUX_SRCS += gpioctrl.c

LINUX_LDFLAGS_COMMON := -lm
LINUX_LDFLAGS += $(LINUX_LDFLAGS_COMMON)
ifeq ($(CONFIG_MORSE_STATIC),1)
	MORSECTRL_LDFLAGS_COMMON += -static
endif

MORSECTRL_LDFLAGS := $(MORSECTRL_LDFLAGS_COMMON)

WIN_LDFLAGS += -lws2_32

ifeq ($(CONFIG_MORSE_TRANS_USB_WIN),1)
	WIN_LDFLAGS += -liphlpapi
	WIN_LDFLAGS += -lcfgmgr32
endif

ifeq ($(CONFIG_MORSE_TRANS_NL80211),1)
	ifeq ($(CFLAGS),)
		LINUX_CFLAGS += -I${SYSROOT}/usr/include/libnl3
	endif
	ifeq ($(CONFIG_ANDROID),1)
		LINUX_LDFLAGS += -lnl
	else
		LINUX_LDFLAGS += -lnl-3 -lnl-genl-3 -lpthread
	endif
	LINUX_SRCS += transport/nl80211.c
endif

ifeq ($(CONFIG_MORSE_TRANS_UART_SLIP),1)
	SRCS += transport/slip.c
	SRCS += transport/uart_slip.c
	LINUX_SRCS += transport/uart_linux.c
	WIN_SRCS += transport/uart_win.c
endif

ifeq ($(CONFIG_MORSE_TRANS_USB_WIN),1)
	WIN_SRCS += transport/usb_win.c
	WIN_CFLAGS += -DMORSE_TRANS_USB_WIN
endif

ifeq ($(CONFIG_MORSE_TRANS_TCP_SLIP),1)
	SRCS += transport/slip.c
	LINUX_SRCS += transport/tcp_slip.c
endif

ifeq ($(CONFIG_MORSE_TRANS_FTDI_SPI),1)
	SRCS += transport/ftdi_spi.c
	SRCS += transport/sdio_over_spi.c
	LIB_SRCS += transport/libmpsse/source/ftdi_i2c.c
	LIB_SRCS += transport/libmpsse/source/ftdi_infra.c
	LIB_SRCS += transport/libmpsse/source/ftdi_mid.c
	LIB_SRCS += transport/libmpsse/source/ftdi_spi.c
	LIB_SRCS += transport/libmpsse/source/memcpy.c

	MAJOR_VERSION = 1
	MINOR_VERSION = 0
	BUILD_VERSION = 3
	MORSECTRL_CFLAGS += -DFTDIMPSSE_STATIC
	MORSECTRL_CFLAGS += -DENABLE_TRANS_FTDI_SPI
	MORSECTRL_CFLAGS += -DFT_VER_MAJOR=$(MAJOR_VERSION)
	MORSECTRL_CFLAGS += -DFT_VER_MINOR=$(MINOR_VERSION)
	MORSECTRL_CFLAGS += -DFT_VER_BUILD=$(BUILD_VERSION)
	MORSECTRL_CFLAGS += -Itransport/libmpsse/include
	MORSECTRL_CFLAGS += -Itransport/libmpsse/libftd2xx
	MORSECTRL_CFLAGS += -Itransport/libmpsse/source
	MORSECTRL_LDFLAGS += -Wl,--wrap=memcpy

	LINUX_CFLAGS += -D_GNU_SOURCE
	ifeq ($(CONFIG_ANDROID),1)
		LINUX_LDFLAGS += -ldl
	else
		LINUX_LDFLAGS += -lpthread -lrt -ldl
	endif
endif

ifeq ($(CONFIG_MORSE_TRANS_OFFLINE),1)
	SRCS += transport/offline.c
endif

# by default, enable USB. But force it to disable if Windows or Android.
CONFIG_MORSE_USB ?= 1
ifeq ($(CONFIG_ANDROID),1)
	CONFIG_MORSE_USB = 0
endif
ifeq ($(MORSE_WIN_BUILD),1)
	CONFIG_MORSE_USB = 0
endif

ifeq ($(CONFIG_MORSE_USB),1)
LINUX_SRCS += usb.c

ifneq (,$(shell which $(PKG_CONFIG)))
	LINUX_CFLAGS  += $(shell $(PKG_CONFIG) --cflags libusb-1.0)
	LINUX_LDFLAGS += $(shell $(PKG_CONFIG) --libs libusb-1.0)
else
	LINUX_LDFLAGS += -lusb-1.0
endif
endif

# Set Windows Vista as the minimum supported windows version
WIN_CFLAGS += -DMORSE_WIN_BUILD -D__USE_MINGW_ANSI_STDIO -D_WIN32_WINNT=0x0600
WIN_CC ?= x86_64-w64-mingw32-gcc

SRCS += $(LIB_SRCS)
WIN_SRCS += $(WIN_LIB_SRCS)
LINUX_SRCS += $(LINUX_LIB_SRCS)

# Decorate inclusions of other targets for make_code_release.py


MORSE_CLI_CFLAGS = $(MORSECTRL_CFLAGS)
MORSE_CLI_LDFLAGS = $(MORSECTRL_LDFLAGS)

MORSE_CLI_CFLAGS += -DMORSE_CLIENT

all: morse_cli

# As noted in transport.c, the default transport is the first transport linked. Therefore we
# put LINUX_SRCS before SRCS so that nl80211 has higher priority.
CLIENT_OBJS = $(patsubst %.c, $(BUILD_DIR)/cli/%.o, $(LINUX_SRCS) $(SRCS))
CLIENT_OBJS_WIN = $(patsubst %.c, $(BUILD_DIR)/cli_win/%.o, $(SRCS) $(WIN_SRCS))

$(BUILD_DIR)/cli/%.o: %.c $(DEPS) Makefile
	@echo Compiling $<
	$(Q) mkdir -p $(@D)
	$(Q) $(CC) $(MORSE_CLI_CFLAGS) $(LINUX_CFLAGS) -c -o $@ $<

morse_cli: $(CLIENT_OBJS)
	@echo Linking $@
	$(Q) $(CC) $(MORSE_CLI_CFLAGS) $(LINUX_CFLAGS) -o $@ $^ \
		$(MORSE_CLI_LDFLAGS) $(LINUX_LDFLAGS)


$(BUILD_DIR)/cli_win/%.o: %.c $(DEPS) Makefile
	@echo Compiling $<
	$(Q) mkdir -p $(@D)
	$(Q) $(WIN_CC) $(MORSE_CLI_CFLAGS) $(WIN_CFLAGS) -c -o $@ $<

# Name the PE binary explicitly; the mingw gcc driver would otherwise append .exe
MORSE_CLI_WIN_BIN := morse_cli.exe

# Alias for the binary target, so make can skip the link when nothing changed
.PHONY: morse_cli_win
morse_cli_win: $(MORSE_CLI_WIN_BIN)

$(MORSE_CLI_WIN_BIN): $(CLIENT_OBJS_WIN)
	@echo Linking $@
	$(Q) $(WIN_CC) $(MORSE_CLI_CFLAGS) $(WIN_CFLAGS) -o $@ $^ \
		$(MORSE_CLI_LDFLAGS) $(WIN_LDFLAGS)

install_cli:
	@echo Installing morse_cli to /usr/bin
	$(Q) cp morse_cli /usr/bin

# morsectrl-pipeline.sh runs "make -j clean all morse_cli_win", and make builds goals in
# parallel, so clean's rm -rf can race the compiles that are creating object directories.
# Serialise only that mixed case; a plain "make -j all" keeps full parallelism.
ifneq (,$(filter clean,$(MAKECMDGOALS)))
ifneq (1,$(words $(MAKECMDGOALS)))
.NOTPARALLEL:
endif
endif

clean:
	rm -rf morsectrl morse_cli morse_stats_decoder *.exe output $(BUILD_DIR)

