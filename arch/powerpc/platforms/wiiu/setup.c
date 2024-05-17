/*
mini - a Free Software replacement for the Nintendo/BroadOn IOS.
PowerPC support code

Copyright (C) 2008, 2009	Sven Peter <svenpeter@gmail.com>
		   Copyright (C) 2009			Andre Heider "dhewg" <dhewg@wiibrew.org>
		   Copyright (C) 2010			Alex Marshall <trap15@raidenii.net>

# This code is licensed to you under the terms of the GNU GPL, version 2;
# see file COPYING or http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
				   */

#include <linux/kernel.h>
#include <linux/of_platform.h>

#include <asm/io.h>
#include <asm/prom.h>
#include <asm/machdep.h>
#include <asm/smp.h>
#include <asm/udbg.h>

#include "drivers/espresso-pic.h"
#include "drivers/latte-ahball-pic.h"
#include "drivers/latte-ipc.h"
#include "udbg_latteipc.h"

#include "power.h"

#ifdef CONFIG_SMP
static void __init wiiu_smp_probe(void) {
	latteipc_init();
	latteipc_setup_ipis();
}

#define EXI_BOOT_BASE 0x40

// horrible code todo fix it
static void wiiu_do_exi_bootstub(unsigned long entry) {
	struct device_node *np;
	const unsigned int *reg;
	void __iomem *exi_iob, *compat, *aip;
	int i;

	np = of_find_compatible_node(NULL, NULL, "nintendo,latte-exi");
	if (!np) {
		udbg_printf("%s: IPC node not found\n", __func__);
		goto out;
	}

	reg = of_get_property(np, "reg", NULL);
	exi_iob = ioremap(of_translate_address(np, &reg[0]), reg[1]);
	if (!exi_iob) {
		pr_err("%s: couldn't map EXI!\n", __func__);
		goto out;
	}

	compat = ioremap(0x0d800180, 4);
	aip = ioremap(0x0d800070, 4);
	if (!compat | !aip) {
		pr_err("%s: couldn't map HW_COMPAT!\n", __func__);
		goto out;
	}

	setbits32(aip, 1);

	// lis r3, entry@h
	iowrite32be(0x3c600000 | entry >> 16, exi_iob + EXI_BOOT_BASE + 4 * 0);
	// ori r3, r3, entry@l
	iowrite32be(0x60630000 | (entry & 0xffff), exi_iob + EXI_BOOT_BASE + 4 * 1);
	// mtsrr0 r3
	iowrite32be(0x7c7a03a6, exi_iob + EXI_BOOT_BASE + 4 * 2);
	// li r3, 0
	iowrite32be(0x38600000, exi_iob + EXI_BOOT_BASE + 4 * 3);
	// mtsrr1 r3
	iowrite32be(0x7c7b03a6, exi_iob + EXI_BOOT_BASE + 4 * 4);
	// rfi
	iowrite32be(0x4c000064, exi_iob + EXI_BOOT_BASE + 4 * 5);

	for (i = 6; i < 0x10; ++i)
		iowrite32be(0, exi_iob + EXI_BOOT_BASE + 4 * i);

	setbits32(compat, 0x100000); //ok
	printk("weh\n");
	clrbits32(aip, 1);
out:
	iounmap(compat);
	iounmap(exi_iob);
	of_node_put(np);
}

extern void __secondary_start_wiiu(void);
static int wiiu_kick_cpu(int nr) {
	printk("%s: stubbing %d\n", __func__, nr);
	wiiu_do_exi_bootstub(virt_to_phys(__secondary_start_wiiu));
	printk("%s: starting %d\n", __func__, nr);
	if (nr == 1) {
		mtspr(SPRN_SCR_ESPRESSO, mfspr(SPRN_SCR_ESPRESSO) | 0x00400000);
	} else if (nr == 2) {
		mtspr(SPRN_SCR_ESPRESSO, mfspr(SPRN_SCR_ESPRESSO) | 0x00200000);
	} else return -ENOENT;

	printk("%s: secondary %ld\n", __func__, __secondary_hold_acknowledge);

	return 0;
}

/* the Espresso */
struct smp_ops_t espresso_smp_ops = {
	.probe          = wiiu_smp_probe,
	.message_pass	= NULL,	/* Use smp_muxed_ipi_message_pass */
	.cause_ipi	= latteipc_ipi_cpu,
	.cause_nmi_ipi	= NULL,
	.kick_cpu	= wiiu_kick_cpu,
	/*.setup_cpu	= smp_psurge_setup_cpu,
	.give_timebase	= smp_psurge_give_timebase,
	.take_timebase	= smp_psurge_take_timebase,*/
};
#endif

static void __init wiiu_setup_arch(void) {
#ifdef CONFIG_SMP
    smp_ops = &espresso_smp_ops;
#endif
}

static int __init wiiu_probe(void) {
    if (!of_machine_is_compatible("nintendo,wiiu")) {
        return 0;
    }

    latteipc_udbg_init();

    pm_power_off = &wiiu_power_off;
    return 1;
}

static void wiiu_init_irq(void) {
    espresso_pic_init();
    latte_ahball_pic_init();
}

define_machine(wiiu) {
    .name            = "wiiu",
    .probe           = wiiu_probe,
    .setup_arch      = wiiu_setup_arch,
    .restart         = wiiu_restart,
    .halt            = wiiu_halt,
    .progress        = udbg_progress,
    .calibrate_decr  = generic_calibrate_decr,
    .init_IRQ        = wiiu_init_irq,
    .get_irq         = espresso_pic_get_irq,
    .restart         = wiiu_restart,
};

static const struct of_device_id wiiu_of_bus[] = {
    { .compatible = "nintendo,latte", },
    { },
};

static int __init wiiu_device_probe(void)
{
    if (!machine_is(wiiu))
        return 0;

    of_platform_populate(NULL, wiiu_of_bus, NULL, NULL);
    return 0;
}
device_initcall(wiiu_device_probe);
