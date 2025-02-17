// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Nintendo Wii U LatteIPC support code
 *
 * Copyright (C) 2024 The linux-wiiu Team
 */

#include <mm/mmu_decl.h>

#include <linux/mutex.h>
#include <linux/io.h>
#include <linux/interrupt.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/types.h>
#include <linux/random.h>
#include <linux/crc32.h>
#include <linux/string.h>
#include <asm/cacheflush.h>
#include <asm/prom.h>
#include <asm/fixmap.h>
#include <asm/udbg.h>

#include "latte-ipc.h"

typedef struct __attribute__((packed)) {
	__be32 ppcmsg;		/* Any-purpose u32 mailbox (""ppc side"") */
	__be32 ppcctrl;		/* Control+flags (ppc side) */
	__be32 iopmsg;		/* Any-purpose u32 mailbox (""ppc side"") */
	__be32 iopctrl;		/* Control+flags (iop side, but we can still access it) */
} lt_ipc_t;

#define LT_MMIO_BASE ((phys_addr_t)0x0d800000)
#define LT_IPC_PPCMSG 0x00
#define LT_IPC_PPCCTRL 0x04
#define LT_IPC_IOPMSG 0x08

#define LT_IPC_PPCCTRL_X1  0x01
#define LT_IPC_PPCCTRL_Y1  0x04
#define LT_IPC_PPCCTRL_IY1 0x10
#define LT_IPC_IOPCTRL_Y1  0x01

// todo: convert wood to lt_ipc_t
static void __iomem *latteipc_io_wood_base;
static DEFINE_PER_CPU(lt_ipc_t *, latteipc_io_latte);

static bool dmaEnabled = false;
static bool dmaAttempted = false;
#ifdef CONFIG_SMP
static struct mutex ipc_lock;
#endif
// Currently there are no optional features implemented,
// but this may change in the future.
// static u32 dmaVersionMask = 0;

/*
 * Converts a Latte IPC response to human readable text.
*/

void latteipc_format_response(char* buf, size_t len, u32 response) {
	bool error = false;

	if (!buf) {
		return;
	}

	if (len == 0) {
		return;
	}

	if (response == 0) {
		strscpy(buf, "Null Response!", len);
		return;
	}

	switch (response & 0xFF000000) {
		case LT_IPC_RES_OK:
			strscpy(buf, "Ok", len);
			break;
		case LT_IPC_RES_ERR_ESPRESSO:
			strscpy(buf, "Espresso: ", len);
			error = true;
			break;
		case LT_IPC_RES_ERR_STARBUCK:
			strscpy(buf, "Starbuck: ", len);
			error = true;
			break;
		case LT_IPC_RES_NONE:
		default:
			strscpy(buf, "No or Invalid Response!", len);
			return;
	}
	if (response & 0x00FFFFFF) {
		if (!error) {
			strlcat(buf, ", but! ", len);
		}
		switch (response & 0x00FFFFFF) {
			case LT_IPC_INVALID_MSG_POINTER:
				strlcat(buf, "An invalid message pointer was provided", len);
				break;
			case LT_IPC_INVALID_BUFFER:
				strlcat(buf, "An invalid pointer was provided for the buffer field", len);
				break;
			case LT_IPC_INVALID_CHALLENGE_RESPONSE:
				strlcat(buf, "An invalid challenge response was provided during the DMA handshake", len);
				break;
			case LT_IPC_NOT_A_CHALLENGE:
				strlcat(buf, "The command following a DMA enable request was not a DMA challenge", len);
				break;
			case LT_IPC_DMA_NOT_ENABLED:
				strlcat(buf, "A command requiring DMA was sent without DMA being enabled", len);
				break;
			case LT_IPC_BAD_CHECKSUM:
				strlcat(buf, "The message's checksum was invalid", len);
				break;
			case LT_IPC_NO_COMMAND:
				strlcat(buf, "No command was actually sent; command field was null", len);
				break;
			case LT_IPC_INVALID_COMMAND:
				strlcat(buf, "The command sent was invalid", len);
				break;
			case LT_IPC_DEPRECATED:
				strlcat(buf, "The command sent is deprecated and should not be used", len);
				break;
			case LT_IPC_SEND_ERROR:
				strlcat(buf, "An error occured while sending the command", len);
				break;
			default:
				strlcat(buf, "An unknown or invalid error code was provided", len);
				break;
		}
		strlcat(buf, ".", len);
	}
}

