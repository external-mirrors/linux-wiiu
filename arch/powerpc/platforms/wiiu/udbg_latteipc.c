// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Nintendo Wii U udbg support (to Starbuck coprocessor, via chipset IPC)
 *
 * Copyright (C) 2022 The linux-wiiu Team
 *
 * Based on arch/powerpc/platforms/embedded6xx/udbgecko_udbg.c
 * Copyright (C) 2008-2009 The GameCube Linux Team
 * Copyright (C) 2008-2009 Albert Herranz
 */

#include <asm/udbg.h>
#include <asm/io.h>
#include <asm/cacheflush.h>
#include <linux/crc32.h>
#include <linux/types.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "latte-ipc.h"

#define WIIU_LOADER_CMD_PRINT 0x01000000

static char* buffer = NULL;
static char* bufferPtr = NULL;
static u32 bufferLength = 0;

/*
 * Flushes the buffer over the IPC.
 * Assumes the buffer is valid and null terminated.
*/

static void latteipc_udbg_flush_unsafe(void) {
	volatile latte_ipc_msg_t msg;
	if (latteipc_get_dma()) {
		msg.command = LT_IPC_CMD_PRINT_LONG;
		msg.buffer = buffer;
		msg.len = bufferPtr - buffer;
		latteipc_starbuck_msg(&msg);
	} else {
		msg.command = LT_IPC_CMD_PRINT_SHORT | (buffer[0] << 16) | (buffer[1] << 8) | (buffer[2]);
		latteipc_starbuck_msg(&msg);
	}
}

/*
 * Flushes the buffer over the IPC.
 * Checks for unsafe buffer before proceeding.
 * **Frees the buffer when done**
*/

static void latteipc_udbg_flush(void) {
	if (!buffer || bufferLength == 0 || bufferPtr < buffer ||
	bufferPtr >= buffer + bufferLength) {
		return;
	}
	// Make sure the buffer is null terminated.
	*bufferPtr = 0;
	latteipc_udbg_flush_unsafe();
	kfree(buffer);
	buffer = NULL;
	bufferPtr = NULL;
	bufferLength = 0;
}

/*
 * Transmits a character.
 * Sends over IPC to linux-loader for printing.
 */
static void latteipc_udbg_putc(char c)
{
	// If no buffer has been allocated, allocate one.
	if (!buffer || bufferLength == 0) {
		if (buffer) {
			kfree(buffer);
		}
		if (latteipc_get_dma()) {
			// Length might change in the future.
			bufferLength = 4096;
		} else {
			bufferLength = 4;
		}
		buffer = kzalloc(bufferLength, GFP_KERNEL);
		if (!buffer) {
			bufferLength = 0;
			return;
		}
		bufferPtr = buffer;
	} else {
		// Do some sanity checks on the buffer pointer.
		if (bufferPtr < buffer || bufferPtr + 1 >= buffer + bufferLength) {
			bufferPtr = buffer;
		}
	}

	// Add a character to the end of the buffer
	*(bufferPtr++) = c;

	// If the next character would extend the pointer past the end
	// of the buffer, flush the buffer.
	if (bufferPtr + 1 >= buffer + bufferLength) {
		*bufferPtr = 0;
		latteipc_udbg_flush_unsafe();
		bufferPtr = buffer;
		memset(buffer, 0, bufferLength);
	}
}

/*
 * Latte IPC udbg support initialization.
 */
void __init latteipc_udbg_init(void)
{
	latteipc_init();

	udbg_putc = latteipc_udbg_putc;
	udbg_printf("latteipc_udbg: ready\n");
}

#ifdef CONFIG_PPC_EARLY_DEBUG_LATTEIPC

void __init udbg_init_latteipc(void)
{
	latteipc_init_early();

	/* Assume a firmware is present, add hooks */
	udbg_putc = latteipc_udbg_putc;
	udbg_flush = latteipc_udbg_flush;
}

#endif /* CONFIG_PPC_EARLY_DEBUG_LATTEIPC */
