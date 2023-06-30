//
// Created by ash on 30/06/23.
//

#include <linux/module.h>
#include <linux/spinlock.h>
#include <linux/clk.h>
#include <linux/component.h>
#include <linux/list.h>
#include <linux/of_device.h>
#include <linux/of_graph.h>
#include <linux/of_reserved_mem.h>
#include <linux/pm_runtime.h>
#include <linux/reservation.h>

#include <drm/drmP.h>
#include <drm/drm_atomic.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_fb_helper.h>
#include <drm/drm_fb_cma_helper.h>
#include <drm/drm_gem_cma_helper.h>
#include <drm/drm_gem_framebuffer_helper.h>
#include <drm/drm_of.h>
#include <drm/drm_panel.h>
#include <drm/drm_simple_kms_helper.h>

#include "wiiudrm.h"

static void wiiudrm_fb_output_poll_changed(struct drm_device *dev)
{
	struct wiiudrm_private *priv = dev->dev_private;

	drm_fbdev_cma_hotplug_event(priv->fbdev);
}

static const struct drm_mode_config_funcs wiiudrm_modecfg_funcs = {
	.fb_create  = drm_gem_fb_create,
	.output_poll_changed = wiiudrm_fb_output_poll_changed,
	.atomic_check = drm_atomic_helper_check,
	.atomic_commit = drm_atomic_helper_commit,
};

static void wiiudrm_setup_mode_config(struct drm_device *drm)
{
	drm_mode_config_init(drm);
	drm->mode_config.min_width = 0;
	drm->mode_config.min_height = 0;
	drm->mode_config.max_width = 1920;
	drm->mode_config.max_height = 1080;
	drm->mode_config.funcs = &wiiudrm_modecfg_funcs;
}

DEFINE_DRM_GEM_CMA_FOPS(wiiudrm_ops);

static void wiiudrm_lastclose(struct drm_device *drm)
{
	struct wiiudrm_private *priv = drm->dev_private;

	drm_fbdev_cma_restore_mode(priv->fbdev);
}

static int wiiudrm_load(struct drm_device *drm)
{
	struct platform_device *pdev = to_platform_device(drm->dev);
	struct wiiudrm_private *priv;
	struct resource *regs;
	int ret;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	drm->dev_private = priv;

	wiiudrm_setup_mode_config(drm);

	// Map hardware
	regs = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	priv->regs = devm_ioremap_resource(&pdev->dev, regs);
	if (IS_ERR(priv->regs))
		return PTR_ERR(priv->regs);

	ret = of_reserved_mem_device_init(&pdev->dev);
	if (ret)
		return ret;

	if (wiiudrm_setup_crtc(drm) < 0)
		return -ENODEV;

	//todo vblank timers?

	ret = wiiudrm_sim_init(drm, NULL);
	if (ret < 0)
		return  ret;

	drm_mode_config_reset(drm);
	drm_kms_helper_poll_init(drm);

	priv->fbdev = drm_fbdev_cma_init(drm, 16, drm->mode_config.num_connector);
	if (IS_ERR(priv->fbdev)) {
		ret = PTR_ERR(priv->fbdev);
		priv->fbdev = NULL;
		return ret;
	}

	platform_set_drvdata(pdev, drm);
	return 0;
}

static struct drm_driver wiiudrm_driver = {
	.driver_features = DRIVER_GEM | DRIVER_MODESET | DRIVER_ATOMIC |
			   DRIVER_PRIME,
	.name = "wiiudrm",
	.desc = "WiiU Framebuffer DRM",
	.date = "20230630",
	.major = 1,
	.minor = 0,
	.fops = &wiiudrm_ops,
	.lastclose = wiiudrm_lastclose,
	.dumb_create = drm_gem_cma_dumb_create,
	.prime_handle_to_fd = drm_gem_prime_handle_to_fd,
	.prime_fd_to_handle = drm_gem_prime_fd_to_handle,
	.gem_free_object_unlocked = drm_gem_cma_free_object,
	.gem_print_info = drm_gem_cma_print_info,
	.gem_vm_ops = &drm_gem_cma_vm_ops,
	.gem_prime_export = drm_gem_prime_export,
	.gem_prime_import = drm_gem_prime_import,
	.gem_prime_get_sg_table = drm_gem_cma_prime_get_sg_table,
	.gem_prime_import_sg_table = drm_gem_cma_prime_import_sg_table,
	.gem_prime_vmap = drm_gem_cma_prime_vmap,
	.gem_prime_vunmap = drm_gem_cma_prime_vunmap,
	.gem_prime_mmap = drm_gem_cma_prime_mmap,
};

/*
 * Platform driver
 */

static int wiiudrm_probe(struct platform_device *pdev)
{
	struct drm_device *drm;
	int ret;

	drm = drm_dev_alloc(&wiiudrm_driver, &pdev->dev);
	if (IS_ERR(drm))
		return PTR_ERR(drm);

	ret = wiiudrm_load(drm);
	if (ret)
		goto err_free;

	ret = drm_dev_register(drm, 0);
	if (ret)
		goto err_free;

	/*color_mode = drm_format_info_bpp(sdev->format, 0);
	if (color_mode == 16)
		color_mode = sdev->format->depth; // can be 15 or 16

	drm_fbdev_generic_setup(dev, color_mode);*/
	return 0;


err_free:
	drm_dev_unref(drm);
	return ret;
}

static int wiiudrm_remove(struct platform_device *pdev)
{
	struct drm_device *drm = platform_get_drvdata(pdev);

	drm_dev_unregister(drm);
	//wiiudrm_unload(drm);
	drm_dev_unref(drm);

	return 0;
}

static const struct of_device_id wiiudrm_of_match_table[] = {
	{ .compatible = "nintendo,latte-gpu7", },
	{ },
};
MODULE_DEVICE_TABLE(of, wiiudrm_of_match_table);

static struct platform_driver wiiudrm_platform_driver = {
	.driver = {
		.name = "wiiudrm",
		.of_match_table = wiiudrm_of_match_table,
	},
	.probe = wiiudrm_probe,
	.remove = wiiudrm_remove,
};

module_platform_driver(wiiudrm_platform_driver);

MODULE_AUTHOR("Ash Logan <ash@heyquark.com>");
MODULE_DESCRIPTION("WiiU Latte framebuffer driver");
MODULE_LICENSE("GPL");
