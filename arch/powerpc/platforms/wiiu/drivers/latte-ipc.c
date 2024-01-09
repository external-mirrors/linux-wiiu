// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Nintendo Wii U
 *
 * Copyright (C) 2024 The linux-wiiu Team
 */

#include <mm/mmu_decl.h>

#include <linux/io.h>
#include <asm/prom.h>
#include <asm/fixmap.h>
#include <asm/udbg.h>

#define LT_MMIO_BASE ((phys_addr_t)0x0d800000)
#define LT_IPC_PPCMSG 0x00
#define LT_IPC_PPCCTRL 0x04
#define LT_IPC_PPCCTRL_X1 0x01

void __iomem *latteipc_io_base;

/*
 * Sends a message to the Starbuck. This uses the legacy/Wood IPC, since we're keeping the per-core IPCs for ourselves.
 */
void latteipc_starbuck_msg(u32 msg) {
	void __iomem *ppcmsg_reg = latteipc_io_base + LT_IPC_PPCMSG;
	void __iomem *ppcctrl_reg = latteipc_io_base + LT_IPC_PPCCTRL;

	out_be32(ppcmsg_reg, msg);
	out_be32(ppcctrl_reg, LT_IPC_PPCCTRL_X1);

	while (in_be32(ppcctrl_reg) & LT_IPC_PPCCTRL_X1)
		barrier();
}

/*
 * Retrieves and prepares the virtual address needed to access the hardware.
 */
static void __init __iomem *latteipc_setup_ipc_io_base(struct device_node *np)
{
	void __iomem *ipc_io_base = NULL;
	phys_addr_t paddr;
	const unsigned int *reg;

	reg = of_get_property(np, "reg", NULL);
	if (reg) {
		paddr = of_translate_address(np, reg);
		if (paddr)
			ipc_io_base = ioremap(paddr, reg[1]);
	}
	return ipc_io_base;
}

/*
 * Latte IPC support initialization.
 */
void __init latteipc_init(void)
{
	struct device_node *np;
	void __iomem *ipc_io_base;

	if (latteipc_io_base)
		udbg_printf("%s: early -> final\n", __func__);

	np = of_find_compatible_node(NULL, NULL, "nintendo,latte-ipc");
	if (!np) {
		udbg_printf("%s: IPC node not found\n", __func__);
		goto out;
	}

	ipc_io_base = latteipc_setup_ipc_io_base(np);
	if (!ipc_io_base) {
		udbg_printf("%s: failed to setup IPC io base\n", __func__);
		goto done;
	}

done:
	of_node_put(np);
out:
	return;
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
	latteipc_io_base = (void __iomem *)__fix_to_virt(FIX_EARLY_DEBUG_BASE);

	/*
	 * Prepare again the same BAT for MMU_init.
	 * This allows udbg I/O to continue working after the MMU is
	 * turned on for real.
	 * It is safe to continue using the same virtual address as it is
	 * a reserved fixmap area.
	 */
	setbat(1, (unsigned long)latteipc_io_base, LT_MMIO_BASE, 128 * 1024,
	       PAGE_KERNEL_NCG);
}

#endif /* CONFIG_PPC_EARLY_DEBUG_LATTEIPC */