//
// Created by ash on 30/06/23.
//

#ifndef LINUX_WIIU_WIIUDRM_H
#define LINUX_WIIU_WIIUDRM_H

struct wiiudrm_private {
	void __iomem *regs;
	struct drm_fbdev_cma *fbdev;
	struct drm_crtc crtc;
	struct drm_plane *plane;
};
#define crtc_to_wiiudrm_priv(x) container_of(x, struct wiiudrm_private, crtc)

static inline void wiiudrm_write(struct wiiudrm_private *priv,
				 unsigned int reg, u32 value)
{
	iowrite32be(value, priv->regs + reg + 0x6100 /* HACK */);
}

static inline u32 wiiudrm_read(struct wiiudrm_private *priv,
			       unsigned int reg)
{
	return ioread32be(priv->regs + reg + 0x6100 /* HACK */);
}

static inline void wiiudrm_set(struct wiiudrm_private *priv,
			       unsigned int reg, u32 mask, u32 val)
{
	u32 orig = wiiudrm_read(priv, reg + 0x6100 /* HACK */) & ~mask;
	wiiudrm_write(priv, reg + 0x6100 /* HACK */,
		      orig | (val & mask));
}

int wiiudrm_sim_init(struct drm_device *drm, struct device_node *np);
int wiiudrm_setup_crtc(struct drm_device *drm);

#endif //LINUX_WIIU_WIIUDRM_H
