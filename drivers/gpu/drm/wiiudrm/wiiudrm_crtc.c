/*
* ARC PGU DRM driver.
*
* Copyright (C) 2016 Synopsys, Inc. (www.synopsys.com)
*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License version 2 as
* published by the Free Software Foundation.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
*/

#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_fb_cma_helper.h>
#include <drm/drm_gem_cma_helper.h>
#include <drm/drm_plane_helper.h>
#include <linux/clk.h>
#include <linux/platform_data/simplefb.h>

#include "wiiudrm.h"
#include "wiiufb_regs.h"

static struct simplefb_format supported_formats[] = {
	//todo: other formats
	{ "r5g6b5", 16, {11, 5}, {5, 6}, {0, 5}, {0, 0}, DRM_FORMAT_RGB565 },
	//{ "r8g8b8", 32, {16, 8}, {8, 8}, {0, 8}, {0, 8}, DRM_FORMAT_RGB888 },
};

static void wiiudrm_set_pxl_fmt(struct drm_crtc *crtc)
{
	struct wiiudrm_private *priv = crtc_to_wiiudrm_priv(crtc);
	const struct drm_framebuffer *fb = crtc->primary->state->fb;
	uint32_t pixel_format = fb->format->format;
	struct simplefb_format *format = NULL;
	int i;

	for (i = 0; i < ARRAY_SIZE(supported_formats); i++) {
		if (supported_formats[i].fourcc == pixel_format)
			format = &supported_formats[i];
	}

	if (WARN_ON(!format))
		return;

	if (format->fourcc == DRM_FORMAT_RGB565) {
		wiiudrm_set(priv, DGRPH_CONTROL, DGRPH_DEPTH, DGRPH_DEPTH_16BPP);
		wiiudrm_set(priv, DGRPH_CONTROL, DGRPH_FORMAT, DGRPH_FORMAT_16BPP_RGB565);
		wiiudrm_set(priv, DGRPH_SWAP_CNTL, DGRPH_ENDIAN_SWAP, DGRPH_ENDIAN_SWAP_16);
	}
	//todo 32bpp
}

static const struct drm_crtc_funcs wiiudrm_crtc_funcs = {
	.destroy = drm_crtc_cleanup,
	.set_config = drm_atomic_helper_set_config,
	.page_flip = drm_atomic_helper_page_flip,
	.reset = drm_atomic_helper_crtc_reset,
	.atomic_duplicate_state = drm_atomic_helper_crtc_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_crtc_destroy_state,
};

static enum drm_mode_status wiiudrm_crtc_mode_valid(struct drm_crtc *crtc,
						    const struct drm_display_mode *mode)
{
	return MODE_OK; // it's probably fine
}

static void wiiudrm_crtc_mode_set_nofb(struct drm_crtc *crtc)
{
	struct wiiudrm_private *priv = crtc_to_wiiudrm_priv(crtc);
	struct drm_display_mode *m = &crtc->state->adjusted_mode;

	wiiudrm_set(priv, DGRPH_PITCH, DGRPH_PITCH_VAL, m->hdisplay);
	wiiudrm_set(priv, DGRPH_SURFACE_OFFSET_X, DGRPH_SURFACE_OFFSET_X_VAL, 0); //?
	wiiudrm_set(priv, DGRPH_SURFACE_OFFSET_Y, DGRPH_SURFACE_OFFSET_Y_VAL, 0);
	wiiudrm_set(priv, DGRPH_X_START, DGRPH_X_START_VAL, 0);
	wiiudrm_set(priv, DGRPH_Y_START, DGRPH_Y_START_VAL, 0);
	wiiudrm_set(priv, DGRPH_X_END, DGRPH_X_END_VAL, m->hdisplay);
	wiiudrm_set(priv, DGRPH_Y_END, DGRPH_Y_END_VAL, m->vdisplay);

	wiiudrm_set(priv, DGRPH_CONTROL, DGRPH_ADDRESS_TRANSLATION, DGRPH_ADDRESS_TRANSLATION_PHYS);
	wiiudrm_set(priv, DGRPH_CONTROL, DGRPH_PRIVILEGED_ACCESS, DGRPH_PRIVILEGED_ACCESS_DISABLE);
	wiiudrm_set(priv, DGRPH_CONTROL, DGRPH_ARRAY_MODE, DGRPH_ARRAY_LINEAR_ALIGNED);
	wiiudrm_set(priv, DGRPH_SWAP_CNTL, DGRPH_RED_CROSSBAR, DGRPH_RED_CROSSBAR_RED);
	wiiudrm_set(priv, DGRPH_SWAP_CNTL, DGRPH_GREEN_CROSSBAR, DGRPH_GREEN_CROSSBAR_GREEN);
	wiiudrm_set(priv, DGRPH_SWAP_CNTL, DGRPH_BLUE_CROSSBAR, DGRPH_BLUE_CROSSBAR_BLUE);
	wiiudrm_set(priv, DGRPH_SWAP_CNTL, DGRPH_ALPHA_CROSSBAR, DGRPH_ALPHA_CROSSBAR_ALPHA);

	wiiudrm_set_pxl_fmt(crtc);
}