/*
 * Sends a message to the Starbuck. This uses the legacy/Wood IPC, since we're keeping the per-core IPCs for ourselves.
 * Returns the response from Starbuck (if any).
 */
u32 latteipc_starbuck_msg(volatile latte_ipc_msg_t* msg) {
	// Make sure a message to send was actually provided.
	if (!msg) {
		return LT_IPC_RES_ERR_ESPRESSO | LT_IPC_INVALID_MSG_POINTER;
	}

	void __iomem *ppcmsg_reg = latteipc_io_wood_base + LT_IPC_PPCMSG;
	void __iomem *ppcctrl_reg = latteipc_io_wood_base + LT_IPC_PPCCTRL;
	void __iomem *iopmsg_reg = latteipc_io_wood_base + LT_IPC_IOPMSG;

#ifdef CONFIG_SMP
	mutex_lock(&ipi_lock);
#endif

	if (dmaEnabled) {
		// If the message being sent is a DMA mode only one, flush its buffer to RAM
		if ((msg->command & 0xFF000000) == 0xFF000000) {
			// Make sure that the buffer is actually initialized.
			if (!msg->buffer) {
				return LT_IPC_RES_ERR_ESPRESSO | LT_IPC_INVALID_BUFFER;
			}
			flush_dcache_range((unsigned long)msg->buffer, ((unsigned long)msg->buffer) + msg->len);
			msg->buffer = (void*)virt_to_phys(msg->buffer);
		}
		msg->checksum = crc32_le(~0, (char*)msg, sizeof(latte_ipc_msg_t) - 4);
		flush_dcache_range((unsigned long) msg, (unsigned long) msg + sizeof(latte_ipc_msg_t));
		// Send the message via DMA. (Tell Starbuck where to look.)
		out_be32(ppcmsg_reg, virt_to_phys(msg));
	} else {
		// DMA only messages (ones that use the buffer field) can only be sent in DMA mode.
		if ((msg->command & 0xFF000000) == 0xFF000000) {
			return LT_IPC_RES_ERR_ESPRESSO | LT_IPC_DMA_NOT_ENABLED;
		}
		// Send a message via the old slow mode.
		// (The command field of the message is identical to the old msg argument.)
		out_be32(ppcmsg_reg, msg->command);
	}

	out_be32(ppcctrl_reg, LT_IPC_PPCCTRL_X1);
	flush_dcache_range((unsigned long) ppcmsg_reg, ((unsigned long) ppcmsg_reg) + 8);

	do {
		invalidate_dcache_range((unsigned long)iopmsg_reg, ((unsigned long)iopmsg_reg) + 8);
	} while (in_be32(ppcctrl_reg) & LT_IPC_PPCCTRL_X1);

#ifdef CONFIG_SMP
	mutex_unlock(&ipc_lock);
#endif

	// Return the response from Starbuck (if any).
	return in_be32(iopmsg_reg);
}

/*
 * Perform the fast mode enable handshake.
*/

void latteipc_dma_enable(void) {
	/*
	 * Handshake protocol:
	 * PPC sends a slow message requesting to enable fast mode with 3 random bytes attached.
	 * Starbuck sends an "RES_OK" response along with 3 new random bytes.
	 * PPC sends a fast message of type "CHALLENGE"
	 * with the buffer field pointing to a buffer containing its random bytes,
	 * XORed with Starbuck's.
	 * Once Starbuck sees this, it sends a "RES_OK" response
	 * with the contents of the buffer attached.
	 * At this point, both sides agree to use fast mode.
	 * If the next command after "CMD_ENABLE_DMA" is not "CMD_DMA_CHALLENGE",
	 * the handshake will fail.
	*/

	if (!dmaAttempted) {
		dmaAttempted = true;
		volatile char rand[3];
		u32 response;
		get_random_bytes((char*)rand, sizeof(rand));

		// Attempt to enable fast mode.
		volatile latte_ipc_msg_t msg = {LT_IPC_CMD_ENABLE_DMA | (rand[0] << 16) | (rand[1] << 8) | (rand[2])};
		response = latteipc_starbuck_msg(&msg);

		// If the response is not RES_OK, return.
		if ((response & 0xFF000000) != LT_IPC_RES_OK) {
			char buf[256];
			latteipc_format_response(buf, sizeof(buf), response);
			printk("%s: Fast mode handshake failed!\n", __func__);
			printk("%s: \"%s\"\n", __func__, buf);
			return;
		}

		// Send the challenge
		dmaEnabled = true;
		rand[0] ^= (response & 0x00FF0000) >> 16;
		rand[1] ^= (response & 0x0000FF00) >> 8;
		rand[2] ^= (response & 0x000000FF);
		msg.command = LT_IPC_CMD_DMA_CHALLENGE;
		msg.buffer = (void*)rand;
		msg.len = 3;
		response = latteipc_starbuck_msg(&msg);

		// If Starbuck responds correctly, enable DMA.
		if (response == (LT_IPC_RES_OK | (rand[0] << 16) | (rand[1] << 8) | (rand[2]))) {
			printk("%s: Fast mode handshake succeeded!\n", __func__);
		} else {
			dmaEnabled = false;
			char buf[256];
			latteipc_format_response(buf, sizeof(buf), response);
			printk("%s: Fast mode handshake failed!\n", __func__);
			printk("%s: \"%s\"\n", __func__, buf);
		}
	}
}

