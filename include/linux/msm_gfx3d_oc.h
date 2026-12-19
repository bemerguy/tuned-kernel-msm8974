#ifndef _LINUX_MSM_GFX3D_OC_H
#define _LINUX_MSM_GFX3D_OC_H

#include <linux/types.h>

#ifdef CONFIG_ARCH_MSM8974
/* Run the Adreno 330 core clock from GPLL0 (600 MHz) instead of the RPM's. */
int msm_gfx3d_gpll0_override(bool on);
bool msm_gfx3d_gpll0_is_active(void);
#else
static inline int msm_gfx3d_gpll0_override(bool on) { return -ENODEV; }
static inline bool msm_gfx3d_gpll0_is_active(void) { return false; }
#endif

#endif