static void wiiudrm_crtc_atomic_enable(struct drm_crtc *crtc,
				      struct drm_crtc_state *old_state)
{
	struct wiiudrm_private *priv = crtc_to_wiiudrm_priv(crtc);

	wiiudrm_set(priv, DGRPH_ENABLE, DGRPH_ENABLE_REG, 1);
}

static void wiiudrm_crtc_atomic_disable(struct drm_crtc *crtc,
					struct drm_crtc_state *old_state)
{
	struct wiiudrm_private *priv = crtc_to_wiiudrm_priv(crtc);

	wiiudrm_set(priv, DGRPH_ENABLE, DGRPH_ENABLE_REG, 0);
}

static void wiiudrm_crtc_atomic_begin(struct drm_crtc *crtc,
				     struct drm_crtc_state *state)
{
	struct drm_pending_vblank_event *event = crtc->state->event;

	if (event) {
		crtc->state->event = NULL;

		spin_lock_irq(&crtc->dev->event_lock);
		drm_crtc_send_vblank_event(crtc, event);
		spin_unlock_irq(&crtc->dev->event_lock);
	}
}

static const struct drm_crtc_helper_funcs wiiudrm_crtc_helper_funcs = {
	.mode_valid	= wiiudrm_crtc_mode_valid,
	.mode_set	= drm_helper_crtc_mode_set,
	.mode_set_base	= drm_helper_crtc_mode_set_base,
	.mode_set_nofb	= wiiudrm_crtc_mode_set_nofb,
	.atomic_begin	= wiiudrm_crtc_atomic_begin,
	.atomic_enable	= wiiudrm_crtc_atomic_enable,
	.atomic_disable	= wiiudrm_crtc_atomic_disable,
};

static void wiiudrm_plane_atomic_update(struct drm_plane *plane,
					struct drm_plane_state *state)
{
	struct wiiudrm_private *priv;
	struct drm_gem_cma_object *gem;

	if (!plane->state->crtc || !plane->state->fb)
		return;

	priv = crtc_to_wiiudrm_priv(plane->state->crtc);
	gem = drm_fb_cma_get_gem_obj(plane->state->fb, 0);
	wiiudrm_set(priv, DGRPH_PRIMARY_SURFACE_ADDRESS,
		   DGRPH_PRIMARY_SURFACE_ADDR, gem->paddr);
	printk("[wiiudrm] Framebuffer at 0x%08x\n", gem->paddr);
}

static const struct drm_plane_helper_funcs wiiudrm_plane_helper_funcs = {
	.atomic_update = wiiudrm_plane_atomic_update,
};

static void wiiudrm_plane_destroy(struct drm_plane *plane)
{
	drm_plane_helper_disable(plane, NULL);
	drm_plane_cleanup(plane);
}

static const struct drm_plane_funcs wiiudrm_plane_funcs = {
	.update_plane		= drm_atomic_helper_update_plane,
	.disable_plane		= drm_atomic_helper_disable_plane,
	.destroy		= wiiudrm_plane_destroy,
	.reset			= drm_atomic_helper_plane_reset,
	.atomic_duplicate_state = drm_atomic_helper_plane_duplicate_state,
	.atomic_destroy_state	= drm_atomic_helper_plane_destroy_state,
};

static struct drm_plane *wiiudrm_plane_init(struct drm_device *drm)
{
	struct wiiudrm_private *priv = drm->dev_private;
	struct drm_plane *plane = NULL;
	u32 formats[ARRAY_SIZE(supported_formats)], i;
	int ret;

	plane = devm_kzalloc(drm->dev, sizeof(*plane), GFP_KERNEL);
	if (!plane)
		return ERR_PTR(-ENOMEM);

	for (i = 0; i < ARRAY_SIZE(supported_formats); i++)
		formats[i] = supported_formats[i].fourcc;

	ret = drm_universal_plane_init(drm, plane, 0xff, &wiiudrm_plane_funcs,
				      formats, ARRAY_SIZE(formats),
				      NULL,
				      DRM_PLANE_TYPE_PRIMARY, NULL);
	if (ret)
		return ERR_PTR(ret);

	drm_plane_helper_add(plane, &wiiudrm_plane_helper_funcs);
	priv->plane = plane;

	return plane;
}

int wiiudrm_setup_crtc(struct drm_device *drm)
{
	struct wiiudrm_private *priv = drm->dev_private;
	struct drm_plane *primary;
	int ret;

	primary = wiiudrm_plane_init(drm);
	if (IS_ERR(primary))
		return PTR_ERR(primary);

	ret = drm_crtc_init_with_planes(drm, &priv->crtc, primary, NULL,
					&wiiudrm_crtc_funcs, NULL);
	if (ret) {
		wiiudrm_plane_destroy(primary);
		return ret;
	}

	drm_crtc_helper_add(&priv->crtc, &wiiudrm_crtc_helper_funcs);
	return 0;
}