/*
 * Maps and initialises the IPC controller hardware.
 */
static void __init latteipc_setup_ipc_dev(struct device_node *np)
{
	void __iomem *wood_io_base, *latte_io_base = NULL;
	phys_addr_t wood_paddr, latte_paddr;
	const unsigned int *reg;
	int reg_len;
	unsigned cpu;

	reg = of_get_property(np, "reg", &reg_len);
	if (!reg || reg_len != sizeof(reg[0]) * 4) {
		pr_err("%s: incorrect reg on latte-ipc node!\n", __func__);
		goto out;
	}

	wood_paddr = of_translate_address(np, &reg[0]);
	latte_paddr = of_translate_address(np, &reg[2]);
	if (!wood_paddr || !latte_paddr) {
		pr_err("%s: couldn't map registers!\n", __func__);
		goto out;
	}

	wood_io_base = ioremap(wood_paddr, reg[1]);
	latte_io_base = ioremap(latte_paddr, reg[3]);
	if (!wood_io_base || !latte_io_base) {
		pr_err("%s: couldn't map registers!\n", __func__);
		goto out;
	}

	// only commit once we have good ones
	latteipc_io_wood_base = wood_io_base;

	for_each_present_cpu(cpu) {
		lt_ipc_t **ipc = per_cpu_ptr(&latteipc_io_latte, cpu);

		//Compute pic address
		*ipc = latte_io_base + (sizeof(lt_ipc_t) * cpu);
		pr_info("latte ipc for cpu %u at %08X (%08x)\n", cpu, (unsigned)*ipc, latte_paddr + (sizeof(lt_ipc_t) * cpu));
	}

	latteipc_dma_enable();

out:
	return;
}

/*
 * Latte IPC support initialization.
 */
void __init latteipc_init(void)
{
	struct device_node *np;

	if (latteipc_io_wood_base)
		udbg_printf("%s: early -> final\n", __func__);

	np = of_find_compatible_node(NULL, NULL, "nintendo,latte-ipc");
	if (!np) {
		udbg_printf("%s: IPC node not found\n", __func__);
		goto out;
	}

	latteipc_setup_ipc_dev(np);

	of_node_put(np);
out:
	return;
}

/*
 * Check whether the latte IPC is operating in the new DMA mode or the old PIO mode.
*/
bool latteipc_get_dma(void) {
	return dmaEnabled;
}

#ifdef CONFIG_PPC_EARLY_DEBUG_LATTEIPC

/*
 * Initialise latteipc early, to support udbg bootconsole on Starbuck.
 */
void __init latteipc_init_early(void)
{
	/*
	 * At this point we have a BAT already setup that enables I/O
	 * to the IPC hardware.
	 *
	 * The BAT uses a virtual address range reserved at the fixmap.
	 * This must match the virtual address configured in
	 * head_32.S:setup_latteipc_bat().
	 */
	latteipc_io_wood_base = (void __iomem *)__fix_to_virt(FIX_EARLY_DEBUG_BASE);

	/*
	 * Prepare again the same BAT for MMU_init.
	 * This allows udbg I/O to continue working after the MMU is
	 * turned on for real.
	 * It is safe to continue using the same virtual address as it is
	 * a reserved fixmap area.
	 */
	setbat(1, (unsigned long)latteipc_io_wood_base, LT_MMIO_BASE, 128 * 1024,
	       PAGE_KERNEL_NCG);

	latteipc_dma_enable();
}

#endif /* CONFIG_PPC_EARLY_DEBUG_LATTEIPC */
