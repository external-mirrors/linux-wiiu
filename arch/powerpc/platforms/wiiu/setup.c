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
#include <asm/cache.h>
#include <asm/cacheflush.h>
#include <asm/udbg.h>

#include "drivers/espresso-pic.h"
#include "drivers/latte-ahball-pic.h"
#include "drivers/latte-ipc.h"
#include "udbg_latteipc.h"

#include "power.h"

#ifdef CONFIG_SMP
extern int IPIAcknowledge;
static void __init wiiu_smp_probe(void) {
	latteipc_init();
	latteipc_setup_ipis();
}

#define EXI_BOOT_BASE 0x40

// horrible code todo fix it
static void wiiu_do_exi_bootstub(unsigned long entry) {
	void __iomem *exi_iob;
	int i;

	exi_iob = ioremap(0x08100100, 16);
	if (!exi_iob) {
		pr_err("%s: couldn't map EXI!\n", __func__);
		goto out;
	}

	printk("value of 0x08100100: %x\n", ioread32be(exi_iob));

	// lis r3, entry@h
	iowrite32be(0x3c600000 | entry >> 16, exi_iob + 4 * 0);
	// ori r3, r3, entry@l
	iowrite32be(0x60630000 | (entry & 0xffff), exi_iob + 4 * 1);
	// mtsrr0 r3
	iowrite32be(0x7c7a03a6, exi_iob + 4 * 2);
	// li r3, 0
	iowrite32be(0x38600000, exi_iob + 4 * 3);
	// mtsrr1 r3
	iowrite32be(0x7c7b03a6, exi_iob + 4 * 4);
	// rfi
	iowrite32be(0x4c000064, exi_iob + 4 * 5);

	for (i = 6; i < 0x10; ++i)
		iowrite32be(0, exi_iob + 4 * i);
	printk("weh\n");
out:
	iounmap(exi_iob);
}

extern void __secondary_start_wiiu(void);
static int wiiu_kick_cpu(int nr) {
	int n = 0;
	printk("%s: L2CR: %lx\n", __func__, mfspr(SPRN_L2CR));
	printk("%s: stubbing %d\n", __func__, nr);
	wiiu_do_exi_bootstub(virt_to_phys(__secondary_start_wiiu));
	__secondary_status = -1;
	dcbst(&__secondary_status);
	printk("%s: starting %d\n", __func__, nr);
	if (nr == 1) {
		mtspr(SPRN_SCR_ESPRESSO, mfspr(SPRN_SCR_ESPRESSO) | 0x00400000);
	} else if (nr == 2) {
		mtspr(SPRN_SCR_ESPRESSO, mfspr(SPRN_SCR_ESPRESSO) | 0x00200000);
	} else return -ENOENT;

	/* Wait a bit for the CPU to start */
	while ((__secondary_hold_acknowledge != nr) && (n++, n < 1000)) {
		dcbi(&__secondary_hold_acknowledge);
		udelay(1000);
	}

	printk("%s: secondary %ld\n", __func__, __secondary_hold_acknowledge);
	udelay(1000000);
	dcbi(&__secondary_status);
	printk("%s: status %lx ipi acknowledge: %d\n", __func__, __secondary_status, IPIAcknowledge);
	return 0;
}

void TAUException(struct pt_regs *regs)
{
	unsigned int cpu = smp_processor_id();
	unsigned long scr = mfspr(SPRN_SCR_ESPRESSO);
	scr &= ~(1 << (20 - cpu));
	mtspr(SPRN_SCR_ESPRESSO, scr);
	//printk("%s: ipi acknowledge from %d (%08lx)\n", __func__, cpu, scr);

#ifdef CONFIG_SMP
	smp_ipi_demux();
#endif
}

void wiiu_ipi_cpu(int cpu)
{
	unsigned long scr = mfspr(SPRN_SCR_ESPRESSO);
	scr |= 1 << (20 - cpu);
	mtspr(SPRN_SCR_ESPRESSO, scr);
	//printk("%s: ipi to %d (%08lx)\n", __func__, cpu, scr);
}

/* the Espresso */
struct smp_ops_t espresso_smp_ops = {
	.probe          = wiiu_smp_probe,
	.message_pass	= NULL,	/* Use smp_muxed_ipi_message_pass */
	.cause_ipi	= wiiu_ipi_cpu,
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
